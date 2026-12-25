#include "EquipmentManagerComponent.h"
#include "Net/EquipmentSequence.h"
#include "EquipmentReloadCoordinatorComponent.h"

#include "EquipmentInstanceAccess.h"
#include "Components/SceneComponent.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "EquipmentComponent.h"
#include "EquipmentGlobalSystem.h"
#include "EquipmentDefinition.h"
#include "EquipmentGameplayTags.h"
#include "EquipmentInputRoutingPolicy.h"
#include "EquipmentInputTypes.h"
#include "EquipmentInstance.h"
#include "EquipmentLoadoutProvider.h"
#include "EquipmentLoadoutTypes.h"
#include "EquipmentLog.h"
#include "EquipmentResourceTypes.h"
#include "EquipmentTransferHandler.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerState.h"
#include "HAL/IConsoleManager.h"
#include "Logging/StructuredLog.h"
#include "Manager/EquipmentInputRouter.h"
#include "Manager/EquipmentLifecycleDispatcher.h"
#include "Manager/EquipmentTreeRestorer.h"
#include "Manager/EquipmentLoadoutResolver.h"
#include "Manager/EquipmentPredictionState.h"
#include "Manager/EquipmentTransitionExecutor.h"
#include "Manager/EquipmentTransitionPlanner.h"
#include "Math/UnrealMathUtility.h"
#include "Net/Core/PushModel/PushModel.h"
#include "Net/UnrealNetwork.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "StructUtils/StructView.h"
#include "Templates/Casts.h"
#include "Templates/Function.h"
#include "Templates/UnrealTemplate.h"
#include "Trigger/EquipmentComponent_TriggerMode.h"
#include "Trigger/EquipmentTriggerMode.h"
#include "UObject/UObjectBaseUtility.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/WeakObjectPtrTemplates.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(EquipmentManagerComponent)

namespace UE::Equipment::Private
{
	static TAutoConsoleVariable<int32> CVarMaxComponentInfoChars(
		TEXT("Equipment.Debug.GDT.MaxComponentInfoChars"),
		512,
		TEXT("Maximum characters collected per component for Gameplay Debugger replication."),
		ECVF_Default);
}

UEquipmentManagerComponent::UEquipmentManagerComponent()
{
	SetIsReplicatedByDefault(true);
	bReplicateUsingRegisteredSubObjectList = true;

	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false;

	SlotList.SetOwnerManager(this);
}

int32 UEquipmentManagerComponent::GetMaxComponentInfoCharsCVar()
{
	return FMath::Max(32, UE::Equipment::Private::CVarMaxComponentInfoChars.GetValueOnAnyThread());
}

void UEquipmentManagerComponent::OnRegister()
{
	Super::OnRegister();

	SlotList.SetOwnerManager(this);

	if (const AActor* Owner = GetOwner())
	{
		ensureMsgf(Owner->IsA<APawn>(),
			TEXT("UEquipmentManagerComponent must live on an APawn (owner is %s)."),
			*Owner->GetName());
	}
}

void UEquipmentManagerComponent::BeginPlay()
{
	Super::BeginPlay();

	if (APawn* OwnerPawn = Cast<APawn>(GetOwner()))
	{
		for (int32 Index{}; Index < DefaultAttachTargets.Num(); ++Index)
		{
			const auto& Config{ DefaultAttachTargets[Index] };
			if (!Config.PointTag.IsValid())
			{
				continue;
			}

			if (USceneComponent* ResolvedComp = Cast<USceneComponent>(Config.TargetComponent.GetComponent(OwnerPawn)))
			{
				FEquipmentAttachTarget Target;
				Target.TargetComponent = ResolvedComp;
				Target.SocketName = Config.SocketName;
				Target.RelativeOffset = Config.RelativeOffset;
				RegisterDefaultTarget(Config.PointTag, Target, Index);
			}
			else
			{
				UE_LOG(LogEquipment, Warning,
					TEXT("UEquipmentManagerComponent::BeginPlay: Failed to resolve attach target '%s' on %s."),
					*Config.PointTag.ToString(),
					*OwnerPawn->GetName());
			}
		}

		OwnerPawn->ReceiveControllerChangedDelegate.AddDynamic(
			this, &UEquipmentManagerComponent::HandlePawnControllerChanged);
	}

	if (const AActor* Owner = GetOwner(); Owner && Owner->HasAuthority())
	{
		EnsureAllConfiguredSlotsExist();

		if (ApplyTiming == EEquipmentLoadoutApplyTiming::BeginPlay)
		{
			FEquipmentLoadoutResolver{ *this }.BeginLoadoutResolution();
		}
		else if (ApplyTiming == EEquipmentLoadoutApplyTiming::OnPossessed)
		{
			if (const APawn* OwnerPawn = Cast<APawn>(Owner); OwnerPawn && OwnerPawn->GetController() != nullptr)
			{
				FEquipmentLoadoutResolver{ *this }.BeginLoadoutResolution();
			}
		}
	}
}

void UEquipmentManagerComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (auto* Reload{ UEquipmentReloadCoordinatorComponent::Find(this) }) { Reload->ClearReloadDrivers(); }
	FEquipmentLoadoutResolver{ *this }.CancelPendingLoadoutWork();
	FEquipmentInputRouter{ *this }.CancelAll();
	ExternalTickRequesters.Reset();
	SetComponentTickEnabled(false);

	if (APawn* OwnerPawn = Cast<APawn>(GetOwner()))
	{
		OwnerPawn->ReceiveControllerChangedDelegate.RemoveDynamic(
			this, &UEquipmentManagerComponent::HandlePawnControllerChanged);
	}

	FEquipmentTransitionExecutor{ *this }.ClearAllTransitionTimers();
	QueuedAuthorityPhases.Reset();
	QueuedPredictedPhases.Reset();
	PredictedOverlay.Reset();
	PendingReplicatedDirtySlots.Reset();

	for (TPair<TWeakObjectPtr<UEquipmentInstance>, FDelegateHandle>& Pair : BoundReadinessHandles)
	{
		if (UEquipmentInstance* Inst = Pair.Key.Get())
		{
			Inst->OnReadinessChanged.Remove(Pair.Value);
			FEquipmentInstanceAccess::CancelDefinitionLoad(*Inst);
		}
	}
	BoundReadinessHandles.Reset();

	// Tear down all instances in reverse slot order, sending no RPCs.
	const bool bHasAuth = GetOwner() && GetOwner()->HasAuthority();
	for (int32 Idx = SlotConfigs.Num() - 1; Idx >= 0; --Idx)
	{
		const FGameplayTag SlotTag = SlotConfigs[Idx].SlotTag;
		if (const FEquipmentSlotStateSnapshot* LastApplied = LastAppliedStates.Find(SlotTag))
		{
			if (UEquipmentInstance* Inst = LastApplied->Instance.Get())
			{
				const FGameplayTag* PendingReason{ PendingRemoveReasons.Find(SlotTag) };
				FEquipmentLifecycleDispatcher{ *this }.DispatchTeardownHooks(
					*Inst,
					SlotTag,
					*LastApplied,
					EEquipmentTransitionFlags::SkipTransition | EEquipmentTransitionFlags::Synthesized,
					PendingReason ? *PendingReason : EquipmentTags::RemoveReason_OwnerDestroyed.GetTag());
			}
		}

		if (bHasAuth)
		{
			if (FEquipmentSlotEntry* Entry = SlotList.FindEntryMutable(SlotTag))
			{
				if (UEquipmentInstance* Inst = Entry->Instance.Get())
				{
					if (IsUsingRegisteredSubObjectList())
					{
						UnregisterInstanceTreeSubObjects(*Inst);
					}
					PredictedActiveModules.Remove(Inst);
				Entry->Instance = nullptr;
				}
				Entry->ActivationState = EEquipmentSlotActivation::Empty;
				Entry->ActiveWieldingPoint = FGameplayTag();
				Entry->TransitionDuration = 0.0f;
				Entry->TransitionStartServerTime = 0.0;
			}
		}
	}
	LastAppliedStates.Reset();
	LifecycleInstances.Reset();
	PendingRemoveReasons.Reset();
	DeferredApplySlots.Reset();
	bLifecycleLimitReached = false;
	ActiveInputRoutes.Reset();
	ServerLatchedInputs.Reset();
	PendingServerInputEvents.Reset();
	PredictedTriggerModes.Reset();
	CachedRouteRules.Reset();
	SetComponentTickEnabled(false);

	if (GetOwner() && GetOwner()->HasAuthority() && IsUsingRegisteredSubObjectList())
	{
		for (const auto& Extension : OwnerExtensionSubObjects) { if (Extension) { RemoveReplicatedSubObject(Extension); } }
	}
	AttachRegistry.Reset();
	AttachTargets.Reset();
	OwnerExtensionSubObjects.Reset();
	Super::EndPlay(EndPlayReason);
}

void UEquipmentManagerComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	FDoRepLifetimeParams Params;
	Params.bIsPushBased = true;
	Params.Condition = COND_None;
	DOREPLIFETIME_WITH_PARAMS_FAST(ThisClass, SlotList, Params);
	DOREPLIFETIME_WITH_PARAMS_FAST(ThisClass, LoadoutStatus, Params);

	Params.Condition = COND_OwnerOnly;
	DOREPLIFETIME_WITH_PARAMS_FAST(ThisClass, LastAckedRequestId, Params);
	DOREPLIFETIME_WITH_PARAMS_FAST(ThisClass, OwnerExtensionSubObjects, Params);
}

void UEquipmentManagerComponent::RegisterOwnerExtension(UObject& Extension)
{
	if (!GetOwner() || !GetOwner()->HasAuthority() || Extension.GetOuter() != this || OwnerExtensionSubObjects.Contains(&Extension)) { return; }
	OwnerExtensionSubObjects.Add(&Extension);
	if (IsUsingRegisteredSubObjectList()) { AddReplicatedSubObject(&Extension, COND_OwnerOnly); }
	MARK_PROPERTY_DIRTY_FROM_NAME(ThisClass, OwnerExtensionSubObjects, this);
}

void UEquipmentManagerComponent::RequestEquipSlot(const FGameplayTag SlotTag, const FGameplayTag PreferredPoint)
{
	HandleRequestInternal(EEquipmentRequestKind::Equip, SlotTag, PreferredPoint);
}

void UEquipmentManagerComponent::RequestUnequipSlot(const FGameplayTag SlotTag)
{
	HandleRequestInternal(EEquipmentRequestKind::Unequip, SlotTag, FGameplayTag());
}

void UEquipmentManagerComponent::RequestSwapToSlot(const FGameplayTag SlotTag, const FGameplayTag PreferredPoint)
{
	HandleRequestInternal(EEquipmentRequestKind::Swap, SlotTag, PreferredPoint);
}

void UEquipmentManagerComponent::HandleRequestInternal(
	const EEquipmentRequestKind Kind,
	const FGameplayTag SlotTag,
	const FGameplayTag PreferredPoint)
{
	const AActor* Owner = GetOwner();
	if (!Owner)
	{
		return;
	}

	if (Owner->HasAuthority())
	{
		ExecuteAuthorityRequest(Kind, SlotTag, PreferredPoint, GetSlotInstance(SlotTag));
		return;
	}

	if (!IsPredictingOwnerClient())
	{
		return;
	}

	FEquipmentPredictionState{ *this }.ExecutePredictedRequest(Kind, SlotTag, PreferredPoint);
}

bool UEquipmentManagerComponent::IsPredictingOwnerClient() const
{
	const APawn* Pawn = Cast<APawn>(GetOwner());
	return Pawn
		&& !Pawn->HasAuthority()
		&& Pawn->GetLocalRole() == ROLE_AutonomousProxy
		&& Pawn->IsLocallyControlled();
}

void UEquipmentManagerComponent::Server_RequestEquip_Implementation(
	const uint16 RequestId,
	const FGameplayTag SlotTag,
	UEquipmentInstance* ExpectedInstance,
	const FGameplayTag PreferredPoint)
{
	ExecuteAuthorityRequest(EEquipmentRequestKind::Equip, SlotTag, PreferredPoint, ExpectedInstance, RequestId);
}

void UEquipmentManagerComponent::Server_RequestUnequip_Implementation(
	const uint16 RequestId,
	const FGameplayTag SlotTag,
	UEquipmentInstance* ExpectedInstance)
{
	ExecuteAuthorityRequest(EEquipmentRequestKind::Unequip, SlotTag, {}, ExpectedInstance, RequestId);
}

void UEquipmentManagerComponent::Server_RequestSwapToSlot_Implementation(
	const uint16 RequestId,
	const FGameplayTag SlotTag,
	UEquipmentInstance* ExpectedInstance,
	const FGameplayTag PreferredPoint)
{
	ExecuteAuthorityRequest(EEquipmentRequestKind::Swap, SlotTag, PreferredPoint, ExpectedInstance, RequestId);
}

bool UEquipmentManagerComponent::CheckServerRateLimit(const double Now)
{
	if (RateLimitWindowStart < 0.0 || (Now - RateLimitWindowStart) >= 1.0)
	{
		RateLimitWindowStart = Now;
		RateLimitRequestCount = 1;
		return true;
	}

	++RateLimitRequestCount;
	return static_cast<float>(RateLimitRequestCount) <= MaxEquipRequestsPerSecond;
}

bool UEquipmentManagerComponent::AcceptClientRequest(const uint16 RequestId)
{
	// Slot and trigger requests share one reliable stream. Record receipt before callbacks
	// so nested requests or a controller reset cannot be overwritten on return.
	if (RequestId == 0 || UE::Equipment::IsRequestIdNewerOrEqual(LastAckedRequestId, RequestId))
	{
		return false;
	}
	LastAckedRequestId = RequestId;
	MARK_PROPERTY_DIRTY_FROM_NAME(ThisClass, LastAckedRequestId, this);
	return true;
}

void UEquipmentManagerComponent::ExecuteAuthorityRequest(
	const EEquipmentRequestKind Kind,
	const FGameplayTag SlotTag,
	const FGameplayTag PreferredPoint,
	UEquipmentInstance* ExpectedInstance,
	const TOptional<uint16> ClientRequestId)
{
	const uint16 RequestId{ ClientRequestId.Get(0) };
	if (ClientRequestId.IsSet() && !AcceptClientRequest(RequestId))
	{
		return;
	}
	const double Now = GetServerWorldTimeSeconds();
	if (RequestId != 0 && !CheckServerRateLimit(Now))
	{
		Client_RejectEquipRequest(RequestId, EquipmentTags::RejectReason_RateLimited);
		return;
	}

	if (!FEquipmentTransitionExecutor::MatchesOccupant(SlotList.FindEntry(SlotTag), ExpectedInstance))
	{
		if (ClientRequestId.IsSet())
		{
			Client_RejectEquipRequest(RequestId, EquipmentTags::RejectReason_InvalidInstance);
		}
		return;
	}

	FEquipmentEquipRequest Request;
	Request.Kind = Kind;
	Request.SlotTag = SlotTag;
	Request.PreferredPoint = PreferredPoint;
	Request.SwapPolicy = SwapPolicy;
	Request.NowTime = Now;

	FGameplayTag RejectReason;
	const TMap<FGameplayTag, FEquipmentSlotStateSnapshot> AuthMap = BuildCurrentStateMap(/*bIncludePredictedOverlay=*/false);
	const TOptional<FEquipmentTransitionPlan> Plan = ResolveEquipPlan(SlotConfigs, AuthMap, Request, RejectReason);
	if (!Plan.IsSet())
	{
		if (RequestId != 0)
		{
			Client_RejectEquipRequest(RequestId, RejectReason);
		}
		return;
	}

	FEquipmentTransitionExecutor{ *this }.ExecutePlan(*Plan, Now);
}

void UEquipmentManagerComponent::Client_RejectEquipRequest_Implementation(const uint16 RequestId, const FGameplayTag ReasonTag)
{
	FEquipmentRejectionInfo Rejection;
	Rejection.RequestId = RequestId;
	Rejection.ReasonTag = ReasonTag;
	Rejection.ServerWorldTime = GetServerWorldTimeSeconds();
	LastRejection = Rejection;

	FEquipmentPredictionState{ *this }.ReconcilePredictions(RequestId, true);
}

void UEquipmentManagerComponent::OnRep_LastAckedRequestId()
{
	FEquipmentPredictionState{ *this }.ReconcilePredictions(LastAckedRequestId);
}

TOptional<FEquipmentTransitionPlan> UEquipmentManagerComponent::ResolveEquipPlan(
	const TArray<FEquipmentSlotConfig>& InSlotConfigs,
	const FEquipmentSlotList& InSlotList,
	const FEquipmentEquipRequest& Request,
	FGameplayTag& OutRejectReason)
{
	TMap<FGameplayTag, FEquipmentSlotStateSnapshot> StateMap;
	StateMap.Reserve(InSlotList.Items.Num());
	for (const FEquipmentSlotEntry& Entry : InSlotList.Items)
	{
		StateMap.Add(Entry.SlotTag, FEquipmentSlotStateSnapshot::FromEntry(Entry));
	}
	return ResolveEquipPlan(InSlotConfigs, StateMap, Request, OutRejectReason);
}

TOptional<FEquipmentTransitionPlan> UEquipmentManagerComponent::ResolveEquipPlan(
	const TArray<FEquipmentSlotConfig>& InSlotConfigs,
	const TMap<FGameplayTag, FEquipmentSlotStateSnapshot>& CurrentStates,
	const FEquipmentEquipRequest& Request,
	FGameplayTag& OutRejectReason)
{
	return FEquipmentTransitionPlanner::Resolve(InSlotConfigs, CurrentStates, Request, OutRejectReason);
}

