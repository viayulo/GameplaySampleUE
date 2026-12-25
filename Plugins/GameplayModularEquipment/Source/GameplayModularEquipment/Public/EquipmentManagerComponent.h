#pragma once

#include "Components/ActorComponent.h"
#include "EquipmentGlobalSystem.h"
#include "EquipmentInputTypes.h"
#include "EquipmentLocalSystem.h"
#include "Templates/SharedPointer.h"
#include "EquipmentLoadoutTypes.h"
#include "EquipmentSlotTypes.h"
#include "EquipmentTypes.h"
#include "GameplayTagContainer.h"
#include "Misc/Optional.h"
#include "Templates/Function.h"
#include "TimerManager.h"
#include "UObject/WeakObjectPtrTemplates.h"

#include "EquipmentManagerComponent.generated.h"

#define UE_API GAMEPLAYMODULAREQUIPMENT_API

struct FEquipmentAttachRegistry;
class USkeletalMeshComponent;
class AController;
class APawn;
class UEquipmentInputRoutingPolicy;
class UEquipmentInstance;
class UEquipmentLoadoutProvider;
class UEquipmentGlobalSystemRegistry;
class UEquipmentTransferHandler;
struct FEquipmentTriggerMode;
struct FStreamableHandle;

DECLARE_MULTICAST_DELEGATE(FOnEquipmentAttachTargetsChanged);
DECLARE_MULTICAST_DELEGATE_OneParam(FOnEquipmentLoadoutStatusNative, const FEquipmentLoadoutStatus& /*Status*/);
DECLARE_MULTICAST_DELEGATE_OneParam(FOnEquipmentReserveChanged, FGameplayTag /*ReserveResourceTag*/);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnEquipmentLoadoutStatusDynamic, const FEquipmentLoadoutStatus&, Status);
DECLARE_MULTICAST_DELEGATE_ThreeParams(FOnEquipmentAddedNative, UEquipmentInstance* /*Instance*/, FGameplayTag /*SlotTag*/, AActor* /*Instigator*/);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FOnEquipmentAddedDynamic, UEquipmentInstance*, Instance, FGameplayTag, SlotTag, AActor*, Instigator);
DECLARE_MULTICAST_DELEGATE_ThreeParams(FOnEquipmentRemovedNative, const FEquipmentSnapshotEntry& /*Snapshot*/, FGameplayTag /*RemoveReason*/, AActor* /*Instigator*/);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FOnEquipmentRemovedDynamic, const FEquipmentSnapshotEntry&, Snapshot, FGameplayTag, RemoveReason, AActor*, Instigator);
DECLARE_MULTICAST_DELEGATE_FiveParams(FOnEquipmentTriggerModeChanging, UEquipmentInstance& /*Instance*/, int32 /*ComponentIndex*/, int32 /*OldModeIndex*/, int32 /*NewModeIndex*/, bool& /*bOutBlock*/);
DECLARE_MULTICAST_DELEGATE_ThreeParams(FOnEquipmentTriggerModeChangedNative, UEquipmentInstance& /*Instance*/, int32 /*ComponentIndex*/, int32 /*NewModeIndex*/);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FOnEquipmentTriggerModeChangedDynamic, UEquipmentInstance*, Instance, int32, ComponentIndex, int32, NewModeIndex);
DECLARE_MULTICAST_DELEGATE_OneParam(FOnEquipmentManagerTickNative, float /*DeltaTime*/);

/**
 * Pawn-hosted actor component managing equipment slots, 5-state lifecycle transitions,
 * client-predicted equipping/swapping, wielding occupancy, and attach targets.
 */
