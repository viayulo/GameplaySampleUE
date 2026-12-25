#pragma once

#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Delegates/Delegate.h"
#include "EquipmentAttachmentTypes.h"
#include "EquipmentComponentSelector.h"
#include "EquipmentLocalSystem.h"
#include "EquipmentStatTypes.h"
#include "EquipmentStateRegistry.h"
#include "EquipmentReloadTypes.h"
#include "EquipmentResourceTypes.h"
#include "EquipmentShot.h"
#include "EquipmentTypes.h"
#include "GameplayTagContainer.h"
#include "Math/Vector.h"
#include "StructUtils/InstancedStruct.h"
#include "StructUtils/StructView.h"
#include "Templates/Function.h"
#include "Templates/SharedPointer.h"
#include "UObject/Object.h"
#include "UObject/PrimaryAssetId.h"
#include "UObject/WeakObjectPtrTemplates.h"

#include <type_traits>

#include "EquipmentInstance.generated.h"

#define UE_API GAMEPLAYMODULAREQUIPMENT_API

class AActor;
class APawn;
class UEquipmentGlobalSystem;
class UEquipmentDefinition;
class UEquipmentManagerComponent;
class UEquipmentGlobalSystemRegistry;
class UEquipmentInstance;
struct FEquipmentGlobalContext;
struct FEquipmentCompiledPartitionCache;
struct FEquipmentComponent;
struct FEquipmentComponentState;
struct FEquipmentReloadHistoryItem;
struct FEquipmentPersistentStateRecord;
enum class EEquipmentLoadoutIssue : uint8;
struct FStreamableHandle;
struct FEquipmentTriggerInput;
struct FEquipmentTriggerOutput;

/** A component in canonical partition order. The source is weak so the index cannot retain removed parts. */
struct FEquipmentPartitionComponentRef
{
	TWeakObjectPtr<UEquipmentInstance> Source;
	int32 ComponentIndex{ INDEX_NONE };
	int32 Depth{};
};

/** A missing or ambiguous pool never implies free use. The calling action decides what to do. */
UENUM(BlueprintType)
enum class [[nodiscard("Only Committed confirms a debit. Ready only confirms a balance query.")]] EEquipmentPaymentResult : uint8
{
	Ready,
	Pending,
	Absent,
	Ambiguous,
	InvalidAmount,
	Insufficient,
	Refused,
	Committed
};

DECLARE_MULTICAST_DELEGATE_TwoParams(FOnEquipmentEventNative, UEquipmentInstance& /*Instance*/, const FEquipmentEvent& /*Event*/);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnEquipmentEventDynamic, UEquipmentInstance*, Instance, const FEquipmentEvent&, Event);
DECLARE_MULTICAST_DELEGATE_TwoParams(FOnEquipmentReplicatedStateChanged, UEquipmentInstance& /*Instance*/, int32 /*ComponentIndex*/);
DECLARE_MULTICAST_DELEGATE_TwoParams(FOnEquipmentResourceStateChanged, UEquipmentInstance& /*Instance*/, int32 /*ComponentIndex*/);
DECLARE_MULTICAST_DELEGATE_TwoParams(FOnEquipmentReadinessChanged, UEquipmentInstance& /*Instance*/, EEquipmentReadinessState /*NewState*/);
DECLARE_MULTICAST_DELEGATE_TwoParams(FOnEquipmentReloadCorrection, int32, const FEquipmentReloadStepResult&);
DECLARE_MULTICAST_DELEGATE_OneParam(FOnEquipmentShotFiredNative, UEquipmentInstance& /*Instance*/);
DECLARE_MULTICAST_DELEGATE_TwoParams(FOnEquipmentCheckTrigger, const UEquipmentInstance& /*Root*/, bool& /*bBlocked*/);
DECLARE_MULTICAST_DELEGATE_TwoParams(FOnEquipmentShotAttemptsResolved, UEquipmentInstance&, FEquipmentResourceOperation);
DECLARE_DELEGATE_TwoParams(FResolveEquipmentShot, const UEquipmentInstance&, FEquipmentShotSolution&);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnEquipmentShotResolved, UEquipmentInstance*, Instance, const FEquipmentShotSolution&, Shot);

/**
 * Runtime equipment object created from a UEquipmentDefinition and replicated as a subobject of UEquipmentManagerComponent.
 */