void UEquipmentManagerComponent::OnAuthorityTransitionTimerExpired(
	const FGameplayTag SlotTag, const TWeakObjectPtr<UEquipmentInstance> ExpectedInstance)
{
	FEquipmentTransitionExecutor{ *this }.OnAuthorityTransitionTimerExpired(SlotTag, ExpectedInstance);
}

void UEquipmentManagerComponent::OnPredictedTransitionTimerExpired(
	const FGameplayTag SlotTag, const TWeakObjectPtr<UEquipmentInstance> ExpectedInstance, const uint16 RequestId)
{
	FEquipmentTransitionExecutor{ *this }.OnPredictedTransitionTimerExpired(SlotTag, ExpectedInstance, RequestId);
}

void UEquipmentManagerComponent::MarkSlotDirtyFromReplication(const FGameplayTag SlotTag)
{
	if (SlotTag.IsValid())
	{
		PendingReplicatedDirtySlots.Add(SlotTag);
	}
}

void UEquipmentManagerComponent::FlushReplicatedDirtySlots()
{
	if (PendingReplicatedDirtySlots.IsEmpty())
	{
		return;
	}

	const TArray<FGameplayTag> DirtySlots = PendingReplicatedDirtySlots.Array();
	PendingReplicatedDirtySlots.Reset();

	// Invalidate the whole batch before any hooks can observe a replacement through an old overlay.
	for (const FGameplayTag& SlotTag : DirtySlots)
	{
		FEquipmentPredictionState{ *this }.InvalidateStalePredictions(SlotTag);
	}

	for (const FGameplayTag& SlotTag : DirtySlots)
	{
		if (const FEquipmentPredictedSlotEntry* Pending = PredictedOverlay.Find(SlotTag))
		{
			// Ignore replicated slot updates that predate a still-pending predicted request.
			if (LastAckedRequestId == 0 || !UE::Equipment::IsRequestIdNewerOrEqual(LastAckedRequestId, Pending->RequestId))
			{
				continue;
			}
		}

		ApplyEffectiveSlotState(SlotTag);
	}
	FEquipmentTransitionExecutor{ *this }.TryAdvancePendingPhase(/*bPredicted=*/true);
	UpdateComponentTickEnabled();
}

void UEquipmentManagerComponent::ApplyEffectiveSlotState(const FGameplayTag SlotTag, const EEquipmentTransitionFlags ExtraFlags)
{
	FEquipmentLifecycleDispatcher{ *this }.ApplyEffectiveSlotState(SlotTag, ExtraFlags);
}

void UEquipmentManagerComponent::BindInstanceReadinessCallback(UEquipmentInstance* Instance)
{
	if (!Instance || BoundReadinessHandles.Contains(Instance))
	{
		return;
	}

	const FDelegateHandle Handle = Instance->OnReadinessChanged.AddUObject(
		this, &UEquipmentManagerComponent::HandleInstanceReadinessChanged);
	BoundReadinessHandles.Add(Instance, Handle);
}

void UEquipmentManagerComponent::UnbindInstanceReadinessCallback(UEquipmentInstance& Instance)
{
	const bool bStillSlotted{ FindRootSlotEntryForInstance(&Instance) != nullptr };
	if (bStillSlotted && !Instance.IsClientReady())
	{
		// A replicated slot move can bind the destination before teardown of the old slot.
		return;
	}
	FDelegateHandle Handle;
	if (BoundReadinessHandles.RemoveAndCopyValue(&Instance, Handle))
	{
		Instance.OnReadinessChanged.Remove(Handle);
	}
	if (!bStillSlotted)
	{
		FEquipmentInstanceAccess::CancelDefinitionLoad(Instance);
	}
}

void UEquipmentManagerComponent::HandleInstanceReadinessChanged(UEquipmentInstance& Instance, const EEquipmentReadinessState NewState)
{
	if (NewState != EEquipmentReadinessState::Ready)
	{
		return;
	}

	UnbindInstanceReadinessCallback(Instance);

	// A topology commit applies its own diff once all readiness listeners have returned.
	if (FEquipmentInstanceAccess::IsCommittingTopology(Instance)) { return; }

	// Re-apply whichever slot currently holds this instance.
	if (const FEquipmentSlotEntry* Entry = FindRootSlotEntryForInstance(&Instance))
	{
		ApplyEffectiveSlotState(Entry->SlotTag);
	}
	else if (Instance.GetSlotTag().IsValid())
	{
		ApplyEffectiveSlotState(Instance.GetSlotTag());
	}
}

void UEquipmentManagerComponent::ResetControllerState()
{
	if (auto* Reload{ UEquipmentReloadCoordinatorComponent::Find(this) }) { Reload->ResetControllerState(); }
	FEquipmentInputRouter{ *this }.CancelAll();

	LastRejection.Reset();
	RateLimitWindowStart = -1.0;
	RateLimitRequestCount = 0;
	if (GetOwner() && GetOwner()->HasAuthority())
	{
		for (const auto& Entry : SlotList.Items)
		{
			if (Entry.Instance) { FEquipmentInstanceAccess::ResetModuleRequest(*Entry.Instance); }
		}
		LastAckedRequestId = 0;
		MARK_PROPERTY_DIRTY_FROM_NAME(ThisClass, LastAckedRequestId, this);
	}
	// Owner-only acknowledgements may never reach the old owner. Keep authority transitions running.
	FEquipmentPredictionState{ *this }.ReconcilePredictions(TOptional<uint16>{});
}

void UEquipmentManagerComponent::HandlePawnControllerChanged(APawn* Pawn, AController* OldController, AController* NewController)
{
	if (OldController == NewController)
	{
		return;
	}
	ResetControllerState();

	if (const AActor* Owner = GetOwner(); Owner && Owner->HasAuthority())
	{
		if (ApplyTiming == EEquipmentLoadoutApplyTiming::OnPossessed && NewController != nullptr && !bHasInitiatedLoadout)
		{
			FEquipmentLoadoutResolver{ *this }.BeginLoadoutResolution();
		}
	}

	for (const FEquipmentSlotConfig& Config : SlotConfigs)
	{
		FEquipmentSlotStateSnapshot Snap;
		if (GetEffectiveSlotState(Config.SlotTag, Snap))
		{
			UEquipmentInstance* Inst{ Snap.Instance.Get() };
			if (!Inst || !Inst->IsClientReady())
			{
				continue;
			}

			FEquipmentLifecycleDispatcher{ *this }.DispatchLifecycleHooks(
				*Inst,
				Config.SlotTag,
				Snap.ActiveWieldingPoint,
				EEquipmentTransitionFlags::None,
				0.0f,
				0.0f,
				FGameplayTag(),
				&UEquipmentGlobalSystem::OnOwnerControllerChanged,
				/*bReverseOrder=*/false);
		}
	}
	NotifyReserveChanged();
}

FGameplayTagContainer UEquipmentManagerComponent::GetOccupiedWieldingPoints() const
{
	FGameplayTagContainer Result;
	for (const FEquipmentSlotConfig& Config : SlotConfigs)
	{
		FEquipmentSlotStateSnapshot Snap;
		if (GetEffectiveSlotState(Config.SlotTag, Snap))
		{
			if (Snap.ActivationState == EEquipmentSlotActivation::Equipping
				|| Snap.ActivationState == EEquipmentSlotActivation::Equipped)
			{
				FEquipmentTransitionPlanner::CollectOccupiedPointsForSnapshot(Snap, Result);
			}
		}
	}
	return Result;
}

bool UEquipmentManagerComponent::GetEffectiveSlotState(
	const FGameplayTag SlotTag,
	FEquipmentSlotStateSnapshot& OutState,
	uint16* OutPredictedRequestId) const
{
	if (OutPredictedRequestId)
	{
		*OutPredictedRequestId = 0;
	}

	if (const FEquipmentPredictedSlotEntry* Predicted = PredictedOverlay.Find(SlotTag))
	{
		OutState = Predicted->PredictedState;
		if (OutPredictedRequestId)
		{
			*OutPredictedRequestId = Predicted->RequestId;
		}
		return true;
	}

	if (const FEquipmentSlotEntry* Entry = SlotList.FindEntry(SlotTag))
	{
		OutState = FEquipmentSlotStateSnapshot::FromEntry(*Entry);
		return true;
	}

	OutState = FEquipmentSlotStateSnapshot();
	return false;
}

UEquipmentInstance* UEquipmentManagerComponent::GetSlotInstance(const FGameplayTag SlotTag) const
{
	FEquipmentSlotStateSnapshot Snap;
	if (GetEffectiveSlotState(SlotTag, Snap))
	{
		return Snap.Instance.Get();
	}
	return nullptr;
}

double UEquipmentManagerComponent::GetServerWorldTimeSeconds() const
{
	if (WorldTimeOverrideForTest.IsSet())
	{
		return *WorldTimeOverrideForTest;
	}

	if (const UWorld* World = GetWorld())
	{
		if (const AGameStateBase* GameState = World->GetGameState())
		{
			return GameState->GetServerWorldTimeSeconds();
		}
		return World->GetTimeSeconds();
	}
	return 0.0;
}

