#include "EquipmentInstance.h"

#include "Manager/EquipmentManagerAccess.h"
#include "Containers/Map.h"
#include "Engine/AssetManager.h"
#include "Engine/StreamableManager.h"
#include "Engine/World.h"
#include "EquipmentComponent.h"
#include "EquipmentGlobalSystem.h"
#include "EquipmentDefinition.h"
#include "EquipmentGlobalContext.h"
#include "Math/UnrealMathUtility.h"
#include "EquipmentLoadoutTypes.h"
#include "EquipmentLog.h"
#include "EquipmentManagerComponent.h"
#include "EquipmentReloadCoordinatorComponent.h"
#include "EquipmentGlobalSystemRegistry.h"
#include "EquipmentResourceBinding.h"
#include "EquipmentReloadHistory.h"
#include "Containers/AllowShrinking.h"
#include "EquipmentResourceTypes.h"
#include "EquipmentShot.h"
#include "EquipmentShotSolver.h"
#include "EquipmentLocalSystem.h"
#include "EquipmentTypes.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Pawn.h"
#include "Logging/StructuredLog.h"
#include "Manager/EquipmentDefinitionLoad.h"
#include "Net/Core/PushModel/PushModel.h"
#include "Net/UnrealNetwork.h"
#include "StructUtils/StructView.h"
#include "Templates/Tuple.h"
#include "Templates/Function.h"
#include "Templates/UnrealTemplate.h"
#include "UObject/Class.h"
#include "UObject/SoftObjectPath.h"
#include "UObject/UObjectBaseUtility.h"

#if UE_WITH_IRIS
#include "Iris/ReplicationSystem/ReplicationFragmentUtil.h"
#endif

#include UE_INLINE_GENERATED_CPP_BY_NAME(EquipmentInstance)

UEquipmentInstance::UEquipmentInstance()
{
	Topology.Owner = this;
	ChildPartitionShotStates.Owner = this;
	ReplicatedStates.SetOwnerInstance(this);
}

double UEquipmentInstance::GetShotTime() const
{
	if (const auto* Manager{ GetOwningManager() })
	{
		return Manager->GetServerWorldTimeSeconds();
	}
	const auto* World{ GetWorld() };
	return World ? World->GetTimeSeconds() : 0.0;
}

void UEquipmentInstance::OnRep_ShotState()
{
	// Retire receipts before they can fall out of the bounded activation history.
	ShotRuntime.Prediction.Reconcile(ShotRuntime.State, GetShotTime());
}

void UEquipmentInstance::ResetShotPrediction(const bool bResetHistory)
{
	ShotRuntime.Prediction = {};
	if (bResetHistory)
	{
		ShotRuntime.PreviewSettings = {};
	}
	if (bResetHistory && HasAuthority() && !ShotRuntime.State.ResolvedAttempts.IsEmpty())
	{
		ShotRuntime.State.ResolvedAttempts.Reset();
		PublishShotState();
	}
}

void UEquipmentInstance::ResolveShotAttempts(const FEquipmentResourceOperation Through)
{
	if (!Through.ActivationId || Through.Attempt < 0)
	{
		return;
	}
	if (HasAuthority())
	{
		if (ShotRuntime.State.RecordDecision(Through))
		{
			PublishShotState();
		}
	}
	else
	{
		ShotRuntime.Prediction.Reject(Through);
	}
	OnShotAttemptsResolved.Broadcast(*this, Through);
}

void UEquipmentInstance::NotifyShotFired(const FEquipmentResourceOperation Operation, const FEquipmentShotSolution* Shot)
{
	if (Operation.ActivationId && !Operation.IsAttempt())
	{
		return;
	}
	const double Now{ GetShotTime() };
	if (HasAuthority())
	{
		if (Operation.IsAttempt())
		{
			if (!ShotRuntime.State.RecordDecision(Operation))
			{
				return;
			}
		}
		else
		{
			++ShotRuntime.State.UnkeyedSequence;
		}
		++ShotRuntime.State.Sequence;
		PublishShotState();
	}
	else if (!IsLocallyControlled() || !ShotRuntime.Prediction.Predict(ShotRuntime.State, Operation, Now))
	{
		return;
	}
	const TGuardValue<FEquipmentResourceOperation> Scope{ CurrentShotOperation, Operation };
	DispatchShotReactions(Now);
	NotifyLocalStage(EquipmentTags::Stage_ShotFired, {}, Shot ? Shot->Origin : FVector::ZeroVector, Shot != nullptr, Operation);
	OnShotFiredNative.Broadcast(*this);
	if (Shot && Shot->bValid && IsValid(this))
	{
		OnShotResolved.Broadcast(this, *Shot);
	}
}

bool UEquipmentInstance::QueryNextShot(FEquipmentShotSolution& OutShot) const
{
	return QueryShotWithSettings(ShotRuntime.PreviewSettings, OutShot);
}

bool UEquipmentInstance::QueryShotWithSettings(const FEquipmentShotSettings& Settings, FEquipmentShotSolution& OutShot) const
{
	OutShot = {};
	OutShot.ShotSequence = ShotRuntime.Prediction.EffectiveSequence(ShotRuntime.State, GetShotTime());
	if (ResolveShot.IsBound())
	{
		ResolveShot.Execute(*this, OutShot);
	}
	else if (IsReadyForUse())
	{
		const auto* World{ GetWorld() };
		const auto* Service{ World ? World->GetSubsystem<UEquipmentWorldSubsystem>() : nullptr };
		const auto* Registry{ GlobalSystemRegistryOverride ? GlobalSystemRegistryOverride.Get() : UEquipmentGlobalSystemRegistry::Get() };
		const auto* Solver{ Service ? Service->ResolveShotSolver(Registry) : Registry ? Registry->FindShotSolver() : nullptr };
		if (Solver) { Solver->ResolveShot(*this, Settings, OutShot); }
	}
	return OutShot.bValid;
}

UWorld* UEquipmentInstance::GetWorld() const
{
	if (const UObject* Outer = GetOuter())
	{
		return Outer->GetWorld();
	}
	return nullptr;
}