UCLASS(MinimalAPI, BlueprintType)
class UEquipmentInstance : public UObject
{
	GENERATED_BODY()

public:
	UE_API UEquipmentInstance();

	FOnEquipmentLocalSignal OnLocalSignal;
	FSimpleMulticastDelegate OnUnslottedNative;
	/** Root-level trigger veto for optional integrations. Listeners may only set bBlocked to true. */
	FOnEquipmentCheckTrigger OnCheckTrigger;
	[[nodiscard]] UE_API bool IsTriggerInhibited() const;

	/** Returns INDEX_NONE when the selection, runtime state or active trigger mode is unavailable. */
	[[nodiscard]] UE_API int32 ResolveTriggerIndex(const FEquipmentComponentSelector& Selector) const;
	[[nodiscard]] bool HasTrigger(const FEquipmentComponentSelector& Selector) const { return ResolveTriggerIndex(Selector) != INDEX_NONE; }
	[[nodiscard]] UE_API bool DispatchTrigger(const FEquipmentComponentSelector& Selector, const FEquipmentTriggerInput& Input, FEquipmentTriggerOutput& Out);
	UE_API bool EvaluateLocalStageSync(FGameplayTag StageTag, FStructView MutablePayload);
	UE_API bool NotifyLocalStage(FGameplayTag StageTag, TInstancedStruct<FEquipmentStagePayload> Payload = {},
		FVector Origin = FVector::ZeroVector,
		bool bHasOrigin = false, FEquipmentResourceOperation Operation = {});

	/** Native local event bus delegate, invoked after all component global systems receive OnEquipmentEvent. */
	FOnEquipmentEventNative OnEquipmentEventNative;

	/** Blueprint local event bus delegate, invoked after native listeners. */
	UPROPERTY(BlueprintAssignable, Category = "Equipment|Events")
	FOnEquipmentEventDynamic OnEquipmentEvent;

	/** Broadcast when a replicated state item is mutated on authority or added/changed/removed via client replication. */
	FOnEquipmentReplicatedStateChanged OnReplicatedStateChanged;
	FSimpleMulticastDelegate OnAppearanceChanged;
	FSimpleMulticastDelegate OnVisualActorChanged;

	/** Broadcast after authoritative resource mutations, local predictions, rejections, expirations, resets, or replication reconciliation complete. */
	FOnEquipmentResourceStateChanged OnResourceStateChanged;

	/** Broadcast when the client readiness gate transitions state. */
	FOnEquipmentReadinessChanged OnReadinessChanged;

	/** Local notification after each executed shot, including each successful shot in a catch-up batch. */
	FOnEquipmentShotFiredNative OnShotFiredNative;

	/** Publish an executed shot. A shared attempt id enables exact owner reconciliation even for free shots. */
	UE_API void NotifyShotFired(FEquipmentResourceOperation Operation = {}, const FEquipmentShotSolution* Shot = nullptr);
	UE_API void ResolveShotAttempts(FEquipmentResourceOperation Through);
	UE_API void ResetShotPrediction(bool bResetHistory = true);
	[[nodiscard]] const FEquipmentShotState& GetShotState() const { return ShotRuntime.State; }
	[[nodiscard]] const FEquipmentShotPrediction& GetShotPrediction() const { return ShotRuntime.Prediction; }
	[[nodiscard]] UE_API double GetShotTime() const;
	/** Valid for the synchronous OnShotFiredNative callback only. */
	[[nodiscard]] FEquipmentResourceOperation GetCurrentShotOperation() const { return CurrentShotOperation; }

	/** A failed batch settles through the indicated attempt. Zero closes or rejects the whole activation. */
	FOnEquipmentShotAttemptsResolved OnShotAttemptsResolved;

	/** Optional per-host custom resolver. It takes precedence over the standard world solver. */
	FResolveEquipmentShot ResolveShot;

	/** Local result of an executed shot with a configured provider. May be predicted on the owner. */
	UPROPERTY(BlueprintAssignable, Category = "Equipment|Shot")
	FOnEquipmentShotResolved OnShotResolved;

	[[nodiscard]] UE_API bool QueryProjectileTraceParams(FEquipmentProjectileTraceParams& Out) const;
	/** The game selects which action drives the local reticle. Pass default settings to clear a selection. */
	UFUNCTION(BlueprintCallable, Category = "Equipment|Shot")
	void SetShotPreviewSettings(const FEquipmentShotSettings& Settings) { ShotRuntime.PreviewSettings = Settings; }