bool UEquipmentManagerComponent::SlotInstanceInternal(const FGameplayTag SlotTag, UEquipmentInstance* Instance)
{
	if (!Instance || !HasSlotConfig(SlotTag))
	{
		return false;
	}

	EnsureAllConfiguredSlotsExist();
	FEquipmentSlotEntry* Entry = SlotList.FindEntryMutable(SlotTag);
	if (!Entry || Entry->Instance != nullptr)
	{
		return false;
	}

	Instance->SetSlotTag(SlotTag);
	FEquipmentInstanceAccess::RememberModule(*Instance, Instance->GetEffectiveActiveModuleInstance());
	Entry->Instance = Instance;
	Entry->ActivationState = EEquipmentSlotActivation::Slotted;
	Entry->ActiveWieldingPoint = FGameplayTag();
	Entry->TransitionDuration = 0.0f;
	Entry->TransitionStartServerTime = 0.0;
	SlotList.MarkEntryDirty(*Entry);

	if (GetOwner() && GetOwner()->HasAuthority() && IsUsingRegisteredSubObjectList())
	{
		RegisterInstanceTreeSubObjects(*Instance);
	}

	ApplyEffectiveSlotState(SlotTag);
	return true;
}

bool UEquipmentManagerComponent::UnslotInstanceInternal(const FGameplayTag SlotTag, const FGameplayTag RemoveReason)
{
	FEquipmentSlotEntry* Entry = SlotList.FindEntryMutable(SlotTag);
	if (!Entry || !Entry->Instance)
	{
		return false;
	}

	FEquipmentTransitionExecutor{ *this }.ClearTransitionTimer(AuthorityTransitionTimers, SlotTag);
	QueuedAuthorityPhases.RemoveAll([SlotTag](const FQueuedPhaseStep& Queued)
	{
		return Queued.Step.SlotTag == SlotTag;
	});

	UEquipmentInstance* OldInstance = Entry->Instance.Get();
	// A short-lived replacement can disappear before its first OnSlotted. It must
	// not overwrite the reason for the previous item's deferred teardown.
	if (LifecycleInstances.FindRef(SlotTag) == OldInstance)
	{
		PendingRemoveReasons.Add(SlotTag, RemoveReason);
	}

	if (GetOwner() && GetOwner()->HasAuthority() && IsUsingRegisteredSubObjectList())
	{
		UnregisterInstanceTreeSubObjects(*OldInstance);
	}
	PredictedActiveModules.Remove(OldInstance);

	Entry->Instance = nullptr;
	Entry->ActivationState = EEquipmentSlotActivation::Empty;
	Entry->ActiveWieldingPoint = FGameplayTag();
	Entry->TransitionDuration = 0.0f;
	Entry->TransitionStartServerTime = 0.0;
	SlotList.MarkEntryDirty(*Entry);

	FEquipmentPredictionState{ *this }.InvalidateStalePredictions(SlotTag);
	ApplyEffectiveSlotState(SlotTag);
	FEquipmentTransitionExecutor{ *this }.TryAdvancePendingPhase(/*bPredicted=*/false);
	FEquipmentTransitionExecutor{ *this }.TryAdvancePendingPhase(/*bPredicted=*/true);
	return true;
}

void UEquipmentManagerComponent::CompleteTransitionForTest(const FGameplayTag SlotTag)
{
	if (const FEquipmentPredictedSlotEntry* Predicted = PredictedOverlay.Find(SlotTag))
	{
		FEquipmentTransitionExecutor{ *this }.ClearTransitionTimer(PredictedTransitionTimers, SlotTag);
		OnPredictedTransitionTimerExpired(SlotTag, Predicted->PredictedState.Instance, Predicted->RequestId);
		return;
	}
	if (const FEquipmentSlotEntry* Entry{ SlotList.FindEntry(SlotTag) })
	{
		FEquipmentTransitionExecutor{ *this }.ClearTransitionTimer(AuthorityTransitionTimers, SlotTag);
		OnAuthorityTransitionTimerExpired(SlotTag, Entry->Instance.Get());
	}
}

void UEquipmentManagerComponent::SetWorldTimeOverrideForTest(const TOptional<double> InTimeOverride)
{
	WorldTimeOverrideForTest = InTimeOverride;
}

void UEquipmentManagerComponent::SetGlobalSystemRegistryOverrideForTest(const UEquipmentGlobalSystemRegistry* InOverride)
{
	GlobalSystemRegistryOverrideForTest = InOverride;
}

void UEquipmentManagerComponent::SetSlotConfigsForTest(TArray<FEquipmentSlotConfig> InSlotConfigs)
{
	SlotConfigs = MoveTemp(InSlotConfigs);
	EnsureAllConfiguredSlotsExist();
}

void UEquipmentManagerComponent::SetSwapPolicyForTest(const EEquipmentSwapPolicy InSwapPolicy)
{
	SwapPolicy = InSwapPolicy;
}

uint16 UEquipmentManagerComponent::SimulatePredictedRequestForTest(
	const EEquipmentRequestKind Kind,
	const FGameplayTag SlotTag,
	const FGameplayTag PreferredPoint)
{
	TGuardValue<bool> SimGuard(bSimulatePredictingClientForTest, true);
	const uint16 PrevId = LocalNextRequestId;
	FEquipmentPredictionState{ *this }.ExecutePredictedRequest(Kind, SlotTag, PreferredPoint);
	return (LocalNextRequestId != PrevId) ? LocalNextRequestId : 0;
}

void UEquipmentManagerComponent::SimulateServerAckForTest(const uint16 AckedRequestId)
{
	LastAckedRequestId = AckedRequestId;
	OnRep_LastAckedRequestId();
}

void UEquipmentManagerComponent::SimulateServerRejectForTest(const uint16 RejectedRequestId, const FGameplayTag ReasonTag)
{
	LastAckedRequestId = RejectedRequestId;
	Client_RejectEquipRequest_Implementation(RejectedRequestId, ReasonTag);
}

void UEquipmentManagerComponent::SetReplicatedSlotStateForTest(
	const FGameplayTag SlotTag,
	const FEquipmentSlotStateSnapshot& Snapshot)
{
	EnsureAllConfiguredSlotsExist();
	FEquipmentSlotEntry* Entry = SlotList.FindEntryMutable(SlotTag);
	if (!Entry)
	{
		return;
	}

	Entry->Instance = Snapshot.Instance.Get();
	if (Entry->Instance)
	{
		Entry->Instance->SetSlotTag(SlotTag);
	}
	Entry->ActivationState = Snapshot.ActivationState;
	Entry->ActiveWieldingPoint = Snapshot.ActiveWieldingPoint;
	Entry->TransitionDuration = Snapshot.TransitionDuration;
	Entry->TransitionStartServerTime = Snapshot.TransitionStartTime;
	Entry->EquipSequenceNumber = Snapshot.EquipSequenceNumber;

	MarkSlotDirtyFromReplication(SlotTag);
	FlushReplicatedDirtySlots();
}

void UEquipmentManagerComponent::EnsureAllConfiguredSlotsExist()
{
	for (const FEquipmentSlotConfig& Config : SlotConfigs)
	{
		if (!Config.SlotTag.IsValid())
		{
			continue;
		}
		if (!SlotList.FindEntry(Config.SlotTag))
		{
			FEquipmentSlotEntry& NewEntry = SlotList.Items.AddDefaulted_GetRef();
			NewEntry.SlotTag = Config.SlotTag;
			NewEntry.ActivationState = EEquipmentSlotActivation::Empty;
			SlotList.MarkEntryDirty(NewEntry);
		}
	}
}

bool UEquipmentManagerComponent::HasSlotConfig(const FGameplayTag SlotTag) const
{
	return SlotTag.IsValid() && SlotConfigs.ContainsByPredicate([SlotTag](const FEquipmentSlotConfig& Config)
	{
		return Config.SlotTag == SlotTag;
	});
}

FGameplayTag UEquipmentManagerComponent::ResolveHolsterPoint(const FGameplayTag SlotTag, const UEquipmentInstance* Instance) const
{
	for (const FEquipmentSlotConfig& Config : SlotConfigs)
	{
		if (Config.SlotTag == SlotTag && Config.HolsterPointOverride.IsValid())
		{
			return Config.HolsterPointOverride;
		}
	}

	if (Instance && Instance->GetDefinition())
	{
		return Instance->GetDefinition()->WieldingRule.HolsterPoint;
	}
	return FGameplayTag();
}