void UEquipmentInstance::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	FDoRepLifetimeParams Params;
	Params.bIsPushBased = true;

	DOREPLIFETIME_WITH_PARAMS_FAST(ThisClass, InstanceSerialId, Params);
	DOREPLIFETIME_WITH_PARAMS_FAST(ThisClass, TopologyManifest, Params);
	DOREPLIFETIME_WITH_PARAMS_FAST(ThisClass, Topology, Params);
	DOREPLIFETIME_WITH_PARAMS_FAST(ThisClass, ChildPartitionShotStates, Params);
	DOREPLIFETIME_WITH_PARAMS_FAST(ThisClass, DefinitionId, Params);
	DOREPLIFETIME_WITH_PARAMS_FAST(ThisClass, SlotTag, Params);
	DOREPLIFETIME_WITH_PARAMS_FAST(ThisClass, ReplicatedStates, Params);
	DOREPLIFETIME_WITH_PARAMS_FAST(ThisClass, ShotRuntime, Params);
	DOREPLIFETIME_WITH_PARAMS_FAST(ThisClass, SourceObject, Params);
}

#if UE_WITH_IRIS
void UEquipmentInstance::RegisterReplicationFragments(UE::Net::FFragmentRegistrationContext& Context, UE::Net::EFragmentRegistrationFlags RegistrationFlags)
{
	UE::Net::FReplicationFragmentUtil::CreateAndRegisterFragmentsForObject(this, Context, RegistrationFlags);
}
#endif

void UEquipmentInstance::BeginDestroy()
{
	CancelPendingDefinitionLoad();
	Super::BeginDestroy();
}

void UEquipmentInstance::InitializeFromDefinition(const UEquipmentDefinition& InDefinition, const FGameplayTag InSlotTag, UObject* InSourceObject)
{
	CancelPendingDefinitionLoad();

	PartitionCache.Reset();
	Definition = &InDefinition;
	bDefinitionLoadFailed = false;
	DefinitionId = InDefinition.GetPrimaryAssetId();
	SlotTag = InSlotTag;
	SourceObject = InSourceObject;

	MARK_PROPERTY_DIRTY_FROM_NAME(ThisClass, DefinitionId, this);
	MARK_PROPERTY_DIRTY_FROM_NAME(ThisClass, SlotTag, this);
	MARK_PROPERTY_DIRTY_FROM_NAME(ThisClass, SourceObject, this);

	if (!InstanceSerialId)
	{
		InstanceSerialId = GetOwningManager() ? FEquipmentManagerAccess::AllocateSerial(*GetOwningManager()) : 1;
		MARK_PROPERTY_DIRTY_FROM_NAME(ThisClass, InstanceSerialId, this);
	}
	CommittedRoot.Reset();
	CommittedNodes.Reset();
	ReplicatedStates.Reset();
	StagingReplicatedStates.InitializeFromDefinition(InDefinition, this);
	ShotRuntime = {};
	MARK_PROPERTY_DIRTY_FROM_NAME(ThisClass, ShotRuntime, this);

	LocalStates.InitializeFromDefinition(InDefinition);
	bLocalStatesInitialized = true;

	bGlobalSystemsPinned = false;
	ResolvedGlobalSystems.Reset();
	CachedGlobalSystemRegistryGeneration = 0;
	EnsureGlobalSystemsResolved();

	if (!bBuildingTree) { FinishTopology(); }
}

void UEquipmentInstance::SetSlotTag(const FGameplayTag NewSlotTag)
{
	if (SlotTag != NewSlotTag)
	{
		SlotTag = NewSlotTag;
		OnRep_SlotTag();
		MARK_PROPERTY_DIRTY_FROM_NAME(ThisClass, SlotTag, this);
	}
}

void UEquipmentInstance::SetSourceObject(UObject* NewSourceObject)
{
	if (SourceObject != NewSourceObject)
	{
		SourceObject = NewSourceObject;
		MARK_PROPERTY_DIRTY_FROM_NAME(ThisClass, SourceObject, this);
	}
}

void UEquipmentInstance::ResolveDefinitionForClient(const UEquipmentDefinition* ResolvedDefinition)
{
	CancelPendingDefinitionLoad();
	if (Definition != ResolvedDefinition)
	{
		bGlobalSystemsPinned = false;
		ResolvedGlobalSystems.Reset();
		CachedGlobalSystemRegistryGeneration = 0;
	}
	// Detached objects used by standalone consumers have no replication stream.
	if (!GetOwningManager() && !InstanceSerialId) { InstanceSerialId = 1; }
	if (ResolvedDefinition)
	{
		DefinitionId = ResolvedDefinition->GetPrimaryAssetId();
		if (!GetOwningManager())
		{
			TopologyManifest.bTopologyInitialized = true;
			TopologyManifest.TopologyRevision = 1;
			TopologyManifest.ExpectedNodeSerials = { InstanceSerialId };
			TopologyManifest.TopologyDigest = Topology.Digest(InstanceSerialId, DefinitionId);
		}
	}
	Definition = ResolvedDefinition;
	bDefinitionLoadFailed = (ResolvedDefinition == nullptr);

	if (Definition)
	{
		if (!bLocalStatesInitialized)
		{
			LocalStates.InitializeFromDefinition(*Definition);
			bLocalStatesInitialized = true;
		}
		EnsureGlobalSystemsResolved();
	}

	EvaluateReadinessGate();
}

void UEquipmentInstance::NotifyReplicatedStateAdded(const int32 ComponentIndex)
{
	EvaluateReadinessGate();
	DispatchGlobalSystemReplicatedStateChanged(ComponentIndex);
	OnReplicatedStateChanged.Broadcast(*this, ComponentIndex);
}

void UEquipmentInstance::NotifyReplicatedStateChanged(const int32 ComponentIndex)
{
	DispatchGlobalSystemReplicatedStateChanged(ComponentIndex);
	OnReplicatedStateChanged.Broadcast(*this, ComponentIndex);
}