	UFUNCTION(BlueprintCallable, Category = "Equipment|Shot")
	[[nodiscard]] UE_API bool QueryNextShot(FEquipmentShotSolution& OutShot) const;
	UFUNCTION(BlueprintCallable, Category = "Equipment|Shot")
	[[nodiscard]] UE_API bool QueryShotWithSettings(const FEquipmentShotSettings& Settings, FEquipmentShotSolution& OutShot) const;

	//~ Begin UObject Interface
	[[nodiscard]] virtual bool IsSupportedForNetworking() const override { return !bLocalChild; }
	[[nodiscard]] UE_API virtual UWorld* GetWorld() const override;
	UE_API virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
#if UE_WITH_IRIS
	UE_API virtual void RegisterReplicationFragments(UE::Net::FFragmentRegistrationContext& Context, UE::Net::EFragmentRegistrationFlags RegistrationFlags) override;
#endif
	UE_API virtual void BeginDestroy() override;
	//~ End UObject Interface

	[[nodiscard]] int32 GetInstanceSerialId() const { return InstanceSerialId; }
	[[nodiscard]] UEquipmentInstance* GetParentInstance() const { return ParentInstance.Get(); }
	[[nodiscard]] FGameplayTag GetAttachedSlotTag() const { return AttachedSlotTag; }
	[[nodiscard]] UE_API UEquipmentInstance* GetRootInstance() const;
	[[nodiscard]] UE_API UEquipmentInstance* FindCommittedNodeBySerialId(int32 Serial) const;
	[[nodiscard]] bool IsInTeardown() const { return bInTeardown; }
	[[nodiscard]] UEquipmentInstance* ResolveReloadHost(bool bRootHost) const
	{
		return bRootHost ? GetRootInstance() : GetExecutionHostInstance();
	}
	[[nodiscard]] UEquipmentInstance* ResolveReloadHostBySerial(int32 Serial) const
	{
		auto* Host{ GetExecutionHostInstance() };
		if (Host && Host->GetInstanceSerialId() == Serial) { return Host; }
		auto* Root{ GetRootInstance() };
		return Root && Root->GetInstanceSerialId() == Serial ? Root : nullptr;
	}
	[[nodiscard]] UE_API UEquipmentInstance* GetExecutionHostInstance() const;
	[[nodiscard]] UE_API UEquipmentInstance* FindAttachedPart(FGameplayTag Slot) const;
	[[nodiscard]] UE_API UEquipmentInstance* ResolveModulePath(const TArray<FGameplayTag>& Path) const;
	[[nodiscard]] UE_API UEquipmentInstance* GetEffectiveActiveModuleInstance() const;
	UE_API void ForEachTreeNodeCanonical(TFunctionRef<void(UEquipmentInstance&, int32)> Visit,
		bool bPartitionOnly = false, int32 Depth = 0) const;
	void ForEachNodeInPartition(TFunctionRef<void(UEquipmentInstance&, int32)> Visit) const
	{
		GetExecutionHostInstance()->ForEachTreeNodeCanonical(Visit, true);
	}
	[[nodiscard]] UE_API float EvaluateStat(FGameplayTag Tag, float Base) const;
	/** Includes non-overriding components. Deepest first, then canonical slot and component order. Valid until topology changes. */
	[[nodiscard]] UE_API TConstArrayView<FEquipmentPartitionComponentRef> GetPartitionCandidates(const UScriptStruct* Type) const;
	/** Authored sockets remain usable on dedicated servers and before meshes finish loading. */
	[[nodiscard]] UE_API FVector GetAuthoredPositionInRootSpace(const FVector& LocalPosition) const;
	[[nodiscard]] UE_API const FEquipmentComponent* FindEffectiveComponent(const UScriptStruct* Type, UEquipmentInstance*& OutSource, int32& OutIndex) const;
	template<typename T>
	[[nodiscard]] const T* FindEffectiveComponentInPartition() const
	{
		UEquipmentInstance* Source{};
		int32 Index{};
		return static_cast<const T*>(FindEffectiveComponent(T::StaticStruct(), Source, Index));
	}