TMap<FGameplayTag, FEquipmentSlotStateSnapshot> UEquipmentManagerComponent::BuildCurrentStateMap(const bool bIncludePredictedOverlay) const
{
	TMap<FGameplayTag, FEquipmentSlotStateSnapshot> Map;
	Map.Reserve(SlotConfigs.Num());

	for (const FEquipmentSlotEntry& Entry : SlotList.Items)
	{
		Map.Add(Entry.SlotTag, FEquipmentSlotStateSnapshot::FromEntry(Entry));
	}

	if (bIncludePredictedOverlay)
	{
		for (const TPair<FGameplayTag, FEquipmentPredictedSlotEntry>& Pair : PredictedOverlay)
		{
			Map.Add(Pair.Key, Pair.Value.PredictedState);
		}
	}

	return Map;
}

void UEquipmentManagerComponent::ApplyLoadout()
{
	FEquipmentLoadoutResolver{ *this }.BeginLoadoutResolution();
}

void UEquipmentManagerComponent::ResetAndReapplyLoadout()
{
	const AActor* Owner = GetOwner();
	if (!Owner || !Owner->HasAuthority())
	{
		return;
	}

	FEquipmentLoadoutResolver{ *this }.CancelPendingLoadoutWork();
	const uint64 Generation{ LoadoutResolutionGeneration };
	bHasInitiatedLoadout = true;
	PublishLoadoutReport({});
	QueuedAuthorityPhases.Reset();

	// Unslot clears each timer. A nested restore may retain items we have not reached yet.
	for (int32 Idx = SlotConfigs.Num() - 1; Idx >= 0; --Idx)
	{
		const FGameplayTag SlotTag = SlotConfigs[Idx].SlotTag;
		if (const FEquipmentSlotEntry* Entry = SlotList.FindEntry(SlotTag); Entry && Entry->Instance)
		{
			UnslotInstanceInternal(SlotTag, EquipmentTags::RemoveReason_LoadoutReset);
			if (Generation != LoadoutResolutionGeneration)
			{
				return;
			}
		}
	}

	bHasInitiatedLoadout = false;
	FEquipmentLoadoutResolver{ *this }.BeginLoadoutResolution();
}

void UEquipmentManagerComponent::ClearActiveLoadoutProvider()
{
	if (LoadoutProviders.IsValidIndex(ActiveLoadoutProviderIndex) && LoadoutProviders[ActiveLoadoutProviderIndex])
	{
		LoadoutProviders[ActiveLoadoutProviderIndex]->CancelBlueprintRequest();
	}
	ActiveLoadoutProviderIndex = INDEX_NONE;
	ActiveLoadoutProviderSource = NAME_None;

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(LoadoutProviderTimeoutTimer);
	}
	else
	{
		LoadoutProviderTimeoutTimer.Invalidate();
	}
}

FEquipmentLoadoutSnapshot UEquipmentManagerComponent::CaptureLoadoutSnapshot() const
{
	FEquipmentLoadoutSnapshot Snapshot;

	for (const FEquipmentSlotConfig& Config : SlotConfigs)
	{
		FEquipmentSnapshotEntry Entry;
		if (CaptureSlotSnapshot(Config.SlotTag, Entry))
		{
			Snapshot.Entries.Add(MoveTemp(Entry));
		}
	}

	return Snapshot;
}

bool UEquipmentManagerComponent::CaptureSlotSnapshot(const FGameplayTag SlotTag, FEquipmentSnapshotEntry& OutEntry) const
{
	const FEquipmentSlotEntry* SlotEntry = SlotList.FindEntry(SlotTag);
	if (!SlotEntry || !SlotEntry->Instance)
	{
		return false;
	}

	const UEquipmentInstance* Inst = SlotEntry->Instance.Get();
	OutEntry = FEquipmentSnapshotEntry();
	OutEntry.SlotTag = SlotTag;
	OutEntry.DefinitionId = Inst->GetDefinition() ? Inst->GetDefinition()->GetPrimaryAssetId() : Inst->GetDefinitionId();

	const bool bConsideredEquipped = SlotEntry->ActivationState == EEquipmentSlotActivation::Equipped
		|| SlotEntry->ActivationState == EEquipmentSlotActivation::Equipping;
	OutEntry.Activation = bConsideredEquipped ? EEquipmentSnapshotActivation::Equipped : EEquipmentSnapshotActivation::Slotted;
	OutEntry.WieldingPoint = bConsideredEquipped ? SlotEntry->ActiveWieldingPoint : FGameplayTag();

	FEquipmentTreeRestorer::Capture(*Inst, OutEntry);
	Inst->CapturePersistentStates(OutEntry.States);
	return true;
}

void UEquipmentManagerComponent::ApplyLoadoutSnapshot(const FEquipmentLoadoutSnapshot& Snapshot)
{
	FEquipmentLoadoutResolver{ *this }.ApplyLoadoutSnapshot(Snapshot);
}

void UEquipmentManagerComponent::PublishLoadoutReport(FEquipmentLoadoutApplyReport Report, const bool bUpdateStatus)
{
	LastLoadoutApplyReport = MoveTemp(Report);
	if (bUpdateStatus)
	{
		LoadoutStatus = LastLoadoutApplyReport.Status;
		MARK_PROPERTY_DIRTY_FROM_NAME(ThisClass, LoadoutStatus, this);
	}
}

FGameplayTag UEquipmentManagerComponent::EquipInstanceDirectlyForLoadout(
	const FGameplayTag SlotTag, const FGameplayTag PreferredPoint, const uint64 Generation)
{
	FEquipmentEquipRequest Request;
	Request.Kind = EEquipmentRequestKind::Equip;
	Request.SlotTag = SlotTag;
	Request.PreferredPoint = PreferredPoint;
	Request.SwapPolicy = EEquipmentSwapPolicy::Concurrent;
	Request.NowTime = GetServerWorldTimeSeconds();

	FGameplayTag RejectReason;
	const TOptional<FEquipmentTransitionPlan> Plan = ResolveEquipPlan(
		SlotConfigs,
		BuildCurrentStateMap(/*bIncludePredictedOverlay=*/false),
		Request,
		RejectReason);

	if (!Plan.IsSet())
	{
		UE_LOG(LogEquipment, Warning,
			TEXT("EquipInstanceDirectlyForLoadout: Failed to equip slot '%s' on %s (Reason='%s')."),
			*SlotTag.ToString(),
			*GetNameSafe(GetOwner()),
			*RejectReason.ToString());
		return RejectReason;
	}

	FEquipmentTransitionExecutor{ *this }.ExecutePlan(*Plan, Request.NowTime, {}, Generation);
	return {};
}

FGameplayTag UEquipmentManagerComponent::ResolveTargetSlotForAdd(
	const UEquipmentDefinition& Def,
	const FGameplayTag RequestedSlotTag) const
{
	if (RequestedSlotTag.IsValid())
	{
		if (!HasSlotConfig(RequestedSlotTag))
		{
			return FGameplayTag();
		}

		if (!Def.AllowedSlotTags.IsEmpty() && !Def.AllowedSlotTags.HasTag(RequestedSlotTag))
		{
			return FGameplayTag();
		}

		const FEquipmentSlotEntry* Entry = SlotList.FindEntry(RequestedSlotTag);
		return (Entry && Entry->Instance != nullptr) ? FGameplayTag() : RequestedSlotTag;
	}

	for (const FEquipmentSlotConfig& Config : SlotConfigs)
	{
		if (!Config.SlotTag.IsValid())
		{
			continue;
		}

		if (!Def.AllowedSlotTags.IsEmpty() && !Def.AllowedSlotTags.HasTag(Config.SlotTag))
		{
			continue;
		}

		const FEquipmentSlotEntry* Entry = SlotList.FindEntry(Config.SlotTag);
		if (!Entry || Entry->Instance == nullptr)
		{
			return Config.SlotTag;
		}
	}

	return FGameplayTag();
}

UEquipmentInstance* UEquipmentManagerComponent::AddEquipment(const FEquipmentAddParams& Params)
{
	const AActor* Owner = GetOwner();
	if (!Owner || !Owner->HasAuthority() || !Params.Definition)
	{
		return nullptr;
	}

	if (Params.bHasInitialState && Params.InitialState.DefinitionId.IsValid()
		&& Params.InitialState.DefinitionId != Params.Definition->GetPrimaryAssetId())
	{
		UE_LOGFMT(LogEquipment, Warning, "AddEquipment rejected initial state for a different definition ({Saved} vs {Requested}).",
			Params.InitialState.DefinitionId.ToString(), Params.Definition->GetPrimaryAssetId().ToString());
		return nullptr;
	}

	EnsureAllConfiguredSlotsExist();

	const FGameplayTag TargetSlotTag = ResolveTargetSlotForAdd(*Params.Definition, Params.SlotTag);
	if (!TargetSlotTag.IsValid())
	{
		UE_LOG(LogEquipment, Warning,
			TEXT("AddEquipment: No matching free slot found for '%s' (Requested='%s') on %s."),
			*Params.Definition->GetName(),
			*Params.SlotTag.ToString(),
			*Owner->GetName());
		return nullptr;
	}

	FEquipmentAddParams ResolvedParams = Params;
	ResolvedParams.SlotTag = TargetSlotTag;

	if (TransferHandler && !TransferHandler->CanAddEquipment(this, ResolvedParams))
	{
		return nullptr;
	}

	FEquipmentSnapshotEntry Initial{ Params.bHasInitialState ? Params.InitialState : FEquipmentSnapshotEntry{} };
	Initial.SlotTag = TargetSlotTag;
	auto* NewInstance{ FEquipmentTreeRestorer{ *this, true }.BuildAndRestoreTree(*Params.Definition, Initial, Params.SourceObject) };
	if (!SlotInstanceInternal(TargetSlotTag, NewInstance))
	{
		return nullptr;
	}

	if (TransferHandler)
	{
		TransferHandler->OnEquipmentAdded(this, NewInstance, TargetSlotTag, Params.Instigator);
	}

	OnEquipmentAddedNative.Broadcast(NewInstance, TargetSlotTag, Params.Instigator);
	OnEquipmentAdded.Broadcast(NewInstance, TargetSlotTag, Params.Instigator);

	if (Params.bEquipImmediately && FEquipmentTransitionExecutor::MatchesOccupant(SlotList.FindEntry(TargetSlotTag), NewInstance))
	{
		RequestEquipSlot(TargetSlotTag, Params.PreferredWieldingPoint);
	}

	return NewInstance;
}