void UEquipmentInstance::NotifyReplicatedStateRemoved(const int32 ComponentIndex)
{
	DispatchGlobalSystemReplicatedStateChanged(ComponentIndex);
	OnReplicatedStateChanged.Broadcast(*this, ComponentIndex);
}

bool UEquipmentInstance::RunWithDeferredResourceNotifications(TFunctionRef<bool()> Use)
{
	TArray<TUniqueFunction<void()>> Pending;
	bool bSucceeded{};
	{
		TGuardValue<TArray<TUniqueFunction<void()>>*> Scope(PendingResourceNotifications, &Pending);
		bSucceeded = Use();
	}
	// Restore the previous scope first. Listeners can immediately consume again or remove this instance.
	for (auto& Notify : Pending)
	{
		Notify();
	}
	return bSucceeded;
}

void UEquipmentInstance::DispatchResourceNotification(TUniqueFunction<void()>&& Notify)
{
	if (PendingResourceNotifications)
	{
		PendingResourceNotifications->Add(MoveTemp(Notify));
	}
	else
	{
		Notify();
	}
}

void UEquipmentInstance::NotifyResourceStateChanged(const int32 ComponentIndex)
{
	OnResourceStateChanged.Broadcast(*this, ComponentIndex);
}

void UEquipmentInstance::DispatchGlobalSystemReplicatedStateChanged(const int32 ComponentIndex)
{
	if (!Definition || HasAuthority())
	{
		return;
	}

	if (!bLocalStatesInitialized)
	{
		LocalStates.InitializeFromDefinition(*Definition);
		bLocalStatesInitialized = true;
	}

	EnsureGlobalSystemsResolved();

	const UEquipmentGlobalSystem* GlobalSystem{ GetResolvedGlobalSystem(ComponentIndex) };
	const TConstStructView<FEquipmentComponent> CompView{ Definition->GetComponentAt(ComponentIndex) };
	if (!GlobalSystem || !CompView.IsValid())
	{
		return;
	}

	FEquipmentGlobalContext Context{ *this, GetOwningManager() };
	Context.ComponentIndex = ComponentIndex;
	Context.SlotTag = SlotTag;
	Context.BindState();

	GlobalSystem->OnReplicatedStateChanged(Context, CompView);
}

bool UEquipmentInstance::GetComponentState(const int32 ComponentIndex, const EEquipmentStateScope Scope, FInstancedStruct& OutState) const
{
	const FConstStructView View = (Scope == EEquipmentStateScope::Replicated)
		? GetReplicatedStateView(ComponentIndex)
		: GetLocalStateView(ComponentIndex);

	if (!View.IsValid())
	{
		OutState.Reset();
		return false;
	}

	OutState.InitializeAs(View.GetScriptStruct(), View.GetMemory());
	return true;
}

int32 UEquipmentInstance::FindComponentIndexByType(const UScriptStruct* ComponentType, const int32 Occurrence) const
{
	return Definition ? Definition->FindComponentIndex(ComponentType, Occurrence) : INDEX_NONE;
}

bool UEquipmentInstance::IsReadyForUse(const float Tolerance) const
{
	if (!IsClientReady())
	{
		return false;
	}

	const UEquipmentManagerComponent* Manager = GetOwningManager();
	if (!Manager)
	{
		return false;
	}

	FEquipmentSlotStateSnapshot Effective;
	const auto* RootEntry{ Manager->FindRootSlotEntryForInstance(this) };
	if (!RootEntry || !Manager->GetEffectiveSlotState(RootEntry->SlotTag, Effective)
		|| Effective.Instance.Get() != RootEntry->Instance.Get() || !RootEntry->Instance->IsClientReady())
	{
		return false;
	}

	if (Effective.ActivationState == EEquipmentSlotActivation::Equipped)
	{
		return true;
	}

	if (Effective.ActivationState == EEquipmentSlotActivation::Equipping)
	{
		const double Elapsed = FMath::Max(0.0, Manager->GetServerWorldTimeSeconds() - Effective.TransitionStartTime);
		const double Remaining = FMath::Max(0.0, static_cast<double>(Effective.TransitionDuration) - Elapsed);
		return Remaining <= static_cast<double>(FMath::Max(0.0f, Tolerance));
	}

	return false;
}

AActor* UEquipmentInstance::GetPrimaryVisualActor() const
{
	if (!Definition)
	{
		return nullptr;
	}

	EnsureGlobalSystemsResolved();

	const int32 NumComponents = Definition->GetNumComponents();
	for (int32 Index = 0; Index < NumComponents; ++Index)
	{
		const UEquipmentGlobalSystem* GlobalSystem = GetResolvedGlobalSystem(Index);
		if (!GlobalSystem)
		{
			continue;
		}

		FEquipmentGlobalContext Context(*const_cast<UEquipmentInstance*>(this), GetOwningManager());
		Context.ComponentIndex = Index;
		Context.SlotTag = SlotTag;
		Context.BindState();

		if (AActor* VisualActor = GlobalSystem->GetVisualActor(Context, Definition->GetComponentAt(Index)))
		{
			return VisualActor;
		}
	}

	return nullptr;
}

const UEquipmentGlobalSystem* UEquipmentInstance::BindResource(FEquipmentGlobalContext& Context,
	const FGameplayTag ResourceId, FConstStructView& OutData,
	EEquipmentPaymentResult* PaymentStatus)
{
	if (PaymentStatus)
	{
		*PaymentStatus = EEquipmentPaymentResult::Pending;
	}
	auto& Instance{ Context.Instance };
	const auto* Definition{ Instance.GetDefinition() };
	if (!Definition)
	{
		return nullptr;
	}
	const auto Match{ UE::Equipment::Private::FResourceBinding::Find(*Definition, ResourceId,
		[&Instance](int32 Index, FConstStructView) { return Instance.GetResolvedGlobalSystem(Index); }, PaymentStatus != nullptr) };
	if (PaymentStatus)
	{
		*PaymentStatus = Match.DuplicateIndex != INDEX_NONE ? EEquipmentPaymentResult::Ambiguous
			: Match.GlobalSystem ? EEquipmentPaymentResult::Ready : EEquipmentPaymentResult::Absent;
	}
	if (Match.GlobalSystem)
	{
		Context.ComponentIndex = Match.Index;
		Context.SlotTag = Instance.GetSlotTag();
		Context.BindState();
		OutData = Definition->GetComponentAt(Match.Index);
	}
	return Match.GlobalSystem;
}