	DECLARE_MULTICAST_DELEGATE(FOnTreeChanged);
	FOnTreeChanged OnAttachmentTreeChanged;
	// Shared chamber for triggers that execute on this host.
	double ChamberReadyTime{ 0.0 };
	FOnTreeChanged OnActiveModuleChanged;

	/** Authority-only initialization from an immutable UEquipmentDefinition. */
	UE_API void InitializeFromDefinition(const UEquipmentDefinition& InDefinition, FGameplayTag InSlotTag = FGameplayTag(), UObject* InSourceObject = nullptr);

	/** Authority-only setters for replicated metadata. */
	UE_API void SetSlotTag(FGameplayTag NewSlotTag);
	UE_API void SetSourceObject(UObject* NewSourceObject);

	/** Resolves Definition on a client (or standalone test) and updates the readiness gate. */
	UE_API void ResolveDefinitionForClient(const UEquipmentDefinition* ResolvedDefinition);

	/** Re-evaluates the client readiness gate (Definition + all expected replicated state items present). */
	UE_API void EvaluateReadinessGate();

	/** Called by FEquipmentReplicatedStateList callbacks on clients. */
	UE_API void NotifyReplicatedStateAdded(int32 ComponentIndex);
	UE_API void NotifyReplicatedStateChanged(int32 ComponentIndex);
	UE_API void NotifyReplicatedStateRemoved(int32 ComponentIndex);

	/** Broadcasts OnResourceStateChanged after resource state mutation or prediction reconciliation completes. */
	UE_API void NotifyResourceStateChanged(int32 ComponentIndex);

	/** Run one synchronous use. Debits happen immediately, then notifications drain before this returns. */
	[[nodiscard]] UE_API bool RunWithDeferredResourceNotifications(TFunctionRef<bool()> Use);
	/** Resource global systems publish successful debit events and depletion here. Outside a use this runs immediately. */
	UE_API void DispatchResourceNotification(TUniqueFunction<void()>&& Notify);

	UFUNCTION(BlueprintPure, Category = "Equipment")
	[[nodiscard]] const UEquipmentDefinition* GetDefinition() const
	{
		return Definition.Get();
	}

	UFUNCTION(BlueprintPure, Category = "Equipment")
	[[nodiscard]] FPrimaryAssetId GetDefinitionId() const
	{
		return DefinitionId;
	}

	UFUNCTION(BlueprintPure, Category = "Equipment")
	[[nodiscard]] FGameplayTag GetSlotTag() const
	{
		return SlotTag;
	}

	UFUNCTION(BlueprintPure, Category = "Equipment")
	[[nodiscard]] UObject* GetSourceObject() const
	{
		return SourceObject.Get();
	}

	UFUNCTION(BlueprintPure, Category = "Equipment")
	[[nodiscard]] EEquipmentReadinessState GetReadinessState() const
	{
		return ReadinessState;
	}

	UFUNCTION(BlueprintPure, Category = "Equipment")
	[[nodiscard]] bool IsClientReady() const
	{
		return ReadinessState == EEquipmentReadinessState::Ready;
	}

	/**
	 * Copies the requested component runtime state into OutState for Blueprint inspection.
	 * Returns false if ComponentIndex is invalid or that component has no state in Scope.
	 */
	UFUNCTION(BlueprintCallable, Category = "Equipment")
	[[nodiscard]] UE_API bool GetComponentState(int32 ComponentIndex, EEquipmentStateScope Scope, FInstancedStruct& OutState) const;

	/** Returns the index of the Nth (Occurrence) component matching or deriving from ComponentType, or INDEX_NONE. */
	UFUNCTION(BlueprintPure, Category = "Equipment")
	[[nodiscard]] UE_API int32 FindComponentIndexByType(const UScriptStruct* ComponentType, int32 Occurrence = 0) const;

	/** Returns true when Effective State is Equipped, or Equipping with remaining time <= Tolerance. */
	UFUNCTION(BlueprintPure, Category = "Equipment")
	[[nodiscard]] UE_API bool IsReadyForUse(float Tolerance = 0.0f) const;

	/** Returns the first non-null actor returned by component global systems' GetVisualActor(). */
	UFUNCTION(BlueprintPure, Category = "Equipment")
	[[nodiscard]] UE_API AActor* GetPrimaryVisualActor() const;