bool UEquipmentManagerComponent::RemoveEquipment(
	const FGameplayTag SlotTag,
	const FGameplayTag RemoveReason,
	FEquipmentSnapshotEntry* OutSnapshot,
	AActor* Instigator)
{
	const FEquipmentSlotEntry* Entry{ SlotList.FindEntry(SlotTag) };
	return Entry && RemoveEquipmentIf(SlotTag, Entry->Instance.Get(), RemoveReason, [] { return true; }, OutSnapshot, Instigator);
}

bool UEquipmentManagerComponent::RemoveEquipmentIf(
	const FGameplayTag SlotTag,
	UEquipmentInstance* ExpectedInstance,
	const FGameplayTag RemoveReason,
	TFunctionRef<bool()> CanCommit,
	FEquipmentSnapshotEntry* OutSnapshot,
	AActor* Instigator)
{
	const AActor* Owner = GetOwner();
	if (!Owner || !Owner->HasAuthority() || !SlotTag.IsValid())
	{
		return false;
	}

	const TWeakObjectPtr<UEquipmentInstance> Expected{ ExpectedInstance };
	const auto StillMatches{ [this, SlotTag, Expected]()
	{
		return FEquipmentTransitionExecutor::MatchesOccupant(SlotList.FindEntry(SlotTag), Expected);
	} };
	// Provider queries inside the predicate can themselves call back into the manager.
	const auto CanRemoveNow{ [&]() { return StillMatches() && CanCommit() && StillMatches(); } };
	if (!CanRemoveNow())
	{
		return false;
	}

	if (TransferHandler && !TransferHandler->CanRemoveEquipment(this, SlotTag, RemoveReason, Instigator))
	{
		return false;
	}

	FEquipmentSnapshotEntry CapturedSnapshot;
	if (!StillMatches() || !CaptureSlotSnapshot(SlotTag, CapturedSnapshot) || !CanRemoveNow())
	{
		return false;
	}

	if (!UnslotInstanceInternal(SlotTag, RemoveReason))
	{
		return false;
	}
	if (OutSnapshot)
	{
		*OutSnapshot = CapturedSnapshot;
	}

	if (TransferHandler)
	{
		TransferHandler->OnEquipmentRemoved(CapturedSnapshot, RemoveReason, Instigator);
	}

	OnEquipmentRemovedNative.Broadcast(CapturedSnapshot, RemoveReason, Instigator);
	OnEquipmentRemoved.Broadcast(CapturedSnapshot, RemoveReason, Instigator);
	return true;
}

bool UEquipmentManagerComponent::K2_RemoveEquipment(
	const FGameplayTag SlotTag,
	const FGameplayTag RemoveReason,
	FEquipmentSnapshotEntry& OutSnapshot,
	AActor* Instigator)
{
	return RemoveEquipment(SlotTag, RemoveReason, &OutSnapshot, Instigator);
}

void UEquipmentManagerComponent::RequestRemoveEquipment(const FGameplayTag SlotTag, const FGameplayTag ReasonTag)
{
	AActor* Owner = GetOwner();
	if (!Owner)
	{
		return;
	}

	if (Owner->HasAuthority())
	{
		RemoveEquipment(SlotTag, ReasonTag, nullptr, Owner);
		return;
	}

	if (IsPredictingOwnerClient())
	{
		if (UEquipmentInstance* ExpectedInstance{ GetSlotInstance(SlotTag) })
		{
			Server_RequestRemoveEquipment(SlotTag, ExpectedInstance, ReasonTag);
		}
	}
}

void UEquipmentManagerComponent::Server_RequestRemoveEquipment_Implementation(
	const FGameplayTag SlotTag,
	UEquipmentInstance* ExpectedInstance,
	const FGameplayTag ReasonTag)
{
	if (!CheckServerRateLimit(GetServerWorldTimeSeconds()))
	{
		return;
	}

	RemoveEquipmentIf(SlotTag, ExpectedInstance, ReasonTag, [] { return true; }, nullptr, GetOwner());
}

void UEquipmentManagerComponent::SetDefaultLoadoutForTest(TArray<FEquipmentDefaultLoadoutEntry> InDefaultLoadout)
{
	DefaultLoadout = MoveTemp(InDefaultLoadout);
}

void UEquipmentManagerComponent::SetLoadoutProvidersForTest(
	TArray<UEquipmentLoadoutProvider*> InProviders,
	const bool bInFallbackOnFailure)
{
	LoadoutProviders.Reset();
	for (UEquipmentLoadoutProvider* Provider : InProviders)
	{
		LoadoutProviders.Add(Provider);
	}
	bFallbackToDefaultOnProviderFailure = bInFallbackOnFailure;
}

void UEquipmentManagerComponent::SetTransferHandlerForTest(UEquipmentTransferHandler* InHandler)
{
	TransferHandler = InHandler;
}

void UEquipmentManagerComponent::RegisterDefinitionForTest(const UEquipmentDefinition* InDefinition)
{
	if (InDefinition)
	{
		TestRegisteredDefinitions.Add(InDefinition->GetPrimaryAssetId(), InDefinition);
	}
}

void UEquipmentManagerComponent::SimulateProviderTimeoutForTest()
{
	if (ActiveLoadoutProviderIndex != INDEX_NONE)
	{
		FEquipmentLoadoutResolver{ *this }.HandleProviderTimeout(LoadoutResolutionGeneration, ActiveLoadoutProviderIndex, ActiveLoadoutProviderSource);
	}
}

void UEquipmentManagerComponent::TickComponent(
	const float DeltaTime,
	const ELevelTick TickType,
	FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	TickManagerInternal(DeltaTime);
}

void UEquipmentManagerComponent::TickManagerInternal(const float DeltaTime)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(UEquipmentManagerComponent_TickComponent);
	FEquipmentLifecycleDispatcher{ *this }.ResumeDeferredSlots();
	FEquipmentInputRouter{ *this }.Tick();

	OnManagerTickNative.Broadcast(DeltaTime);
	UpdateComponentTickEnabled();
}

void UEquipmentManagerComponent::SetTickRequester(const FName RequesterKey, const bool bNeedsTick)
{
	if (RequesterKey == NAME_None)
	{
		return;
	}

	if (bNeedsTick)
	{
		ExternalTickRequesters.Add(RequesterKey);
	}
	else
	{
		ExternalTickRequesters.Remove(RequesterKey);
	}

	UpdateComponentTickEnabled();
}

void UEquipmentManagerComponent::UpdateComponentTickEnabled()
{
	bool bNeedsHeldTick = false;
	for (const TPair<FGameplayTag, FEquipmentActiveInputRoute>& Pair : ActiveInputRoutes)
	{
		if (Pair.Value.bDispatchHeld)
		{
			bNeedsHeldTick = true;
			break;
		}
	}

	const bool bShouldTick = bNeedsHeldTick
		|| bLifecycleLimitReached
		|| !PendingServerInputEvents.IsEmpty()
		|| !AuthorityTransitionTimers.IsEmpty()
		|| !PredictedTransitionTimers.IsEmpty()
		|| !ExternalTickRequesters.IsEmpty();

	SetComponentTickEnabled(bShouldTick);
}

void UEquipmentManagerComponent::SetInputRoutingPolicy(const UEquipmentInputRoutingPolicy* InPolicy)
{
	if (InputRoutingPolicy != InPolicy)
	{
		InputRoutingPolicy = InPolicy;
		++OccupancyGeneration;
		CachedRouteRules.Reset();
		if (auto* Reload{ UEquipmentReloadCoordinatorComponent::Find(this) }) { Reload->OnReloadInputChanged.Broadcast(); }
	}
}