namespace
{
	[[nodiscard]] const IEquipmentResourceHandler* ResourceHandler(const UEquipmentGlobalSystem* System)
	{
		return System ? System->AsResourceHandler() : nullptr;
	}

	[[nodiscard]] const IEquipmentReloadHandler* ReloadHandler(const UEquipmentGlobalSystem* System)
	{
		return System ? System->AsReloadHandler() : nullptr;
	}
}

bool UEquipmentInstance::QueryResourceInfo(const FGameplayTag ResourceIdTag, FEquipmentResourceQuery& OutInfo) const
{
	FEquipmentGlobalContext Context{ *const_cast<UEquipmentInstance*>(this), GetOwningManager() };
	FConstStructView Data;
	const auto* Handler{ ResourceHandler(BindResource(Context, ResourceIdTag, Data)) };
	return Handler && Handler->QueryResourceInfo(Context, Data, OutInfo);
}

EEquipmentPaymentResult UEquipmentInstance::QueryBalance(const FGameplayTag ResourceIdTag, FEquipmentResourceQuery& OutInfo) const
{
	OutInfo = {};
	FEquipmentGlobalContext Context{ *const_cast<UEquipmentInstance*>(this), GetOwningManager() };
	FConstStructView Data;
	EEquipmentPaymentResult Status{};
	const auto* Handler{ ResourceHandler(BindResource(Context, ResourceIdTag, Data, &Status)) };
	if (!Handler)
	{
		return Status;
	}
	if (!Handler->QueryResourceInfo(Context, Data, OutInfo)) { return EEquipmentPaymentResult::Pending; }
	if (OutInfo.bCanReload && !UEquipmentReloadCoordinatorComponent::Find(GetOwningManager())) { OutInfo.bCanReload = false; }
	return EEquipmentPaymentResult::Ready;
}

bool UEquipmentInstance::CanConsumeResource(const FGameplayTag ResourceIdTag, const float Amount) const
{
	FEquipmentGlobalContext Context{ *const_cast<UEquipmentInstance*>(this), GetOwningManager() };
	FConstStructView Data;
	EEquipmentPaymentResult Status{};
	const auto* Handler{ ResourceHandler(BindResource(Context, ResourceIdTag, Data, &Status)) };
	return Handler && FMath::IsFinite(Amount) && Amount >= 0.0f && Handler->CanConsumeResource(Context, Data, Amount);
}

bool UEquipmentInstance::CommitConsumeResource(const FGameplayTag ResourceIdTag, const float Amount)
{
	return TryDebitExact(ResourceIdTag, Amount) == EEquipmentPaymentResult::Committed;
}

EEquipmentPaymentResult UEquipmentInstance::TryDebitExact(const FGameplayTag ResourceIdTag, const float Amount)
{
	int32 UnusedPredictionId{};
	return TryDebitExactPredicted(ResourceIdTag, Amount, {}, UnusedPredictionId);
}

bool UEquipmentInstance::CommitConsumeResourcePredicted(
	const FGameplayTag ResourceIdTag, int32& OutPredictionId, const float Amount, const FEquipmentResourceOperation Operation)
{
	return TryDebitExactPredicted(ResourceIdTag, Amount, Operation, OutPredictionId) == EEquipmentPaymentResult::Committed;
}

EEquipmentPaymentResult UEquipmentInstance::TryDebitExactPredicted(
	const FGameplayTag ResourceIdTag, const float Amount, const FEquipmentResourceOperation Operation, int32& OutPredictionId)
{
	OutPredictionId = 0;
	if (!FMath::IsFinite(Amount) || Amount < 0.0f)
	{
		return EEquipmentPaymentResult::InvalidAmount;
	}
	FEquipmentGlobalContext Context{ *this, GetOwningManager() };
	FConstStructView Data;
	EEquipmentPaymentResult Status{};
	const auto* Handler{ ResourceHandler(BindResource(Context, ResourceIdTag, Data, &Status)) };
	if (!Handler)
	{
		return Status;
	}
	Context.ResourceOperation = Operation;
	if (Handler->CommitConsumeResource(Context, Data, Amount, &OutPredictionId))
	{
		return EEquipmentPaymentResult::Committed;
	}

	// Reacquire a fresh view after a provider callback. A refusal can be independent of the balance.
	FEquipmentResourceQuery Snapshot;
	Status = QueryBalance(ResourceIdTag, Snapshot);
	if (Status != EEquipmentPaymentResult::Ready)
	{
		return Status;
	}
	return Snapshot.CurrentAmount < Amount && !Snapshot.bInfiniteBalance
		? EEquipmentPaymentResult::Insufficient : EEquipmentPaymentResult::Refused;
}

void UEquipmentInstance::ResolveResourceOperation(const FGameplayTag ResourceIdTag, const FEquipmentResourceOperation Operation)
{
	if (Operation.ActivationId == 0 || Operation.Attempt < 0)
	{
		return;
	}
	FEquipmentGlobalContext Context{ *this, GetOwningManager() };
	FConstStructView Data;
	EEquipmentPaymentResult Status{};
	if (const auto* Handler{ ResourceHandler(BindResource(Context, ResourceIdTag, Data, &Status)) })
	{
		Handler->ResolveResourceOperation(Context, Data, Operation);
	}
}

bool UEquipmentInstance::RejectPredictedConsumeResource(const FGameplayTag ResourceIdTag, const int32 PredictionId)
{
	if (PredictionId <= 0)
	{
		return false;
	}
	FEquipmentGlobalContext Context{ *this, GetOwningManager() };
	FConstStructView Data;
	EEquipmentPaymentResult Status{};
	const auto* Handler{ ResourceHandler(BindResource(Context, ResourceIdTag, Data, &Status)) };
	return Handler && Handler->RejectPredictedConsumeResource(Context, Data, PredictionId);
}