UCLASS(MinimalAPI, ClassGroup = (Equipment), meta = (BlueprintSpawnableComponent))
class UEquipmentManagerComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UE_API UEquipmentManagerComponent();

	/** Extension modules own their wire types. Only the owning connection receives these subobjects. */
	UE_API void RegisterOwnerExtension(UObject& Extension);
	[[nodiscard]] const auto& GetOwnerExtensions() const { return OwnerExtensionSubObjects; }

	/** Unreliable, live-only presentation. Clients cannot request a shot or payment through this RPC. */
	UFUNCTION(NetMulticast, Unreliable)
	UE_API void MulticastStageFeedback(UEquipmentInstance* Root, int32 TargetSerial, int32 ComponentIndex,
		FGameplayTag StageTag, FGameplayTag SignalTag, FName VariantId, FVector Origin, FEquipmentPresentationEventId EventId);

	/** Broadcast locally whenever the attach target registry is modified. */
	FOnEquipmentAttachTargetsChanged OnAttachTargetsChangedNative;

	/** Authority loadout lifecycle delegates (native and BlueprintAssignable). */
	FOnEquipmentLoadoutStatusNative OnLoadoutAppliedNative;

	UPROPERTY(BlueprintAssignable, Category = "Equipment|Loadout")
	FOnEquipmentLoadoutStatusDynamic OnLoadoutApplied;

	FOnEquipmentLoadoutStatusNative OnLoadoutFailedNative;

	UPROPERTY(BlueprintAssignable, Category = "Equipment|Loadout")
	FOnEquipmentLoadoutStatusDynamic OnLoadoutFailed;

	/** Authority add/remove delegates (native and BlueprintAssignable). */
	FOnEquipmentAddedNative OnEquipmentAddedNative;

	UPROPERTY(BlueprintAssignable, Category = "Equipment|Transfer")
	FOnEquipmentAddedDynamic OnEquipmentAdded;

	FOnEquipmentRemovedNative OnEquipmentRemovedNative;

	UPROPERTY(BlueprintAssignable, Category = "Equipment|Transfer")
	FOnEquipmentRemovedDynamic OnEquipmentRemoved;

	/** Broadcast before switching trigger modes; listeners may set bOutBlock = true to veto the switch. */
	FOnEquipmentTriggerModeChanging OnTriggerModeChanging;

	/** Broadcast after trigger mode switches on authority or client prediction. */
	FOnEquipmentTriggerModeChangedNative OnTriggerModeChangedNative;

	UPROPERTY(BlueprintAssignable, Category = "Equipment|Trigger")
	FOnEquipmentTriggerModeChangedDynamic OnTriggerModeChanged;

	/** Tick hook for equipment components requesting conditional manager ticking. */
	FOnEquipmentManagerTickNative OnManagerTickNative;

	//~ Begin UActorComponent Interface
	UE_API virtual void OnRegister() override;
	UE_API virtual void BeginPlay() override;
	UE_API virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	UE_API virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
	UE_API virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	//~ End UActorComponent Interface

	/** Public request API — works identically on authority (server/AI) and owning client (predicted). */
	UFUNCTION(BlueprintCallable, Category = "Equipment|Slots")
	UE_API void RequestEquipSlot(FGameplayTag SlotTag, FGameplayTag PreferredPoint = FGameplayTag());

	UFUNCTION(BlueprintCallable, Category = "Equipment|Slots")
	UE_API void RequestUnequipSlot(FGameplayTag SlotTag);

	UFUNCTION(BlueprintCallable, Category = "Equipment|Slots")
	UE_API void RequestSwapToSlot(FGameplayTag SlotTag, FGameplayTag PreferredPoint = FGameplayTag());

	/**
	 * Pure, deterministic transition planner.
	 * Evaluates slot conflicts, alternate points, additional occupied points, interruption math, and swap phases.
	 */
	[[nodiscard]] static UE_API TOptional<FEquipmentTransitionPlan> ResolveEquipPlan(
		const TArray<FEquipmentSlotConfig>& InSlotConfigs,
		const TMap<FGameplayTag, FEquipmentSlotStateSnapshot>& CurrentStates,
		const FEquipmentEquipRequest& Request,
		FGameplayTag& OutRejectReason);

	[[nodiscard]] static UE_API TOptional<FEquipmentTransitionPlan> ResolveEquipPlan(
		const TArray<FEquipmentSlotConfig>& InSlotConfigs,
		const FEquipmentSlotList& InSlotList,
		const FEquipmentEquipRequest& Request,
		FGameplayTag& OutRejectReason);

	/** Single diff routine: reconciles Effective State against LastAppliedStates[SlotTag] and dispatches hooks. */
	UE_API void ApplyEffectiveSlotState(FGameplayTag SlotTag, EEquipmentTransitionFlags ExtraFlags = EEquipmentTransitionFlags::None);

	/** Replication notifications invoked by FEquipmentSlotEntry / FEquipmentSlotList callbacks. */
	UE_API void MarkSlotDirtyFromReplication(FGameplayTag SlotTag);
	UE_API void FlushReplicatedDirtySlots();

	/** Each registration owns one removable entry in the point priority stack. */
	UFUNCTION(BlueprintCallable, Category = "Equipment|Attach")
	[[nodiscard]] UE_API FEquipmentAttachTargetHandle RegisterAttachTarget(FGameplayTag PointTag, const FEquipmentAttachTarget& Target,
		int32 Priority = 0, FName ProviderId = NAME_None);

	UFUNCTION(BlueprintCallable, Category = "Equipment|Attach")
	UE_API void UnregisterAttachTarget(FEquipmentAttachTargetHandle Handle);

	[[nodiscard]] UE_API FEquipmentAttachTargetHandle RegisterProvidedTarget(UEquipmentInstance& Node, int32 ComponentIndex,
		USceneComponent& Scene, const FEquipmentProvidedAttachTarget& Target, int32 EntryIndex);
	UE_API void SetAttachConsumer(UEquipmentInstance& Node, int32 ComponentIndex, USceneComponent* Scene,
		FGameplayTag Point = {}, const FTransform& Offset = FTransform::Identity, bool bHideWhenUnattached = false);
	UE_API void RefreshAttachTargets();
	UE_API void SetEquipmentBoneHidden(USkeletalMeshComponent& Parent, FName Bone, bool bHidden);

	UFUNCTION(BlueprintPure, Category = "Equipment|Attach")
	[[nodiscard]] UE_API bool FindAttachTarget(FGameplayTag PointTag, FEquipmentAttachTarget& OutTarget) const;

	[[nodiscard]] const TMap<FGameplayTag, FEquipmentAttachTarget>& GetAttachTargets() const
	{
		return AttachTargets;
	}

	/** Resource provider API (optional reserve inventory/quiver lookup via IEquipmentResourceProviderInterface). */
	UFUNCTION(BlueprintCallable, Category = "Equipment|Resource")
	UE_API void SetResourceProvider(UObject* InProvider);

	UFUNCTION(BlueprintPure, Category = "Equipment|Resource")
	[[nodiscard]] UE_API UObject* ResolveResourceProvider() const;

	/** Authority pickup helper. Publishes the tag after a successful provider credit. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Equipment|Resource")
	[[nodiscard]] UE_API float AddReserveResource(FGameplayTag ReserveResourceTag, float Amount);

	/** Call after an external change or local provider replication. An empty tag refreshes every pool. */
	UFUNCTION(BlueprintCallable, Category = "Equipment|Resource")
	UE_API void NotifyReserveChanged(FGameplayTag ReserveResourceTag = FGameplayTag());

	FOnEquipmentReserveChanged OnReserveChangedNative;

	/** Derives all currently occupied wielding points on demand from Effective State. */
	UFUNCTION(BlueprintPure, Category = "Equipment|Wielding")
	[[nodiscard]] UE_API FGameplayTagContainer GetOccupiedWieldingPoints() const;

	/** Resolves Effective State for SlotTag (predicted overlay on owning client if pending, else replicated). */
	[[nodiscard]] UE_API bool GetEffectiveSlotState(FGameplayTag SlotTag, FEquipmentSlotStateSnapshot& OutState, uint16* OutPredictedRequestId = nullptr) const;

	/** Returns the effective UEquipmentInstance currently in SlotTag, or nullptr. */
	UFUNCTION(BlueprintPure, Category = "Equipment|Slots")
	[[nodiscard]] UE_API UEquipmentInstance* GetSlotInstance(FGameplayTag SlotTag) const;

	[[nodiscard]] const TArray<FEquipmentSlotConfig>& GetSlotConfigs() const { return SlotConfigs; }
	[[nodiscard]] EEquipmentSwapPolicy GetSwapPolicy() const { return SwapPolicy; }
	[[nodiscard]] float GetServerEquipReadyTolerance() const { return ServerEquipReadyTolerance; }
	[[nodiscard]] uint16 GetLastAckedRequestId() const { return LastAckedRequestId; }
	[[nodiscard]] const TMap<FGameplayTag, FEquipmentPredictedSlotEntry>& GetPredictedOverlay() const { return PredictedOverlay; }
	[[nodiscard]] const TMap<FGameplayTag, FEquipmentSlotStateSnapshot>& GetLastAppliedStates() const { return LastAppliedStates; }
	[[nodiscard]] const TOptional<FEquipmentRejectionInfo>& GetLastRejection() const { return LastRejection; }
	[[nodiscard]] const FEquipmentSlotList& GetSlotList() const { return SlotList; }
	[[nodiscard]] UE_API FGameplayTag ResolveHolsterPoint(FGameplayTag SlotTag, const UEquipmentInstance* Instance) const;

	/** Returns server world time (GameState::GetServerWorldTimeSeconds, falling back to World time or test override). */
	[[nodiscard]] UE_API double GetServerWorldTimeSeconds() const;

	/** Authority-only slot assignment helpers (used internally and by tests / Add & Remove). */
	[[nodiscard]] UE_API bool SlotInstanceInternal(FGameplayTag SlotTag, UEquipmentInstance* Instance);
	UE_API bool UnslotInstanceInternal(FGameplayTag SlotTag, FGameplayTag RemoveReason);

	UFUNCTION(BlueprintCallable, Category = "Equipment|Attachments")
	UE_API bool RequestSetActiveModule(UEquipmentInstance* RootInstance, const TArray<FGameplayTag>& ModuleSlotPath);
	bool RequestSetActiveModule(UEquipmentInstance* RootInstance, FGameplayTag Tag)
	{
		return RequestSetActiveModule(RootInstance, Tag.IsValid() ? TArray<FGameplayTag>{ Tag } : TArray<FGameplayTag>{});
	}

	[[nodiscard]] UE_API const FEquipmentSlotEntry* FindRootSlotEntryForInstance(const UEquipmentInstance* Instance) const;
	[[nodiscard]] bool IsInstanceAttachedToLiveSlot(const UEquipmentInstance* Instance) const { return FindRootSlotEntryForInstance(Instance) != nullptr; }

	UFUNCTION(BlueprintPure, Category = "Equipment|Attachments")
	[[nodiscard]] UE_API bool CanAttachPart(const FEquipmentAttachPartParams& Params) const;

	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Equipment|Attachments")
	[[nodiscard]] UE_API UEquipmentInstance* AttachPartToEquipment(const FEquipmentAttachPartParams& Params);

	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Equipment|Attachments")
	[[nodiscard]] UE_API bool DetachPartFromEquipment(UEquipmentInstance* Parent, FGameplayTag Slot);

	/** Loadout API (§5.6). Authority-only except Capture / GetLoadoutStatus. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Equipment|Loadout")
	UE_API void ApplyLoadout();

	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Equipment|Loadout")
	UE_API void ResetAndReapplyLoadout();

	UFUNCTION(BlueprintPure, Category = "Equipment|Loadout")
	UE_API FEquipmentLoadoutSnapshot CaptureLoadoutSnapshot() const;

	[[nodiscard]] UE_API bool CaptureSlotSnapshot(FGameplayTag SlotTag, FEquipmentSnapshotEntry& OutEntry) const;

	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Equipment|Loadout")
	UE_API void ApplyLoadoutSnapshot(const FEquipmentLoadoutSnapshot& Snapshot);

	UFUNCTION(BlueprintPure, Category = "Equipment|Loadout")
	[[nodiscard]] const FEquipmentLoadoutStatus& GetLoadoutStatus() const { return LoadoutStatus; }

	/** Includes direct restores that did not start a resolution cycle. Details stay on authority. */
	UFUNCTION(BlueprintPure, BlueprintAuthorityOnly, Category = "Equipment|Loadout")
	[[nodiscard]] const FEquipmentLoadoutApplyReport& GetLastLoadoutApplyReport() const { return LastLoadoutApplyReport; }

	/** Add / Remove / Transfer API (§5.7). */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Equipment|Transfer")
	UE_API UEquipmentInstance* AddEquipment(const FEquipmentAddParams& Params);

	UE_API bool RemoveEquipment(FGameplayTag SlotTag, FGameplayTag RemoveReason, FEquipmentSnapshotEntry* OutSnapshot = nullptr, AActor* Instigator = nullptr);

	/** Authority only. Rechecks the occupant and a read-only condition across transfer and snapshot callbacks. */
	UE_API bool RemoveEquipmentIf(FGameplayTag SlotTag, UEquipmentInstance* ExpectedInstance, FGameplayTag RemoveReason,
		TFunctionRef<bool()> CanCommit, FEquipmentSnapshotEntry* OutSnapshot = nullptr, AActor* Instigator = nullptr);

	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Equipment|Transfer", meta = (DisplayName = "Remove Equipment"))
	UE_API bool K2_RemoveEquipment(FGameplayTag SlotTag, FGameplayTag RemoveReason, FEquipmentSnapshotEntry& OutSnapshot, AActor* Instigator = nullptr);

	UFUNCTION(BlueprintCallable, Category = "Equipment|Transfer")
	UE_API void RequestRemoveEquipment(FGameplayTag SlotTag, FGameplayTag ReasonTag);

	/** Pure Tag Input Router & Conditional Tick API (§6). */
	UFUNCTION(BlueprintCallable, Category = "Equipment|Input")
	UE_API void HandleRawInput(FGameplayTag InputTag, EEquipmentInputEvent Event);

	/** Like HandleRawInput(Pressed), returning the local route id for binding-scoped release or cancellation. */
	[[nodiscard("Keep the press ID to release or cancel the same input route.")]]
	UE_API uint64 BeginInputPress(FGameplayTag InputTag);

	/** Returns a fresh press ID or zero. Rejected candidates never dispatch Pressed. */
	[[nodiscard("Zero means no press was dispatched. Keep a successful ID for release or cancellation.")]]
	UE_API uint64 TryBeginInputPress(FGameplayTag InputTag, const FEquipmentInputPressFilter& Filter);

	UE_API void SetInputRoutingPolicy(const UEquipmentInputRoutingPolicy* InPolicy);
	[[nodiscard]] const UEquipmentInputRoutingPolicy* GetInputRoutingPolicy() const { return InputRoutingPolicy.Get(); }
	[[nodiscard]] const TMap<FGameplayTag, FEquipmentActiveInputRoute>& GetActiveInputRoutes() const { return ActiveInputRoutes; }

	UE_API void SetTickRequester(FName RequesterKey, bool bNeedsTick);
	UE_API void UpdateComponentTickEnabled();

	/** Trigger Mode Switching API (§7.4). */
	UFUNCTION(BlueprintCallable, Category = "Equipment|Trigger")
	UE_API bool RequestSetTriggerMode(UEquipmentInstance* Instance, int32 ComponentIndex, int32 NewModeIndex);

	UFUNCTION(BlueprintCallable, Category = "Equipment|Trigger")
	UE_API bool RequestCycleTriggerMode(UEquipmentInstance* Instance, int32 ComponentIndex);

	UFUNCTION(BlueprintPure, Category = "Equipment|Trigger")
	[[nodiscard]] UE_API int32 GetEffectiveTriggerModeIndex(const UEquipmentInstance* Instance, int32 ComponentIndex) const;

	[[nodiscard]] UE_API const FEquipmentTriggerMode* GetEffectiveTriggerMode(const UEquipmentInstance* Instance, int32 ComponentIndex) const;
	[[nodiscard]] UE_API bool HasPredictedTriggerMode(const UEquipmentInstance* Instance, int32 ComponentIndex, uint16* OutRequestId = nullptr) const;

	/** Deterministic test helpers (for unit tests without a running world/timer loop). */
	[[nodiscard]] UE_API int32 GetBoneHideCountForTest(USkeletalMeshComponent& Parent, FName Bone) const;
	UE_API void CompleteTransitionForTest(FGameplayTag SlotTag);
	UE_API void SetWorldTimeOverrideForTest(TOptional<double> InTimeOverride);
	UE_API void SetGlobalSystemRegistryOverrideForTest(const UEquipmentGlobalSystemRegistry* InOverride);
	UE_API void SetSlotConfigsForTest(TArray<FEquipmentSlotConfig> InSlotConfigs);
	UE_API void SetSwapPolicyForTest(EEquipmentSwapPolicy InSwapPolicy);
	UE_API uint16 SimulatePredictedRequestForTest(EEquipmentRequestKind Kind, FGameplayTag SlotTag, FGameplayTag PreferredPoint = FGameplayTag());
	UE_API void SimulateServerAckForTest(uint16 AckedRequestId);
	UE_API void SimulateServerRejectForTest(uint16 RejectedRequestId, FGameplayTag ReasonTag);
	UE_API void SetReplicatedSlotStateForTest(FGameplayTag SlotTag, const FEquipmentSlotStateSnapshot& Snapshot);
	UE_API void SetDefaultLoadoutForTest(TArray<FEquipmentDefaultLoadoutEntry> InDefaultLoadout);
	UE_API void SetLoadoutProvidersForTest(TArray<UEquipmentLoadoutProvider*> InProviders, bool bInFallbackOnFailure = false);
	UE_API void SetTransferHandlerForTest(UEquipmentTransferHandler* InHandler);
	UE_API void RegisterDefinitionForTest(const UEquipmentDefinition* InDefinition);
	UE_API void SimulateProviderTimeoutForTest();
	UE_API uint16 SimulatePredictedTriggerModeForTest(UEquipmentInstance* Instance, int32 ComponentIndex, int32 NewModeIndex);
	[[nodiscard]] const TArray<FEquipmentNetInputEvent>& GetPendingServerInputEventsForTest() const { return PendingServerInputEvents; }
	UE_API void SimulateServerHandleActionInputsForTest(const TArray<FEquipmentNetInputEvent>& Events);
	UE_API void TickManagerForTest(float DeltaTime);
	UE_API void SetSimulatePredictingClientForTest(bool bInSimulate);
	[[nodiscard]] bool IsSimulatingPredictingClientForTest() const { return bSimulatePredictingClientForTest; }

	/** Returns true if the manager is acting as a predicting owning client (autonomous proxy). */
	[[nodiscard]] UE_API bool IsPredictingOwnerClient() const;

	/** Helper used by Gameplay Debugger to read the component info truncation CVar. */
	[[nodiscard]] static UE_API int32 GetMaxComponentInfoCharsCVar();