	/** Queries runtime resource status for the matching component (first resource component if ResourceIdTag is empty). */
	UFUNCTION(BlueprintPure, Category = "Equipment|Resource")
	[[nodiscard("A failed resource query can leave OutInfo unchanged.")]]
	UE_API bool QueryResourceInfo(FGameplayTag ResourceIdTag, FEquipmentResourceQuery& OutInfo) const;

	/** Read a single payment pool. An empty selector is valid only for an item with one pool. */
	UFUNCTION(BlueprintPure, Category = "Equipment|Resource")
	UE_API EEquipmentPaymentResult QueryBalance(FGameplayTag ResourceIdTag, FEquipmentResourceQuery& OutInfo) const;

	/** Amount is in pool units. The game chooses pricing and payment timing. */
	UFUNCTION(BlueprintPure, Category = "Equipment|Resource")
	[[nodiscard]] UE_API bool CanConsumeResource(FGameplayTag ResourceIdTag, float Amount = 1.0f) const;

	/** Exact debit. Missing and ambiguous selectors never charge another pool. */
	UFUNCTION(BlueprintCallable, Category = "Equipment|Resource")
	[[nodiscard]] UE_API bool CommitConsumeResource(FGameplayTag ResourceIdTag, float Amount = 1.0f);

	UFUNCTION(BlueprintCallable, Category = "Equipment|Resource")
	UE_API EEquipmentPaymentResult TryDebitExact(FGameplayTag ResourceIdTag, float Amount);

	/** Supply the same operation on both peers for reconciliation. OutPredictionId is local to the predicting client. */
	[[nodiscard("A failed debit must not be treated as a predicted payment.")]]
	UE_API bool CommitConsumeResourcePredicted(FGameplayTag ResourceIdTag, int32& OutPredictionId,
		float Amount = 1.0f, FEquipmentResourceOperation Operation = {});

	UE_API EEquipmentPaymentResult TryDebitExactPredicted(FGameplayTag ResourceIdTag, float Amount,
		FEquipmentResourceOperation Operation, int32& OutPredictionId);

	/** Settle an attempt without a debit, or close an activation. Also used for local activation rejection. */
	UE_API void ResolveResourceOperation(FGameplayTag ResourceIdTag, FEquipmentResourceOperation Operation);

	/** Rolls back an unconfirmed predicted resource consumption identified by PredictionId on non-authority clients. */
	UFUNCTION(BlueprintCallable, Category = "Equipment|Resource")
	[[nodiscard]] UE_API bool RejectPredictedConsumeResource(FGameplayTag ResourceIdTag, int32 PredictionId);

	/** Returns true if a matching resource component exists and currently permits reloading. */
	UFUNCTION(BlueprintPure, Category = "Equipment|Resource")
	[[nodiscard]] UE_API bool CanReloadResource(FGameplayTag ResourceIdTag) const;

	[[nodiscard]] UE_API bool BeginReload(FGameplayTag ResourceIdTag, FEquipmentReloadRequest Request, FEquipmentReloadStepResult& OutStep);
	[[nodiscard]] UE_API bool QueryReloadStep(FGameplayTag ResourceIdTag, FEquipmentReloadStepResult& Out) const;
	/** Trusted game-thread drivers only. Read Out.Disposition even on refusal. */
	[[nodiscard("Check both the return value and Out.Disposition, including on refusal.")]]
	UE_API bool ProcessReloadSignal(FEquipmentReloadEntryKey Key, const FEquipmentReloadSignal& Signal, FEquipmentReloadStepResult& Out);
	UE_API bool InterruptReload(FGameplayTag ResourceIdTag, const FEquipmentReloadHandle& Handle);
	UE_API bool RejectReloadRequest(FGameplayTag ResourceIdTag, FEquipmentReloadRequest Request);
	UE_API bool ReleaseReloadPrediction(FGameplayTag ResourceIdTag, FEquipmentReloadRequest Request, bool bRejected);
	UE_API bool ResetReloadProgress(FGameplayTag ResourceIdTag);
	UE_API bool SyncReloadVisualState(FGameplayTag ResourceIdTag, AActor* Target = nullptr);
	[[nodiscard]] UE_API bool IsTriggerBlockedByReload(FGameplayTag ResourceIdTag) const;