bool UEquipmentInstance::CanReloadResource(const FGameplayTag ResourceIdTag) const
{
	FEquipmentResourceQuery Info;
	return QueryResourceInfo(ResourceIdTag, Info) && Info.bCanReload;
}

bool UEquipmentInstance::BeginReload(FGameplayTag ResourceIdTag, FEquipmentReloadRequest Request, FEquipmentReloadStepResult& OutStep)
{
	if (!UEquipmentReloadCoordinatorComponent::Find(GetOwningManager())) { OutStep = {}; return false; }
	FEquipmentGlobalContext Context{ *this, GetOwningManager() };
	FConstStructView Data;
	const auto* Handler{ ReloadHandler(BindResource(Context, ResourceIdTag, Data)) };
	return Handler && Handler->BeginReload(Context, Data, Request, OutStep);
}

bool UEquipmentInstance::QueryReloadStep(FGameplayTag ResourceIdTag, FEquipmentReloadStepResult& Out) const
{
	Out = {};
	FEquipmentGlobalContext Context{ *const_cast<UEquipmentInstance*>(this), GetOwningManager() };
	FConstStructView Data;
	const auto* Handler{ ReloadHandler(BindResource(Context, ResourceIdTag, Data)) };
	return Handler && Handler->QueryReloadStep(Context, Data, Out);
}

bool UEquipmentInstance::ProcessReloadSignal(FEquipmentReloadEntryKey Key, const FEquipmentReloadSignal& Signal, FEquipmentReloadStepResult& Out)
{
	Out = {};
	Out.Status = EEquipmentReloadStatus::Stale;
	FEquipmentGlobalContext Context{ *this, GetOwningManager() };
	FConstStructView Data;
	const auto* Handler{ ReloadHandler(BindResource(Context, Key.ResourceIdTag, Data)) };
	return Handler && Key.IsValid() && Key.HostSerial == InstanceSerialId && Key.ComponentIndex == Context.ComponentIndex
		&& Handler->ProcessReloadSignal(Context, Data, Key, Signal, Out);
}

bool UEquipmentInstance::InterruptReload(FGameplayTag ResourceIdTag, const FEquipmentReloadHandle& Handle)
{
	FEquipmentGlobalContext Context{ *this, GetOwningManager() };
	FConstStructView Data;
	const auto* Handler{ ReloadHandler(BindResource(Context, ResourceIdTag, Data)) };
	return Handler && Handler->InterruptReload(Context, Data, Handle);
}

bool UEquipmentInstance::RejectReloadRequest(FGameplayTag ResourceIdTag, FEquipmentReloadRequest Request)
{
	FEquipmentGlobalContext Context{ *this, GetOwningManager() };
	FConstStructView Data;
	const auto* Handler{ ReloadHandler(BindResource(Context, ResourceIdTag, Data)) };
	return Handler && Handler->RejectReloadRequest(Context, Data, Request);
}

bool UEquipmentInstance::ReleaseReloadPrediction(FGameplayTag ResourceIdTag, FEquipmentReloadRequest Request, bool bRejected)
{
	FEquipmentGlobalContext Context{ *this, GetOwningManager() };
	FConstStructView Data;
	const auto* Handler{ ReloadHandler(BindResource(Context, ResourceIdTag, Data)) };
	return Handler && Handler->ReleaseReloadPrediction(Context, Data, Request, bRejected);
}

bool UEquipmentInstance::ResetReloadProgress(FGameplayTag ResourceIdTag)
{
	FEquipmentGlobalContext Context{ *this, GetOwningManager() };
	FConstStructView Data;
	const auto* Handler{ ReloadHandler(BindResource(Context, ResourceIdTag, Data)) };
	return Handler && Handler->ResetReloadProgress(Context, Data);
}

bool UEquipmentInstance::SyncReloadVisualState(FGameplayTag ResourceIdTag, AActor* Target)
{
	FEquipmentGlobalContext Context{ *this, GetOwningManager() };
	FConstStructView Data;
	const auto* Handler{ ReloadHandler(BindResource(Context, ResourceIdTag, Data)) };
	return Handler && Handler->SyncReloadVisualState(Context, Data, Target);
}

bool UEquipmentInstance::IsTriggerBlockedByReload(FGameplayTag ResourceIdTag) const
{
	FEquipmentGlobalContext Context{ *const_cast<UEquipmentInstance*>(this), GetOwningManager() };
	FConstStructView Data;
	const auto* Handler{ ReloadHandler(BindResource(Context, ResourceIdTag, Data)) };
	return Handler && Handler->IsTriggerBlockedByReload(Context, Data);
}

FEquipmentReloadRequest UEquipmentInstance::AllocateReloadRequest(int32 SourceSerial)
{
	auto* Reload{ UEquipmentReloadCoordinatorComponent::Find(GetOwningManager()) };
	return Reload ? Reload->AllocateReloadRequest(SourceSerial > 0 ? SourceSerial : GetInstanceSerialId()) : FEquipmentReloadRequest{};
}

void UEquipmentInstance::SyncAllReloadVisuals(AActor* Target)
{
	if (!Definition || !Target)
	{
		return;
	}
	for (int32 Index{}; Index < Definition->GetNumComponents(); ++Index)
	{
		if (const auto* Handler{ ReloadHandler(GetResolvedGlobalSystem(Index)) })
		{
			FEquipmentGlobalContext Context{ *this, GetOwningManager() };
			Context.ComponentIndex = Index;
			Context.SlotTag = SlotTag;
			Context.BindState();
			Handler->SyncReloadVisualState(Context, Definition->GetComponentAt(Index), Target);
		}
	}
}

void UEquipmentInstance::AppendReloadTransition(int32 ComponentIndex, const FEquipmentReloadTransitionRecord& Record)
{
	// A provider callback can remove the host before a transfer finishes publishing.
	if (!bGlobalSystemsPinned) { return; }
	if (auto* Reload{ UEquipmentReloadCoordinatorComponent::Find(GetOwningManager()) })
	{
		Reload->AppendReloadTransition(GetInstanceSerialId(), ComponentIndex, Record);
	}
}