void UEquipmentManagerComponent::HandleRawInput(const FGameplayTag InputTag, const EEquipmentInputEvent Event)
{
	FEquipmentInputRouter{ *this }.HandleRawInput(InputTag, Event);
}

uint64 UEquipmentManagerComponent::TryBeginInputPress(FGameplayTag InputTag, const FEquipmentInputPressFilter& Filter)
{
	return FEquipmentInputRouter{ *this }.TryBeginInputPress(InputTag, Filter);
}

uint64 UEquipmentManagerComponent::BeginInputPress(const FGameplayTag InputTag)
{
	return FEquipmentInputRouter{ *this }.HandleRawInput(InputTag, EEquipmentInputEvent::Pressed);
}

void UEquipmentManagerComponent::Server_HandleActionInputs_Implementation(const TArray<FEquipmentNetInputEvent>& Events)
{
	FEquipmentInputRouter{ *this }.HandleServerBatch(Events);
}

bool UEquipmentManagerComponent::RequestSetTriggerMode(
	UEquipmentInstance* Instance,
	const int32 ComponentIndex,
	const int32 NewModeIndex)
{
	const AActor* Owner = GetOwner();
	const bool bPredictingClient = IsPredictingOwnerClient() || bSimulatePredictingClientForTest;
	const bool bHasAuth = !bPredictingClient && Owner && Owner->HasAuthority();

	if (!bHasAuth && !bPredictingClient)
	{
		return false;
	}

	if (!Instance || Instance->GetOuter() != this || !FindRootSlotEntryForInstance(Instance))
	{
		return false;
	}

	const UEquipmentDefinition* Def = Instance->GetDefinition();
	if (!Def)
	{
		return false;
	}

	const TConstStructView<FEquipmentComponent> CompView = Def->GetComponentAt(ComponentIndex);
	const FEquipmentComponent_TriggerMode* TriggerComp = CompView.GetPtr<FEquipmentComponent_TriggerMode>();
	if (!TriggerComp || !TriggerComp->SupportedModes.IsValidIndex(NewModeIndex) || !TriggerComp->GetModeAt(NewModeIndex))
	{
		return false;
	}

	const int32 OldModeIndex = GetEffectiveTriggerModeIndex(Instance, ComponentIndex);
	if (OldModeIndex == NewModeIndex)
	{
		return true;
	}

	bool bBlocked = false;
	OnTriggerModeChanging.Broadcast(*Instance, ComponentIndex, OldModeIndex, NewModeIndex, bBlocked);
	if (bBlocked || !FindRootSlotEntryForInstance(Instance)
		|| (bPredictingClient && !bSimulatePredictingClientForTest && !IsPredictingOwnerClient()))
	{
		return false;
	}

	if (bHasAuth)
	{
		return ExecuteAuthoritySetTriggerMode(/*RequestId=*/0, Instance, ComponentIndex, NewModeIndex);
	}

	if (PredictedOverlay.Num() + PredictedTriggerModes.Num() + PredictedActiveModules.Num() >= MaxPendingEquipRequests)
	{
		return false;
	}

	const uint16 RequestId{ FEquipmentPredictionState{ *this }.AllocateRequestId() };
	FPredictedTriggerModeEntry& Entry = PredictedTriggerModes.FindOrAdd({ Instance, ComponentIndex });
	Entry.RequestId = RequestId;
	Entry.ModeIndex = NewModeIndex;

	// A predicted change listener may issue the next request on this reliable stream.
	if (IsPredictingOwnerClient())
	{
		Server_RequestSetTriggerMode(RequestId, Instance->GetRootInstance(), Instance->GetInstanceSerialId(), ComponentIndex, NewModeIndex);
	}

	ApplyTriggerModeChange(*Instance, ComponentIndex, NewModeIndex);
	return true;
}

bool UEquipmentManagerComponent::RequestCycleTriggerMode(UEquipmentInstance* Instance, const int32 ComponentIndex)
{
	if (!Instance || !Instance->GetDefinition())
	{
		return false;
	}

	int32 ResolvedCompIdx = ComponentIndex;
	if (ResolvedCompIdx == INDEX_NONE)
	{
		ResolvedCompIdx = Instance->FindComponentIndexByType(FEquipmentComponent_TriggerMode::StaticStruct(), 0);
	}

	const TConstStructView<FEquipmentComponent> CompView = Instance->GetDefinition()->GetComponentAt(ResolvedCompIdx);
	const FEquipmentComponent_TriggerMode* TriggerComp = CompView.GetPtr<FEquipmentComponent_TriggerMode>();
	if (!TriggerComp || TriggerComp->SupportedModes.Num() <= 1)
	{
		return false;
	}

	const int32 CurrentIdx = FMath::Max(0, GetEffectiveTriggerModeIndex(Instance, ResolvedCompIdx));
	const int32 NextIdx = (CurrentIdx + 1) % TriggerComp->SupportedModes.Num();
	return RequestSetTriggerMode(Instance, ResolvedCompIdx, NextIdx);
}

int32 UEquipmentManagerComponent::GetEffectiveTriggerModeIndex(const UEquipmentInstance* Instance, const int32 ComponentIndex) const
{
	if (!Instance || !Instance->GetDefinition())
	{
		return INDEX_NONE;
	}

	const TConstStructView<FEquipmentComponent> CompView = Instance->GetDefinition()->GetComponentAt(ComponentIndex);
	const FEquipmentComponent_TriggerMode* TriggerComp = CompView.GetPtr<FEquipmentComponent_TriggerMode>();
	if (!TriggerComp || TriggerComp->SupportedModes.IsEmpty())
	{
		return INDEX_NONE;
	}

	const FPredictedTriggerModeKey Key{ const_cast<UEquipmentInstance*>(Instance), ComponentIndex };
	if (const FPredictedTriggerModeEntry* Predicted = PredictedTriggerModes.Find(Key))
	{
		if (TriggerComp->SupportedModes.IsValidIndex(Predicted->ModeIndex))
		{
			return Predicted->ModeIndex;
		}
	}

	if (const FComponentState_TriggerMode* RepState = Instance->GetReplicatedStateView(ComponentIndex).GetPtr<FComponentState_TriggerMode>())
	{
		if (TriggerComp->SupportedModes.IsValidIndex(RepState->ActiveModeIndex))
		{
			return RepState->ActiveModeIndex;
		}
	}

	return FMath::Clamp(TriggerComp->DefaultModeIndex, 0, TriggerComp->SupportedModes.Num() - 1);
}

const FEquipmentTriggerMode* UEquipmentManagerComponent::GetEffectiveTriggerMode(
	const UEquipmentInstance* Instance,
	const int32 ComponentIndex) const
{
	if (!Instance || !Instance->GetDefinition())
	{
		return nullptr;
	}

	const TConstStructView<FEquipmentComponent> CompView = Instance->GetDefinition()->GetComponentAt(ComponentIndex);
	const FEquipmentComponent_TriggerMode* TriggerComp = CompView.GetPtr<FEquipmentComponent_TriggerMode>();
	if (!TriggerComp)
	{
		return nullptr;
	}

	return TriggerComp->GetModeAt(GetEffectiveTriggerModeIndex(Instance, ComponentIndex));
}

bool UEquipmentManagerComponent::HasPredictedTriggerMode(
	const UEquipmentInstance* Instance,
	const int32 ComponentIndex,
	uint16* OutRequestId) const
{
	const FPredictedTriggerModeKey Key{ const_cast<UEquipmentInstance*>(Instance), ComponentIndex };
	if (const FPredictedTriggerModeEntry* Entry = PredictedTriggerModes.Find(Key))
	{
		if (OutRequestId)
		{
			*OutRequestId = Entry->RequestId;
		}
		return true;
	}
	return false;
}

void UEquipmentManagerComponent::Server_RequestSetTriggerMode_Implementation(
	const uint16 RequestId,
	UEquipmentInstance* Root,
	const int32 NodeSerialId,
	const int32 ComponentIndex,
	const int32 NewModeIndex)
{
	if (AcceptClientRequest(RequestId))
	{
		auto* Instance{ Root && !Root->GetParentInstance() ? Root->FindCommittedNodeBySerialId(NodeSerialId) : nullptr };
		ExecuteAuthoritySetTriggerMode(RequestId, Instance, ComponentIndex, NewModeIndex);
	}
}