	FOnEquipmentReloadCorrection OnReloadCorrection;
	UE_API FEquipmentReloadRequest AllocateReloadRequest(int32 SourceSerial);
	UE_API void SyncAllReloadVisuals(AActor* Target);
	UE_API void AppendReloadTransition(int32 ComponentIndex, const FEquipmentReloadTransitionRecord& Record);
	[[nodiscard]] UE_API const FEquipmentReloadHistoryItem* FindReloadHistory(int32 ComponentIndex) const;
	UE_API void NotifyReloadHistory(int32 ComponentIndex, bool bFinal = false);

	/** Dispatches a local event to all component global systems, then native and Blueprint delegates. */
	UFUNCTION(BlueprintCallable, Category = "Equipment|Events")
	UE_API void BroadcastEquipmentEvent(const FEquipmentEvent& Event);

	/** Gameplay callers may inspect rows. State writes require a bound operation. */
	[[nodiscard]] UE_API FConstStructView GetReplicatedStateView(int32 ComponentIndex) const;
	[[nodiscard]] UE_API FConstStructView GetLocalStateView(int32 ComponentIndex) const;

	/** Captures persistent component states opted in via FEquipmentComponent::GetStatePersistence(). */
	UE_API void CapturePersistentStates(TArray<FEquipmentPersistentStateRecord>& OutRecords) const;

	/** Restore snapshot and transfer records by exact component type, stable ID and scope. */
	UE_API void ApplyPersistentStates(const TArray<FEquipmentPersistentStateRecord>& Records,
		TFunctionRef<void(int32, EEquipmentLoadoutIssue)> OnDiagnostic = [](int32, EEquipmentLoadoutIssue) {});

	/** Typed state lookup for a component struct and state struct. */
	template <typename TComponent, typename TState>
	[[nodiscard]] const TState* FindStateForComponent(int32 Occurrence = 0) const
	{
		static_assert(std::is_base_of_v<FEquipmentComponent, TComponent>, "TComponent must derive from FEquipmentComponent.");
		static_assert(std::is_base_of_v<FEquipmentComponentState, TState>, "TState must derive from FEquipmentComponentState.");

		const int32 ComponentIndex = FindComponentIndexByType(TComponent::StaticStruct(), Occurrence);
		if (ComponentIndex == INDEX_NONE)
		{
			return nullptr;
		}

		if (const TState* RepPtr = GetReplicatedStateView(ComponentIndex).GetPtr<TState>())
		{
			return RepPtr;
		}
		return GetLocalStateView(ComponentIndex).GetPtr<TState>();
	}

	/** Refreshes on registry changes outside the OnSlotted through OnUnslotted lifecycle. */
	UE_API void EnsureGlobalSystemsResolved() const;

	/** Returns the cached global system CDO for ComponentIndex, or nullptr. */
	[[nodiscard]] UE_API const UEquipmentGlobalSystem* GetResolvedGlobalSystem(int32 ComponentIndex) const;

	/** Optional override registry used by unit tests to isolate global system resolution from GEngine. */
	UE_API void SetGlobalSystemRegistryOverride(const UEquipmentGlobalSystemRegistry* InOverride);

	/** Ownership helpers (resolving via GetOuter()). */
	[[nodiscard]] UE_API UEquipmentManagerComponent* GetOwningManager() const;
	[[nodiscard]] UE_API AActor* GetOwnerActor() const;
	[[nodiscard]] UE_API APawn* GetOwnerPawn() const;
	[[nodiscard]] UE_API bool HasAuthority() const;
	[[nodiscard]] UE_API bool IsLocallyControlled() const;

	[[nodiscard]] const FEquipmentReplicatedStateList& GetReplicatedStates() const
	{
		return CommittedRoot.IsValid() ? CommittedRoot->ReplicatedStates : ReplicatedStates;
	}

	[[nodiscard]] const FEquipmentLocalStateArray& GetLocalStates() const
	{
		return LocalStates;
	}

private:
	friend struct FEquipmentTestAccess;
	friend class FEquipmentLocalSystemsTest;
	friend struct FEquipmentInstanceAccess;

	[[nodiscard]] UE_API FStructView GetMutableReplicatedStateView(int32 ComponentIndex);
	[[nodiscard]] UE_API FStructView GetMutableLocalStateView(int32 ComponentIndex);
	UE_API void MarkReplicatedStateDirty(int32 ComponentIndex);
	[[nodiscard]] static const UEquipmentGlobalSystem* BindResource(FEquipmentGlobalContext& Context, FGameplayTag ResourceId,
		FConstStructView& OutData, EEquipmentPaymentResult* PaymentStatus = nullptr);