const FEquipmentReloadHistoryItem* UEquipmentInstance::FindReloadHistory(int32 ComponentIndex) const
{
	const auto* Reload{ UEquipmentReloadCoordinatorComponent::Find(GetOwningManager()) };
	return Reload ? Reload->FindReloadHistory(GetInstanceSerialId(), ComponentIndex) : nullptr;
}

void UEquipmentInstance::NotifyReloadHistory(int32 ComponentIndex, bool bFinal)
{
	if (!Definition || !bLocalStatesInitialized || HasAuthority())
	{
		return;
	}
	if (const auto* Handler{ ReloadHandler(GetResolvedGlobalSystem(ComponentIndex)) })
	{
		FEquipmentGlobalContext Context{ *this, GetOwningManager() };
		Context.ComponentIndex = ComponentIndex;
		Context.SlotTag = SlotTag;
		Context.BindState();
		Handler->OnReloadHistoryChanged(Context, Definition->GetComponentAt(ComponentIndex), bFinal);
	}
}

void UEquipmentInstance::BroadcastEquipmentEvent(const FEquipmentEvent& Event)
{
	if (bDispatchingEvent)
	{
		// Drained entries stay in the array until the outer dispatch ends. This bounds
		// both single-event feedback loops and listeners that enqueue large bursts.
		constexpr int32 MaxDeferredEvents{ 64 };
		if (DeferredEvents.Num() < MaxDeferredEvents)
		{
			DeferredEvents.Add(Event);
		}
		else if (!bEventLimitReached)
		{
			bEventLimitReached = true;
			UE_LOGFMT(LogEquipment, Warning, "Equipment event limit reached on '{Item}'. Dropping excess nested events after {Limit}.",
				GetName(), MaxDeferredEvents);
		}
		return;
	}

	const TGuardValue<bool> Guard{ bDispatchingEvent, true };
	bEventLimitReached = false;
	DispatchEventImmediate(Event);

	int32 DrainIdx = 0;
	while (DrainIdx < DeferredEvents.Num())
	{
		const FEquipmentEvent NextEvent = DeferredEvents[DrainIdx];
		++DrainIdx;
		DispatchEventImmediate(NextEvent);
	}
	DeferredEvents.Reset();
}

void UEquipmentInstance::DispatchEventImmediate(const FEquipmentEvent& Event)
{
	if (Definition)
	{
		EnsureGlobalSystemsResolved();

		const int32 NumComponents = Definition->GetNumComponents();
		for (int32 Index = 0; Index < NumComponents; ++Index)
		{
			const UEquipmentGlobalSystem* GlobalSystem = GetResolvedGlobalSystem(Index);
			if (!GlobalSystem)
			{
				continue;
			}

			FEquipmentGlobalContext Context(*this, GetOwningManager());
			Context.ComponentIndex = Index;
			Context.SlotTag = SlotTag;
			Context.BindState();

			TOptional<FEquipmentEvent> FollowUp;
			Context.FollowUp = &FollowUp;
			GlobalSystem->OnEquipmentEvent(Context, Definition->GetComponentAt(Index), Event);
			if (FollowUp.IsSet()) { BroadcastEquipmentEvent(FollowUp.GetValue()); }
		}
	}

	OnEquipmentEventNative.Broadcast(*this, Event);
	OnEquipmentEvent.Broadcast(this, Event);
}

FStructView UEquipmentInstance::GetMutableReplicatedStateView(const int32 ComponentIndex)
{
	auto* Root{ CommittedRoot.Get() };
	if (!Root) { return StagingReplicatedStates.GetMutableStateView(InstanceSerialId, ComponentIndex); }
	auto& Rows{ bInTeardown ? Root->RetainedStates : Root->ReplicatedStates };
	return Rows.GetMutableStateView(InstanceSerialId, ComponentIndex);
}

FConstStructView UEquipmentInstance::GetReplicatedStateView(const int32 ComponentIndex) const
{
	const auto* Root{ CommittedRoot.Get() };
	if (!Root) { return StagingReplicatedStates.GetStateView(InstanceSerialId, ComponentIndex); }
	if (!bInTeardown)
	{
		const auto View{ Root->ReplicatedStates.GetStateView(InstanceSerialId, ComponentIndex) };
		if (View.IsValid()) { return View; }
	}
	return Root->RetainedStates.GetStateView(InstanceSerialId, ComponentIndex);
}

FStructView UEquipmentInstance::GetMutableLocalStateView(const int32 ComponentIndex)
{
	return LocalStates.GetMutableStateView(ComponentIndex);
}

FConstStructView UEquipmentInstance::GetLocalStateView(const int32 ComponentIndex) const
{
	return LocalStates.GetStateView(ComponentIndex);
}

void UEquipmentInstance::MarkReplicatedStateDirty(const int32 ComponentIndex)
{
	if (!ensureMsgf(HasAuthority(), TEXT("MarkReplicatedStateDirty called on non-authority for %s (ComponentIndex=%d)."), *GetName(), ComponentIndex))
	{
		return;
	}

	auto* Root{ CommittedRoot.Get() };
	if (!bInTeardown && Root && Root->ReplicatedStates.MarkStateDirty(InstanceSerialId, ComponentIndex))
	{
		MARK_PROPERTY_DIRTY_FROM_NAME(ThisClass, ReplicatedStates, Root);
		OnReplicatedStateChanged.Broadcast(*this, ComponentIndex);
	}
}

namespace UE::Equipment::Private
{
	[[nodiscard]] static double GetSnapshotTime(const UEquipmentInstance& Instance)
	{
		if (const UEquipmentManagerComponent* Manager{ Instance.GetOwningManager() })
		{
			return Manager->GetServerWorldTimeSeconds();
		}
		const UWorld* World{ Instance.GetWorld() };
		return World ? World->GetTimeSeconds() : 0.0;
	}