bool UEquipmentManagerComponent::ExecuteAuthoritySetTriggerMode(
	const uint16 RequestId,
	UEquipmentInstance* Instance,
	const int32 ComponentIndex,
	const int32 NewModeIndex)
{
	const double Now = GetServerWorldTimeSeconds();
	if (RequestId != 0 && !CheckServerRateLimit(Now))
	{
		Client_RejectEquipRequest(RequestId, EquipmentTags::RejectReason_RateLimited);
		return false;
	}

	if (!Instance || Instance->GetOuter() != this || !FindRootSlotEntryForInstance(Instance) || !Instance->GetDefinition())
	{
		if (RequestId != 0)
		{
			Client_RejectEquipRequest(RequestId, EquipmentTags::RejectReason_InvalidInstance);
		}
		return false;
	}

	const TConstStructView<FEquipmentComponent> CompView = Instance->GetDefinition()->GetComponentAt(ComponentIndex);
	const FEquipmentComponent_TriggerMode* TriggerComp = CompView.GetPtr<FEquipmentComponent_TriggerMode>();
	if (!TriggerComp || !TriggerComp->SupportedModes.IsValidIndex(NewModeIndex) || !TriggerComp->GetModeAt(NewModeIndex))
	{
		if (RequestId != 0)
		{
			Client_RejectEquipRequest(RequestId, EquipmentTags::RejectReason_InvalidMode);
		}
		return false;
	}

	const auto* RepState{ Instance->GetReplicatedStateView(ComponentIndex).GetPtr<FComponentState_TriggerMode>() };
	if (!RepState)
	{
		if (RequestId != 0)
		{
			Client_RejectEquipRequest(RequestId, EquipmentTags::RejectReason_InvalidInstance);
		}
		return false;
	}

	const int32 OldModeIndex = TriggerComp->SupportedModes.IsValidIndex(RepState->ActiveModeIndex)
		? RepState->ActiveModeIndex
		: FMath::Clamp(TriggerComp->DefaultModeIndex, 0, TriggerComp->SupportedModes.Num() - 1);

	if (OldModeIndex != NewModeIndex)
	{
		if (RequestId != 0)
		{
			bool bBlocked = false;
			OnTriggerModeChanging.Broadcast(*Instance, ComponentIndex, OldModeIndex, NewModeIndex, bBlocked);
			// A veto listener can synchronously remove the item or change possession.
			if (LastAckedRequestId != RequestId)
			{
				return false;
			}
			if (bBlocked)
			{
				Client_RejectEquipRequest(RequestId, EquipmentTags::RejectReason_Blocked);
				return false;
			}
			if (!FindRootSlotEntryForInstance(Instance))
			{
				Client_RejectEquipRequest(RequestId, EquipmentTags::RejectReason_InvalidInstance);
				return false;
			}
		}

		// Rebind after the veto callbacks. Only a live authority row can be committed.
		if (!FEquipmentInstanceAccess::CommitTriggerMode(*Instance, ComponentIndex, NewModeIndex))
		{
			if (RequestId != 0) { Client_RejectEquipRequest(RequestId, EquipmentTags::RejectReason_InvalidInstance); }
			return false;
		}
		ApplyTriggerModeChange(*Instance, ComponentIndex, NewModeIndex);
	}

	return true;
}

void UEquipmentManagerComponent::ApplyTriggerModeChange(UEquipmentInstance& Instance, const int32 ComponentIndex, const int32 ModeIndex)
{
	FEquipmentInstanceAccess::ResetTriggerRuntime(Instance, ComponentIndex, ModeIndex);
	OnTriggerModeChangedNative.Broadcast(Instance, ComponentIndex, ModeIndex);
	// Native listeners can switch modes again or remove the item before Blueprint notification.
	if (FindRootSlotEntryForInstance(&Instance) && GetEffectiveTriggerModeIndex(&Instance, ComponentIndex) == ModeIndex)
	{
		OnTriggerModeChanged.Broadcast(&Instance, ComponentIndex, ModeIndex);
	}
}

bool FEquipmentInstanceAccess::CommitTriggerMode(UEquipmentInstance& Item, int32 ComponentIndex, int32 ModeIndex)
{
	if (!Item.HasAuthority()) { return false; }
	auto* State{ Item.GetMutableReplicatedStateView(ComponentIndex).GetPtr<FComponentState_TriggerMode>() };
	if (!State) { return false; }
	State->ActiveModeIndex = ModeIndex;
	Item.MarkReplicatedStateDirty(ComponentIndex);
	return true;
}

void FEquipmentInstanceAccess::ResetTriggerRuntime(
	UEquipmentInstance& Instance,
	const int32 ComponentIndex,
	const int32 ModeIndex)
{
	FComponentLocalState_TriggerMode* LocalState = Instance.GetMutableLocalStateView(ComponentIndex).GetPtr<FComponentLocalState_TriggerMode>();
	if (!LocalState)
	{
		return;
	}

	// Preserve NextTriggerTime across switches while clearing ModeState, buffers, bTriggerHeld, and ShotsThisActivation (§7.4).
	LocalState->Runtime.ResetForModeSwitch();

	if (const UEquipmentDefinition* Def = Instance.GetDefinition())
	{
		if (const FEquipmentComponent_TriggerMode* TriggerComp = Def->GetComponentAt(ComponentIndex).GetPtr<FEquipmentComponent_TriggerMode>())
		{
			if (const FEquipmentTriggerMode* Mode = TriggerComp->GetModeAt(ModeIndex))
			{
				(void)Mode->EnsureModeStateInitialized(LocalState->Runtime);
			}
		}
	}
}

uint16 UEquipmentManagerComponent::SimulatePredictedTriggerModeForTest(
	UEquipmentInstance* Instance,
	const int32 ComponentIndex,
	const int32 NewModeIndex)
{
	const bool bPrevSimulate = bSimulatePredictingClientForTest;
	bSimulatePredictingClientForTest = true;
	const uint16 PrevId = LocalNextRequestId;
	RequestSetTriggerMode(Instance, ComponentIndex, NewModeIndex);
	bSimulatePredictingClientForTest = bPrevSimulate;
	return (LocalNextRequestId != PrevId) ? LocalNextRequestId : 0;
}

void UEquipmentManagerComponent::SimulateServerHandleActionInputsForTest(const TArray<FEquipmentNetInputEvent>& Events)
{
	TGuardValue<bool> ServerGuard(bSimulatePredictingClientForTest, false);
	Server_HandleActionInputs_Implementation(Events);
}

void UEquipmentManagerComponent::TickManagerForTest(const float DeltaTime)
{
	TickManagerInternal(DeltaTime);
}

void UEquipmentManagerComponent::SetSimulatePredictingClientForTest(const bool bInSimulate)
{
	bSimulatePredictingClientForTest = bInSimulate;
}

void UEquipmentManagerComponent::SetResourceProvider(UObject* InProvider)
{
	if (InProvider && !InProvider->GetClass()->ImplementsInterface(UEquipmentResourceProviderInterface::StaticClass()))
	{
		UE_LOG(
			LogEquipment,
			Warning,
			TEXT("UEquipmentManagerComponent::SetResourceProvider: '%s' does not implement UEquipmentResourceProviderInterface."),
			*GetNameSafe(InProvider));
	}
	ResourceProviderOverride = InProvider;
	NotifyReserveChanged();
}

float UEquipmentManagerComponent::AddReserveResource(const FGameplayTag ReserveResourceTag, const float Amount)
{
	if (!GetOwner() || !GetOwner()->HasAuthority() || bSimulatePredictingClientForTest
		|| !ReserveResourceTag.IsValid() || !FMath::IsFinite(Amount) || Amount <= 0.0f)
	{
		return 0.0f;
	}
	UObject* Provider{ ResolveResourceProvider() };
	if (!Provider)
	{
		return 0.0f;
	}
	const float Added{ IEquipmentResourceProviderInterface::Execute_AddResource(Provider, ReserveResourceTag, Amount) };
	if (Added > 0.0f)
	{
		NotifyReserveChanged(ReserveResourceTag);
		return Added;
	}
	return 0.0f;
}

void UEquipmentManagerComponent::NotifyReserveChanged(const FGameplayTag ReserveResourceTag)
{
	if (auto* Reload{ UEquipmentReloadCoordinatorComponent::Find(this) }) { Reload->RevalidateReloads(); }
	OnReserveChangedNative.Broadcast(ReserveResourceTag);
}

UObject* UEquipmentManagerComponent::ResolveResourceProvider() const
{
	auto ImplementsProvider = [](const UObject* Candidate) -> bool
	{
		return IsValid(Candidate) && Candidate->GetClass()->ImplementsInterface(UEquipmentResourceProviderInterface::StaticClass());
	};

	if (UObject* OverrideObj = ResourceProviderOverride.Get(); ImplementsProvider(OverrideObj))
	{
		return OverrideObj;
	}

	if (AActor* OwnerActor = GetOwner())
	{
		if (ImplementsProvider(OwnerActor))
		{
			return OwnerActor;
		}

		for (UActorComponent* Comp : OwnerActor->GetComponents())
		{
			if (ImplementsProvider(Comp))
			{
				return Comp;
			}
		}

		if (const APawn* OwnerPawn = Cast<APawn>(OwnerActor))
		{
			if (APlayerState* PS = OwnerPawn->GetPlayerState())
			{
				if (ImplementsProvider(PS))
				{
					return PS;
				}

				for (UActorComponent* Comp : PS->GetComponents())
				{
					if (ImplementsProvider(Comp))
					{
						return Comp;
					}
				}
			}
		}
	}

	return nullptr;
}