protected:
	/** Designer-configured slots on this pawn. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Equipment|Slots")
	TArray<FEquipmentSlotConfig> SlotConfigs;

	/** Determines whether conflicting items finish unequipping before the new item begins equipping. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Equipment|Slots")
	EEquipmentSwapPolicy SwapPolicy{ EEquipmentSwapPolicy::Sequential };

	/** Designer-configured attach targets resolved against the owning pawn on BeginPlay. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Equipment|Attach")
	TArray<FEquipmentAttachTargetConfig> DefaultAttachTargets;

	/** Maximum number of concurrent un-acked predicted equip requests on the owning client. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Equipment|Network", meta = (ClampMin = "1", UIMin = "1", UIMax = "16"))
	int32 MaxPendingEquipRequests{ 8 };

	/** Server-side equip/unequip/swap RPC rate limit (requests per second). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Equipment|Network", meta = (ClampMin = "1.0", UIMin = "1.0", UIMax = "60.0"))
	float MaxEquipRequestsPerSecond{ 15.0f };

	/** Server latency tolerance (seconds) for treating an Equipping instance as ready for input/use. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Equipment|Network", meta = (ClampMin = "0.0", UIMin = "0.0", UIMax = "0.5", Units = "s"))
	float ServerEquipReadyTolerance{ 0.1f };

	/** Default items spawned if no loadout provider supplies a loadout. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Equipment|Loadout")
	TArray<FEquipmentDefaultLoadoutEntry> DefaultLoadout;

	/** Asynchronous loadout providers evaluated in order on authority. */
	UPROPERTY(EditAnywhere, Instanced, BlueprintReadOnly, Category = "Equipment|Loadout")
	TArray<TObjectPtr<UEquipmentLoadoutProvider>> LoadoutProviders;

	/** Controls when initial loadout resolution runs automatically on authority. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Equipment|Loadout")
	EEquipmentLoadoutApplyTiming ApplyTiming{ EEquipmentLoadoutApplyTiming::OnPossessed };

	/** If true, applies DefaultLoadout even when a provider fails or times out (after broadcasting OnLoadoutFailed). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Equipment|Loadout")
	bool bFallbackToDefaultOnProviderFailure{ false };

	/** Timeout in seconds for each asynchronous loadout provider query. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Equipment|Loadout", meta = (ClampMin = "0.1", UIMin = "1.0", UIMax = "30.0", Units = "s"))
	float ProviderTimeoutSeconds{ 10.0f };

	/** Optional authority handler validating and reacting to Add/Remove/Transfer calls. */
	UPROPERTY(EditAnywhere, Instanced, BlueprintReadOnly, Category = "Equipment|Transfer")
	TObjectPtr<UEquipmentTransferHandler> TransferHandler{ nullptr };

	/** Pure-tag routing policy mapping physical InputTags to occupied wielding points and action tags. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Equipment|Input")
	TObjectPtr<const UEquipmentInputRoutingPolicy> InputRoutingPolicy{ nullptr };

private:
	// Private, non-owning helpers. All replicated data and UObject references live on this component.
	struct FModulePrediction
	{
		uint16 RequestId{};
		TArray<FGameplayTag> Path;
		TWeakObjectPtr<UEquipmentInstance> Expected;
	};
	TMap<TWeakObjectPtr<UEquipmentInstance>, FModulePrediction> PredictedActiveModules;
	void NotifyModuleChanged(UEquipmentInstance& Root);
	UFUNCTION(Server, Reliable)
	UE_API void Server_RequestSetActiveModule(uint16 RequestId, UEquipmentInstance* RootInstance,
		const TArray<FGameplayTag>& ModuleSlotPath, int32 ExpectedModuleSerial);

	friend struct FEquipmentManagerAccess;
	int32 NextInstanceSerialId{ 1 };
	[[nodiscard]] int32 AllocateInstanceSerialId();
	void RegisterInstanceTreeSubObjects(UEquipmentInstance& Root);
	void UnregisterInstanceTreeSubObjects(UEquipmentInstance& Root);
	void ReplaceChild(UEquipmentInstance& Parent, FGameplayTag Slot, UEquipmentInstance* Child);

#if WITH_DEV_AUTOMATION_TESTS
	friend class FEquipmentInputSpec;
	friend class FEquipmentTriggerSpec;
	friend class FEquipmentManagerSpec;
#endif

	UFUNCTION(Server, Reliable)
	UE_API void Server_RequestEquip(uint16 RequestId, FGameplayTag SlotTag, UEquipmentInstance* ExpectedInstance, FGameplayTag PreferredPoint);

	UFUNCTION(Server, Reliable)
	UE_API void Server_RequestUnequip(uint16 RequestId, FGameplayTag SlotTag, UEquipmentInstance* ExpectedInstance);

	UFUNCTION(Server, Reliable)
	UE_API void Server_RequestSwapToSlot(uint16 RequestId, FGameplayTag SlotTag, UEquipmentInstance* ExpectedInstance, FGameplayTag PreferredPoint);

	UFUNCTION(Client, Reliable)
	UE_API void Client_RejectEquipRequest(uint16 RequestId, FGameplayTag ReasonTag);

	UFUNCTION(Server, Reliable)
	UE_API void Server_RequestRemoveEquipment(FGameplayTag SlotTag, UEquipmentInstance* ExpectedInstance, FGameplayTag ReasonTag);

	UFUNCTION(Server, Reliable)
	UE_API void Server_HandleActionInputs(const TArray<FEquipmentNetInputEvent>& Events);

	UFUNCTION(Server, Reliable)
	UE_API void Server_RequestSetTriggerMode(uint16 RequestId, UEquipmentInstance* Root, int32 NodeSerialId, int32 ComponentIndex, int32 NewModeIndex);

	UFUNCTION()
	UE_API void OnRep_LastAckedRequestId();

	UFUNCTION()
	UE_API void HandlePawnControllerChanged(APawn* Pawn, AController* OldController, AController* NewController);
	void ResetControllerState();

	void HandleRequestInternal(EEquipmentRequestKind Kind, FGameplayTag SlotTag, FGameplayTag PreferredPoint);
	void ExecuteAuthorityRequest(EEquipmentRequestKind Kind, FGameplayTag SlotTag, FGameplayTag PreferredPoint,
		UEquipmentInstance* ExpectedInstance, TOptional<uint16> ClientRequestId = {});

	void OnAuthorityTransitionTimerExpired(FGameplayTag SlotTag, TWeakObjectPtr<UEquipmentInstance> ExpectedInstance);
	void OnPredictedTransitionTimerExpired(FGameplayTag SlotTag, TWeakObjectPtr<UEquipmentInstance> ExpectedInstance, uint16 RequestId);

	void EnsureAllConfiguredSlotsExist();
	[[nodiscard]] bool HasSlotConfig(FGameplayTag SlotTag) const;
	[[nodiscard]] TMap<FGameplayTag, FEquipmentSlotStateSnapshot> BuildCurrentStateMap(bool bIncludePredictedOverlay) const;
	[[nodiscard]] bool CheckServerRateLimit(double Now);
	[[nodiscard]] bool AcceptClientRequest(uint16 RequestId);

	void BindInstanceReadinessCallback(UEquipmentInstance* Instance);
	void UnbindInstanceReadinessCallback(UEquipmentInstance& Instance);
	void HandleInstanceReadinessChanged(UEquipmentInstance& Instance, EEquipmentReadinessState NewState);

	void ClearActiveLoadoutProvider();
	void PublishLoadoutReport(FEquipmentLoadoutApplyReport Report, bool bUpdateStatus = true);

	[[nodiscard]] FGameplayTag ResolveTargetSlotForAdd(const UEquipmentDefinition& Def, FGameplayTag RequestedSlotTag) const;
	[[nodiscard]] FGameplayTag EquipInstanceDirectlyForLoadout(FGameplayTag SlotTag, FGameplayTag PreferredPoint, uint64 Generation);

	bool ExecuteAuthoritySetTriggerMode(uint16 RequestId, UEquipmentInstance* Instance, int32 ComponentIndex, int32 NewModeIndex);
	void ApplyTriggerModeChange(UEquipmentInstance& Instance, int32 ComponentIndex, int32 ModeIndex);

	UPROPERTY(Replicated)
	FEquipmentSlotList SlotList;

	UPROPERTY(Replicated, Transient)
	TArray<TObjectPtr<UObject>> OwnerExtensionSubObjects;

	UPROPERTY(ReplicatedUsing = OnRep_LastAckedRequestId)
	uint16 LastAckedRequestId{ 0 };

	UPROPERTY(Replicated)
	FEquipmentLoadoutStatus LoadoutStatus;

	FEquipmentLoadoutApplyReport LastLoadoutApplyReport;

	void RegisterDefaultTarget(FGameplayTag Point, const FEquipmentAttachTarget& Target, int32 Index);
	TSharedPtr<FEquipmentAttachRegistry> AttachRegistry;
	/** Highest-ranked valid candidate per point, before consumer-specific cycle filtering. */
	TMap<FGameplayTag, FEquipmentAttachTarget> AttachTargets;

	/** Owning-client active predicted slot states keyed by SlotTag. */
	TMap<FGameplayTag, FEquipmentPredictedSlotEntry> PredictedOverlay;

	/** Reserve incoming points before stow hooks, then wait for live blockers on sequential swaps. */
	struct FQueuedPhaseStep
	{
		uint64 PlanId{};
		uint16 RequestId{ 0 };
		FEquipmentTransitionStep Step;
		FGameplayTagContainer RequiredPoints;
		TOptional<uint64> LoadoutGeneration;
		bool bPreparing{ true };
		bool bSequential{};
	};
	uint64 NextTransitionPlanId{ 1 };
	TArray<FQueuedPhaseStep> QueuedAuthorityPhases;
	TArray<FQueuedPhaseStep> QueuedPredictedPhases;

	/** Last applied effective state per slot (for single-diff ApplyEffectiveSlotState). */
	TMap<FGameplayTag, FEquipmentSlotStateSnapshot> LastAppliedStates;

	/** Retain each applied item through its last teardown hook, even after removal from SlotList. */
	UPROPERTY(Transient)
	TMap<FGameplayTag, TObjectPtr<UEquipmentInstance>> LifecycleInstances;

	/** Only the instance currently held in LifecycleInstances can supply a slot's removal reason. */
	TMap<FGameplayTag, FGameplayTag> PendingRemoveReasons;

	/** Active transition completion timers keyed by SlotTag. */
	TMap<FGameplayTag, FTimerHandle> AuthorityTransitionTimers;
	TMap<FGameplayTag, FTimerHandle> PredictedTransitionTimers;

	/** Pending replicated slots marked dirty by FastArray callbacks, flushed in PostReplicatedReceive. */
	TSet<FGameplayTag> PendingReplicatedDirtySlots;

	/** Instances whose OnReadinessChanged delegate is currently bound to this manager. */
	TMap<TWeakObjectPtr<UEquipmentInstance>, FDelegateHandle> BoundReadinessHandles;

	/** Re-entrancy guard for ApplyEffectiveSlotState. */
	int32 ApplyStateDepth{ 0 };
	bool bLifecycleLimitReached{ false };
	TArray<TPair<FGameplayTag, EEquipmentTransitionFlags>> DeferredApplySlots;

	/** Monotonic server equip sequence counter & client RequestId generator. */
	uint64 NextEquipSequenceNumber{ 1 };
	uint16 LocalNextRequestId{ 0 };

	/** Server RPC rate-limiter window state. */
	double RateLimitWindowStart{ -1.0 };
	int32 RateLimitRequestCount{ 0 };

	/** Last rejection for Gameplay Debugger display. */
	TOptional<FEquipmentRejectionInfo> LastRejection;

	/** Test overrides. */
	TOptional<double> WorldTimeOverrideForTest;
	bool bSimulatePredictingClientForTest{ false };
	UPROPERTY(Transient)
	TObjectPtr<const UEquipmentGlobalSystemRegistry> GlobalSystemRegistryOverrideForTest{ nullptr };

	/** Loadout resolution tracking (authority only). */
	bool bHasInitiatedLoadout{ false };
	uint64 LoadoutResolutionGeneration{ 0 };
	int32 ActiveLoadoutProviderIndex{ INDEX_NONE };
	FName ActiveLoadoutProviderSource{ NAME_None };
	FTimerHandle LoadoutProviderTimeoutTimer;
	TArray<TSharedPtr<FStreamableHandle>> PendingLoadoutAssetHandles;

	UPROPERTY(Transient)
	TArray<TObjectPtr<const UEquipmentDefinition>> PendingLoadoutDefinitions;

	UPROPERTY(Transient)
	TMap<FPrimaryAssetId, TObjectPtr<const UEquipmentDefinition>> TestRegisteredDefinitions;

	/** Input routing cache, latching, and network batching (§6). */
	uint64 OccupancyGeneration{ 1 };
	uint64 CachedRoutePolicyGeneration{ 0 };
	TMap<FGameplayTag, const FEquipmentInputRouteRule*> CachedRouteRules;
	TMap<FGameplayTag, FEquipmentActiveInputRoute> ActiveInputRoutes;
	uint64 LastInputPressId{ 0 };
	uint64 LastInputTargetId{};
	TArray<FEquipmentLatchedInputTarget> ServerLatchedInputs;
	TArray<FEquipmentNetInputEvent> PendingServerInputEvents;
	TSet<FName> ExternalTickRequesters;

	/** Owner-predicted trigger mode overlay (§7.4), sharing RequestId / LastAckedRequestId. */
	struct FPredictedTriggerModeKey
	{
		TWeakObjectPtr<UEquipmentInstance> Instance;
		int32 ComponentIndex{ INDEX_NONE };

		[[nodiscard]] bool operator==(const FPredictedTriggerModeKey& Other) const
		{
			return Instance == Other.Instance && ComponentIndex == Other.ComponentIndex;
		}

		[[nodiscard]] friend uint32 GetTypeHash(const FPredictedTriggerModeKey& Key)
		{
			return HashCombine(GetTypeHash(Key.Instance), ::GetTypeHash(Key.ComponentIndex));
		}
	};
	struct FPredictedTriggerModeEntry
	{
		uint16 RequestId{ 0 };
		int32 ModeIndex{ 0 };
	};
	TMap<FPredictedTriggerModeKey, FPredictedTriggerModeEntry> PredictedTriggerModes;

	void TickManagerInternal(float DeltaTime);

	/** Optional explicit external reserve provider implementing UEquipmentResourceProviderInterface. */
	TWeakObjectPtr<UObject> ResourceProviderOverride;
};

#undef UE_API