	[[nodiscard]] static bool PersistsScope(const EEquipmentStatePersistence Persistence, const EEquipmentStateScope Scope)
	{
		switch (Scope)
		{
			case EEquipmentStateScope::Replicated:
				return Persistence == EEquipmentStatePersistence::Replicated || Persistence == EEquipmentStatePersistence::Both;
			case EEquipmentStateScope::Local:
				return Persistence == EEquipmentStatePersistence::Local || Persistence == EEquipmentStatePersistence::Both;
			default:
				return false;
		}
	}
}

void UEquipmentInstance::CapturePersistentStates(TArray<FEquipmentPersistentStateRecord>& OutRecords) const
{
	if (!Definition)
	{
		return;
	}

	const double ServerTime{ UE::Equipment::Private::GetSnapshotTime(*this) };
	const int32 NumComponents{ Definition->GetNumComponents() };
	for (int32 Index{ 0 }; Index < NumComponents; ++Index)
	{
		const TConstStructView<FEquipmentComponent> CompView{ Definition->GetComponentAt(Index) };
		const FEquipmentComponent* Comp{ CompView.GetPtr() };
		if (!Comp)
		{
			continue;
		}

		const EEquipmentStatePersistence Persistence{ Comp->GetStatePersistence() };
		if (Persistence == EEquipmentStatePersistence::None)
		{
			continue;
		}

		const FSoftObjectPath CompTypePath{ CompView.GetScriptStruct() };
		const FName Id{ Definition->GetComponentPersistenceId(Index) };
		if (Definition->FindPersistentComponentIndex(CompTypePath, Id) != Index)
		{
			UE_LOGFMT(LogEquipment, Warning, "Skipping duplicate persistence ID '{Id}' at component {Index} on '{Definition}'.",
				Id, Index, Definition->GetName());
			continue;
		}
		const UEquipmentGlobalSystem* GlobalSystem{ GetResolvedGlobalSystem(Index) };
		auto CaptureScope = [&](const EEquipmentStateScope Scope, const FConstStructView StateView)
		{
			if (!StateView.IsValid())
			{
				return;
			}

			FEquipmentPersistentStateRecord& Record = OutRecords.AddDefaulted_GetRef();
			Record.ComponentType = CompTypePath;
			Record.PersistenceId = Id;
			Record.Scope = Scope;
			Record.State.InitializeAs(StateView.GetScriptStruct(), StateView.GetMemory());
			if (GlobalSystem)
			{
				GlobalSystem->PreparePersistentState(CompView, Scope, Record.State, ServerTime);
			}
		};

		if (UE::Equipment::Private::PersistsScope(Persistence, EEquipmentStateScope::Replicated))
		{
			CaptureScope(EEquipmentStateScope::Replicated, GetReplicatedStateView(Index));
		}

		if (UE::Equipment::Private::PersistsScope(Persistence, EEquipmentStateScope::Local))
		{
			CaptureScope(EEquipmentStateScope::Local, GetLocalStateView(Index));
		}
	}
}

void UEquipmentInstance::ApplyPersistentStates(const TArray<FEquipmentPersistentStateRecord>& Records,
	TFunctionRef<void(int32, EEquipmentLoadoutIssue)> OnDiagnostic)
{
	if (!Definition || Records.IsEmpty())
	{
		return;
	}

	const double ServerTime{ UE::Equipment::Private::GetSnapshotTime(*this) };

	// Count before writing so duplicate records cannot win by order.
	using FRecordKey = TTuple<FSoftObjectPath, FName, EEquipmentStateScope>;
	TMap<FRecordKey, int32> Counts;
	for (const FEquipmentPersistentStateRecord& Record : Records)
	{
		++Counts.FindOrAdd(FRecordKey{ Record.ComponentType, Record.PersistenceId, Record.Scope });
	}

	for (int32 StateIndex{ 0 }; StateIndex < Records.Num(); ++StateIndex)
	{
		const FEquipmentPersistentStateRecord& Record{ Records[StateIndex] };
		if (Record.PersistenceId.IsNone())
		{
			OnDiagnostic(StateIndex, EEquipmentLoadoutIssue::InvalidPersistenceId);
			UE_LOGFMT(LogEquipment, Warning, "Missing persistence ID for state {Index} on '{Definition}'.",
				StateIndex, Definition->GetName());
			continue;
		}

		const int32 Index{ Definition->FindPersistentComponentIndex(Record.ComponentType, Record.PersistenceId) };
		if (Index == INDEX_NONE
			|| Counts.FindChecked(FRecordKey{ Record.ComponentType, Record.PersistenceId, Record.Scope }) != 1)
		{
			OnDiagnostic(StateIndex, EEquipmentLoadoutIssue::MissingOrAmbiguousState);
			UE_LOGFMT(LogEquipment, Warning, "Missing or ambiguous persistent state for '{Type}' ID '{Id}' scope {Scope} on '{Definition}'.",
				Record.ComponentType.ToString(), Record.PersistenceId, static_cast<int32>(Record.Scope), Definition->GetName());
			continue;
		}

		const auto CompView{ Definition->GetComponentAt(Index) };
		if (!UE::Equipment::Private::PersistsScope(CompView->GetStatePersistence(), Record.Scope))
		{
			OnDiagnostic(StateIndex, EEquipmentLoadoutIssue::InvalidStateScope);
			UE_LOGFMT(LogEquipment, Warning, "Invalid persistence scope {Scope} at index {Index} on '{Definition}'.",
				static_cast<int32>(Record.Scope), Index, Definition->GetName());
			continue;
		}

		const bool bReplicated{ Record.Scope == EEquipmentStateScope::Replicated };
		const FStructView TargetView{ bReplicated ? GetMutableReplicatedStateView(Index) : GetMutableLocalStateView(Index) };
		if (!Record.State.IsValid() || !TargetView.IsValid() || TargetView.GetScriptStruct() != Record.State.GetScriptStruct())
		{
			OnDiagnostic(StateIndex, EEquipmentLoadoutIssue::StateTypeMismatch);
			UE_LOGFMT(LogEquipment, Warning, "State struct mismatch at index {Index} on '{Definition}' (target '{Target}', snapshot '{Saved}').",
				Index, Definition->GetName(), GetNameSafe(TargetView.GetScriptStruct()), GetNameSafe(Record.State.GetScriptStruct()));
			continue;
		}

		TargetView.GetScriptStruct()->CopyScriptStruct(TargetView.GetMemory(), Record.State.GetMemory());
		if (const UEquipmentGlobalSystem* GlobalSystem{ GetResolvedGlobalSystem(Index) })
		{
			GlobalSystem->OnPersistentStateRestored(CompView, Record.Scope, TargetView, ServerTime);
		}
		if (bReplicated)
		{
			MarkReplicatedStateDirty(Index);
		}
	}

}