	struct FDeliveredFeedback
	{
		FEquipmentPresentationEventId Id;
		FEquipmentComponentAddress Target;
		FGameplayTag Stage;
		FGameplayTag Signal;
	};
	TArray<FDeliveredFeedback> RecentFeedback;
	uint32 PresentationSequence{};

	void BindLocalSystems();
	void CompileLocalSchedules();
	void CompileSteps(UEquipmentInstance& DeclaringNode, EEquipmentLocalStageScope Scope, TArray<FEquipmentBoundStep>& Out);
	bool DispatchLocalNotification(FEquipmentLocalEvent Event, FEquipmentLocalStageTraits Traits);
	void UnbindLocalSystems();
	void EvaluateLocalStage(const FEquipmentLocalEvent& Event, FStructView MutablePayload, bool bReverseOrder);
	// The preset can be empty while defaults are live. Global hooks outlive the Local schedule on teardown.
	bool bLocalSystemsBound{};
	bool bTerminatingLocalStage{};
	UPROPERTY(Transient)
	TArray<FEquipmentBoundStep> LocalSchedule;
	UPROPERTY(Transient)
	TArray<FEquipmentBoundStep> PartitionSchedule;
	uint32 ScheduleRevision{};
	bool bDispatchingLocalStage{};
	TArray<FEquipmentLocalEvent> DeferredLocalStages;

	FEquipmentResourceOperation CurrentShotOperation;
	UPROPERTY(ReplicatedUsing = OnRep_ShotState)
	FEquipmentShotRuntime ShotRuntime;
#if WITH_DEV_AUTOMATION_TESTS
	friend class FEquipmentSpreadSpec;
#endif
	UFUNCTION()
	UE_API void OnRep_ShotState();

	/** Borrowed from the innermost synchronous use. Never retained across frames. */
	TArray<TUniqueFunction<void()>>* PendingResourceNotifications{};

	friend class FEquipmentTreeTest;

	UFUNCTION()
	void OnRep_TopologyManifest();

	void SetChild(FGameplayTag Slot, UEquipmentInstance* Child);
	void FinishTopology();
	void RebuildTreeData();
	void CompilePartitionCache();
	const TSharedPtr<const FEquipmentCompiledPartitionCache>& GetCompiledPartitionCache() const;
	void DispatchShotReactions(double Now);
	// Only execution hosts own an index. A reaction can change topology while the old snapshot is in use.
	TSharedPtr<const FEquipmentCompiledPartitionCache> PartitionCache;
#if WITH_DEV_AUTOMATION_TESTS
	mutable uint32 TreeWalksForTest{};
#endif
	void SetActiveModulePath(const TArray<FGameplayTag>& Path, uint16 RequestId = 0);
	void CommitModuleSelection();
	void PublishTopology();
	void CommitReadyTopology();
	void PublishShotState();
	void ReceiveState(const FEquipmentReplicatedStateItem& Item, bool bRemoval);
	void ReceiveShot(const FEquipmentPartitionShotStateItem& Item, bool bRemoval);
	void FinishReceivingState();
	void FlushPendingState();
	void FinalizeRemoval();
	void PurgeSerial(int32 Serial);
	void PurgeSupersededRows();
	void HarvestOutgoing(const TArray<int32>& Incoming);
	void RetainState(const FEquipmentReplicatedStateItem& Item);
	void CompleteDefinitionLoad(uint32 Generation, uint32 Revision, uint32 Digest);
	[[nodiscard]] bool ResolveTopologyDefinitions(TMap<int32, const UEquipmentDefinition*>& Out);
	friend struct FEquipmentReplicatedStateItem;
	friend struct FEquipmentReplicatedStateList;
	friend struct FEquipmentPartitionShotStateItem;
	friend struct FEquipmentPartitionShotStateList;

	UPROPERTY(ReplicatedUsing = OnRep_TopologyManifest)
	int32 InstanceSerialId{};

	UPROPERTY(ReplicatedUsing = OnRep_TopologyManifest)
	FEquipmentTopologyManifest TopologyManifest;

	UPROPERTY(Replicated)
	FEquipmentTopologyList Topology;