void UEquipmentInstance::EnsureGlobalSystemsResolved() const
{
	if (bGlobalSystemsPinned)
	{
		return;
	}

	if (!Definition)
	{
		ResolvedGlobalSystems.Reset();
		CachedGlobalSystemRegistryGeneration = 0;
		return;
	}

	const UEquipmentGlobalSystemRegistry* Registry = GlobalSystemRegistryOverride ? GlobalSystemRegistryOverride.Get() : UEquipmentGlobalSystemRegistry::Get();
	if (!Registry)
	{
		return;
	}

	const uint32 CurrentGen = Registry->GetGeneration();
	const int32 NumComponents = Definition->GetNumComponents();
	if (CachedGlobalSystemRegistryGeneration == CurrentGen && ResolvedGlobalSystems.Num() == NumComponents)
	{
		return;
	}

	GetExecutionHostInstance()->PartitionCache.Reset();
	ResolvedGlobalSystems.SetNum(NumComponents);
	for (int32 Index = 0; Index < NumComponents; ++Index)
	{
		const TConstStructView<FEquipmentComponent> CompView = Definition->GetComponentAt(Index);
		const FEquipmentComponent* Component{ CompView.GetPtr() };
		ResolvedGlobalSystems[Index] = Component
			? Registry->FindGlobalSystemFor(CompView.GetScriptStruct(), Component->RequiresGlobalSystem())
			: nullptr;
	}
	CachedGlobalSystemRegistryGeneration = CurrentGen;
}

const UEquipmentGlobalSystem* UEquipmentInstance::GetResolvedGlobalSystem(const int32 ComponentIndex) const
{
	EnsureGlobalSystemsResolved();
	return ResolvedGlobalSystems.IsValidIndex(ComponentIndex) ? ResolvedGlobalSystems[ComponentIndex].Get() : nullptr;
}

void UEquipmentInstance::SetGlobalSystemRegistryOverride(const UEquipmentGlobalSystemRegistry* InOverride)
{
	if (GlobalSystemRegistryOverride == InOverride)
	{
		return;
	}
	GlobalSystemRegistryOverride = InOverride;
	CachedGlobalSystemRegistryGeneration = 0;
	if (!bGlobalSystemsPinned)
	{
		ResolvedGlobalSystems.Reset();
	}
}

UEquipmentManagerComponent* UEquipmentInstance::GetOwningManager() const
{
	return Cast<UEquipmentManagerComponent>(GetOuter());
}

AActor* UEquipmentInstance::GetOwnerActor() const
{
	return GetTypedOuter<AActor>();
}

APawn* UEquipmentInstance::GetOwnerPawn() const
{
	return Cast<APawn>(GetOwnerActor());
}

bool UEquipmentInstance::HasAuthority() const
{
	if (const UEquipmentManagerComponent* Manager{ GetOwningManager() }; Manager && Manager->IsSimulatingPredictingClientForTest())
	{
		return false;
	}
	if (const AActor* Owner = GetOwnerActor())
	{
		return Owner->HasAuthority();
	}
	if (const UWorld* World = GetWorld())
	{
		return World->GetNetMode() != NM_Client;
	}
	return true;
}

bool UEquipmentInstance::IsLocallyControlled() const
{
	if (const UEquipmentManagerComponent* Manager{ GetOwningManager() }; Manager && Manager->IsSimulatingPredictingClientForTest())
	{
		return true;
	}
	if (const APawn* Pawn = GetOwnerPawn())
	{
		return Pawn->IsLocallyControlled();
	}
	return false;
}

void UEquipmentInstance::OnRep_DefinitionId()
{
	if (Definition && Definition->GetPrimaryAssetId() != DefinitionId)
	{
		Definition = nullptr;
		bLocalStatesInitialized = false;
		bGlobalSystemsPinned = false;
		ResolvedGlobalSystems.Reset();
		CachedGlobalSystemRegistryGeneration = 0;
	}
	CancelPendingDefinitionLoad();
	bDefinitionLoadFailed = false;
	EvaluateReadinessGate();
}

void UEquipmentInstance::OnRep_SlotTag()
{
	for (auto& Pair : CommittedNodes) { Pair.Value->SlotTag = SlotTag; }
}

void UEquipmentInstance::OnRep_SourceObject()
{
}

void UEquipmentInstance::SetReadinessState(const EEquipmentReadinessState NewState)
{
	if (ReadinessState != NewState)
	{
		ReadinessState = NewState;
		if (!IsClientReady())
		{
			GetExecutionHostInstance()->PartitionCache.Reset();
		}
		else if (!ParentInstance && !bCommittingTopology)
		{
			RebuildTreeData();
		}
		OnReadinessChanged.Broadcast(*this, ReadinessState);
		if (ParentInstance && !ParentInstance->bBuildingTree)
		{
			ParentInstance->EvaluateReadinessGate();
		}
		else if (!ParentInstance && !IsClientReady() && GetOwningManager() && GetOwningManager()->IsInstanceAttachedToLiveSlot(this))
		{
			FEquipmentManagerAccess::WatchReadiness(*GetOwningManager(), *this);
		}
	}
}

void UEquipmentInstance::CancelPendingDefinitionLoad()
{
	++LoadGeneration;
	PendingDefinitions.Reset();
	FEquipmentDefinitionLoad::Cancel(DefinitionLoadHandle);
}