	UPROPERTY(Replicated)
	FEquipmentPartitionShotStateList ChildPartitionShotStates;

	UPROPERTY(Transient)
	FEquipmentAttachmentList Attachments;

	UPROPERTY(Transient)
	TObjectPtr<UEquipmentInstance> ParentInstance{};

	UPROPERTY(Transient)
	FGameplayTag AttachedSlotTag;

	UPROPERTY(Transient)
	TMap<int32, TObjectPtr<UEquipmentInstance>> CommittedNodes;

	UPROPERTY(Transient)
	TArray<FEquipmentAppliedNode> LastAppliedTreeNodes;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UEquipmentInstance>> LastAppliedTreeChildren;

	UPROPERTY(Transient)
	FEquipmentReplicatedStateList StagingReplicatedStates;

	// Only authority writes retained rows, and only until the individual node has ended its slot.
	UPROPERTY(Transient)
	FEquipmentReplicatedStateList RetainedStates;

	UPROPERTY(Transient)
	TMap<int32, FEquipmentPartitionShotStateItem> RetainedShotStates;

	UPROPERTY(Transient)
	TMap<FPrimaryAssetId, TObjectPtr<const UEquipmentDefinition>> PendingDefinitions;

	TMap<TPair<int32, int32>, uint32> PendingClientStateNotifications;
	TMap<int32, uint32> PendingClientShotUpdates;
	TArray<int32> FinalizedRemovedNodeSerials;
	TWeakObjectPtr<UEquipmentInstance> CommittedRoot;
	uint32 CommittedRevision{};
	uint32 CommittedDigest{};
	int32 CommittedActiveModuleSerialId{};
	uint16 CommittedActiveModuleRequestId{};
	uint32 LoadGeneration{};
	uint32 LoadingRevision{};
	uint32 LoadingDigest{};
	bool bLocalChild{};
	bool bInTeardown{};
	bool bCommittingTopology{};

	FEquipmentCompiledStats Stats;
	bool bBuildingTree{ false };
	TWeakObjectPtr<UEquipmentInstance> LastActiveModule;

#if WITH_DEV_AUTOMATION_TESTS
	friend class FEquipmentManagerSpec;
	friend class FCommonEquipmentResourceSpec;
#endif

	UFUNCTION()
	UE_API void OnRep_DefinitionId();

	UFUNCTION()
	UE_API void OnRep_SlotTag();

	UFUNCTION()
	UE_API void OnRep_SourceObject();

	void SetReadinessState(EEquipmentReadinessState NewState);
	void DispatchEventImmediate(const FEquipmentEvent& Event);
	void DispatchGlobalSystemReplicatedStateChanged(int32 ComponentIndex);
	void CancelPendingDefinitionLoad();

	UPROPERTY(ReplicatedUsing = OnRep_DefinitionId)
	FPrimaryAssetId DefinitionId;

	UPROPERTY(ReplicatedUsing = OnRep_SlotTag)
	FGameplayTag SlotTag;

	UPROPERTY(Replicated)
	FEquipmentReplicatedStateList ReplicatedStates;

	UPROPERTY(ReplicatedUsing = OnRep_SourceObject)
	TObjectPtr<UObject> SourceObject{ nullptr };

	UPROPERTY(Transient)
	TObjectPtr<const UEquipmentDefinition> Definition{ nullptr };

	UPROPERTY(Transient)
	FEquipmentLocalStateArray LocalStates;

	// Retain the exact CDOs that own setup, even after explicit unregistration.
	UPROPERTY(Transient)
	mutable TArray<TObjectPtr<const UEquipmentGlobalSystem>> ResolvedGlobalSystems;

	bool bGlobalSystemsPinned{ false };

	UPROPERTY(Transient)
	TObjectPtr<const UEquipmentGlobalSystemRegistry> GlobalSystemRegistryOverride{ nullptr };

	mutable uint32 CachedGlobalSystemRegistryGeneration{ 0 };
	TSharedPtr<FStreamableHandle> DefinitionLoadHandle;
	EEquipmentReadinessState ReadinessState{ EEquipmentReadinessState::WaitingForInstance };
	bool bLocalStatesInitialized{ false };
	bool bDefinitionLoadFailed{ false };

	bool bDispatchingEvent{ false };
	bool bEventLimitReached{ false };
	TArray<FEquipmentEvent> DeferredEvents;
};

#undef UE_API
