#include "Abilities/GameplayAbility_EquipmentTrigger.h"

#include "Abilities/GameplayAbilityTypes.h"
#include "Abilities/GameplayAbility_EquipmentReload.h"
#include "EquipmentGameplayTags.h"
#include "Abilities/Tasks/AbilityTask_EquipmentTriggerWait.h"
#include "Abilities/Tasks/AbilityTask_WaitInputPress.h"
#include "Abilities/Tasks/AbilityTask_WaitInputRelease.h"
#include "AbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "Engine/World.h"
#include "EquipmentDefinition.h"
#include "EquipmentInstance.h"
#include "EquipmentLocalSystem.h"
#include "EquipmentManagerComponent.h"
#include "EquipmentResourceTypes.h"
#include "EquipmentShot.h"
#include "EquipmentTypes.h"
#include "GameFramework/Actor.h"
#include "GameplayAbilitySpec.h"
#include "GameplayAbilitySpecHandle.h"
#include "GameplayTagContainer.h"
#include "GameplayModularEquipmentGASModule.h"
#include "GameplayPrediction.h"
#include "Logging/StructuredLog.h"
#include "Math/UnrealMathUtility.h"
#include "Templates/Casts.h"
#include "Trigger/EquipmentComponent_TriggerMode.h"
#include "Trigger/EquipmentTriggerScheduler.h"
#include "Trigger/EquipmentTriggerMode.h"
#include "Trigger/EquipmentTriggerTypes.h"
#include "UObject/Object.h"
#include "UObject/WeakObjectPtrTemplates.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(GameplayAbility_EquipmentTrigger)

UGameplayAbility_EquipmentTrigger::UGameplayAbility_EquipmentTrigger()
{
}

bool UGameplayAbility_EquipmentTrigger::CanActivateAbility(
	const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayTagContainer* SourceTags,
	const FGameplayTagContainer* TargetTags,
	FGameplayTagContainer* OptionalRelevantTags) const
{
	AActor* const AvatarActor = ActorInfo ? ActorInfo->AvatarActor.Get() : nullptr;
	if (!AvatarActor || !ShouldActivateAbility(AvatarActor->GetLocalRole()))
	{
		return false;
	}

	UAbilitySystemComponent* const ASC = ActorInfo->AbilitySystemComponent.Get();
	if (!ASC)
	{
		return false;
	}

	const FGameplayAbilitySpec* Spec = ASC->FindAbilitySpecFromHandle(Handle);
	if (!Spec || !IsModuleEligible(Handle, ActorInfo) || HasConflictingAction(Handle, ActorInfo))
	{
		return false;
	}

	if (ASC->GetUserAbilityActivationInhibited())
	{
		return false;
	}

	UAbilitySystemGlobals& AbilityGlobals = UAbilitySystemGlobals::Get();
	if (!AbilityGlobals.ShouldIgnoreCooldowns() && !CheckCooldown(Handle, ActorInfo, OptionalRelevantTags))
	{
		return false;
	}

	if (!DoesAbilitySatisfyTagRequirements(*ASC, SourceTags, TargetTags, OptionalRelevantTags))
	{
		return false;
	}

	if (ASC->IsAbilityInputBlocked(Spec->InputID))
	{
		return false;
	}

	if (bHasBlueprintCanUse)
	{
		FGameplayTagContainer K2FailTags;
		if (!K2_CanActivateAbility(*ActorInfo, Handle, K2FailTags))
		{
			if (OptionalRelevantTags)
			{
				OptionalRelevantTags->AppendTags(K2FailTags);
			}
			return false;
		}
	}

	auto* Instance{ GetEquipmentInstance(Handle, ActorInfo) };
	if (!Instance || !Instance->HasTrigger(TriggerSelector) || Instance->IsTriggerInhibited())
	{
		return false;
	}

	if (bRequireEquipmentReady)
	{
		const float Tolerance = GetEquipReadyTolerance(ActorInfo, Instance);
		if (!Instance->IsReadyForUse(Tolerance))
		{
			return false;
		}
	}

	return true;
}

void UGameplayAbility_EquipmentTrigger::ActivateAbility(
	const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo,
	const FGameplayEventData* TriggerEventData)
{
	bModeCancelDispatched = false;
	CancelSource.Reset();
	PaymentHost = GetExecutionHostInstance(Handle, ActorInfo);
	ResourceOperation = {};
	auto* Instance{ GetEquipmentInstance(Handle, ActorInfo) };
	FPredictionKey ActivationKey{ ActivationInfo.GetActivationPredictionKey() };
	if (ActivationKey.IsLocalClientKey())
	{
		// The server receives this key with the activation. Timer callbacks have no scoped prediction key.
		// A named selector ignores its occurrence. Resolve the same source row on both peers.
		const int32 TriggerIndex{ IsValid(Instance) ? Instance->ResolveTriggerIndex(TriggerSelector) : INDEX_NONE };
		if (TriggerIndex == INDEX_NONE)
		{
			EndAbility(Handle, ActorInfo, ActivationInfo, HasAuthority(&ActivationInfo), true);
			return;
		}
		const uint32 Serial{ static_cast<uint32>(Instance->GetInstanceSerialId()) };
		const uint32 SourceKey{ Serial + 0x9e3779b9u * static_cast<uint32>(TriggerIndex) };
		ResourceOperation = { ActivationKey.Current, 0, SourceKey ? SourceKey : 1u };
		if (!HasAuthority(&ActivationInfo))
		{
			const TWeakObjectPtr<UEquipmentInstance> WeakInstance{ PaymentHost };
			ActivationKey.NewRejectedDelegate().BindLambda(
				[WeakInstance, Resource = TriggerResourceIdTag, Activation = ResourceOperation]()
				{
					if (UEquipmentInstance* Item{ WeakInstance.Get() }; Item && !Item->HasAuthority())
					{
						Item->ResolveShotAttempts(Activation);
						Item->ResolveResourceOperation(Resource, Activation);
					}
				});
		}
	}

	const double Now{ GetCurrentTriggerTime() };
	FEquipmentTriggerOutput Result;
	if (!StepTrigger(ActorInfo, Instance, EEquipmentTriggerStep::Press, Now, Result))
	{
		EndAbility(Handle, ActorInfo, ActivationInfo, HasAuthority(&ActivationInfo), true);
		return;
	}
	CancelSource = Instance;
	Instance->NotifyLocalStage(EquipmentTags::Stage_TriggerPressed);
	if (!IsActive()) { return; }
	ProcessTriggerEvent(Result.Event, Result.PreviousDeadline, Now);

	if (IsActive() && !ActiveWaitReleaseTask && !ActiveWaitPressTask)
	{
		EnsureInputReleaseTaskActive();
	}
}

void UGameplayAbility_EquipmentTrigger::EndAbility(
	const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo,
	const bool bReplicateEndAbility,
	const bool bWasCancelled)
{
	if (bWasCancelled && !bModeCancelDispatched)
	{
		bModeCancelDispatched = true;

		// The ASC can lose the granting spec while its owner is still alive.
		auto* Instance{ CancelSource.Get() };
		FEquipmentTriggerOutput Result;
		if (StepTrigger(ActorInfo, Instance, EEquipmentTriggerStep::Cancel, GetCurrentTriggerTime(), Result))
		{
			const auto& CancelEvent{ Result.Event };
			if (CancelEvent.EventTag.IsValid())
			{
				ForwardTriggerEventTag(CancelEvent.EventTag, CancelEvent.NormalizedPower);
			}
		}
	}
	else if (!bWasCancelled && IsActive())
	{
		// A terminal step can end the ability before the input task sees release.
		// Do not synthesize OnRelease (it can fire another shot) or reset cadence.
		if (UEquipmentInstance* Item{ CancelSource.Get() })
		{
			FEquipmentTriggerOutput Ignored;
			StepTrigger(ActorInfo, Item, EEquipmentTriggerStep::ClearHeld, GetCurrentTriggerTime(), Ignored);
		}
	}

	CancelSource.Reset();
	ActiveWaitTask = nullptr;
	ActiveWaitReleaseTask = nullptr;
	ActiveWaitPressTask = nullptr;

	if (HasAuthority(&ActivationInfo) && ResourceOperation.ActivationId != 0)
	{
		// Includes cancellation before a timer fires and mismatched catch-up batch sizes.
		FEquipmentResourceOperation Closed{ ResourceOperation };
		Closed.Attempt = 0;
		ResourceOperation = {};
		if (UEquipmentInstance* Item{ PaymentHost.Get() })
		{
			Item->ResolveShotAttempts(Closed);
			Item->ResolveResourceOperation(TriggerResourceIdTag, Closed);
		}
	}

	PaymentHost.Reset();
	Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicateEndAbility, bWasCancelled);
}

void UGameplayAbility_EquipmentTrigger::ExecuteTrigger_Implementation(const FEquipmentTriggerParams& Params)
{
}

void UGameplayAbility_EquipmentTrigger::CompensateFailedLaunch_Implementation(const FEquipmentTriggerParams& Params, float DebitedEquipmentAmount)
{
	UE_LOGFMT(LogEquipmentGAS, Warning,
		"Fire action {Action} failed to launch after payment for attempt {Attempt}. Equipment amount {Amount}. Supply a game-specific CompensateFailedLaunch override.",
		GetName(), Params.ShotOperation.Attempt, DebitedEquipmentAmount);
}

bool UGameplayAbility_EquipmentTrigger::CheckTriggerBlockingPrerequisites_Implementation() const
{
	if (!CurrentActorInfo || !IsModuleEligible(CurrentSpecHandle, CurrentActorInfo))
	{
		return false;
	}

	const UEquipmentInstance* Instance = GetExecutionHostInstance();
	if (!Instance || Instance->IsTriggerInhibited() || Instance->IsTriggerBlockedByReload(TriggerLockResourceIdTag))
	{
		return false;
	}

	if (bRequireEquipmentReady && !Instance->IsReadyForUse(GetEquipReadyTolerance(CurrentActorInfo, Instance)))
	{
		return false;
	}

	const UAbilitySystemComponent* ASC = CurrentActorInfo->AbilitySystemComponent.Get();
	if (!ASC)
	{
		return false;
	}

	if (!TriggerBlockingTags.IsEmpty() && ASC->HasAnyMatchingGameplayTags(TriggerBlockingTags))
	{
		return false;
	}

	return DoesAbilitySatisfyTagRequirements(*ASC);
}

float UGameplayAbility_EquipmentTrigger::ComputeTriggerAmount_Implementation(float NormalizedPower) const
{
	return TriggerAmount;
}

bool UGameplayAbility_EquipmentTrigger::CheckTriggerCostPrerequisites_Implementation() const
{
	if (bChargeAbilityCost && !UAbilitySystemGlobals::Get().ShouldIgnoreCosts() && !CheckCost(CurrentSpecHandle, CurrentActorInfo))
	{
		return false;
	}

	const UEquipmentInstance* Instance = GetExecutionHostInstance();
	return Instance && Instance == PaymentHost.Get() && (!bChargeEquipment || Instance->CanConsumeResource(TriggerResourceIdTag, CachedTriggerAmount));
}

bool UGameplayAbility_EquipmentTrigger::CommitTriggerCost_Implementation()
{
	// Split GAS's CommitAbilityCost at its last fallible check. An exact equipment debit
	// can still be refused after the earlier affordability query.
	const bool bApplyCost{ bChargeAbilityCost && !UAbilitySystemGlobals::Get().ShouldIgnoreCosts() };
	if (bApplyCost && !CheckCost(CurrentSpecHandle, CurrentActorInfo))
	{
		return false;
	}

	UEquipmentInstance* Instance{ GetExecutionHostInstance() };
	int32 ResourcePredictionId{};
	if (!IsActive() || !Instance || Instance != PaymentHost.Get() || (bChargeEquipment && !Instance->CommitConsumeResourcePredicted(
		TriggerResourceIdTag, ResourcePredictionId, CachedTriggerAmount, ResourceOperation)))
	{
		return false;
	}
	if (bApplyCost)
	{
		ApplyCost(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo);
	}
	return true;
}

bool UGameplayAbility_EquipmentTrigger::CheckTriggerCadencePrerequisites_Implementation() const
{
	if (!CheckCooldown(CurrentSpecHandle, CurrentActorInfo))
	{
		return false;
	}

	const double Tolerance = GetActiveCadenceTolerance();
	const auto* Host{ GetExecutionHostInstance() };
	return Host && (CachedStepNow + Tolerance) >= FMath::Max(CachedPreStepNextTriggerTime, Host->ChamberReadyTime);
}

void UGameplayAbility_EquipmentTrigger::HandleTriggerWaitElapsed()
{
	ActiveWaitTask = nullptr;
	if (!IsActive() || !CurrentActorInfo)
	{
		return;
	}

	auto* Instance{ GetEquipmentInstance(CurrentSpecHandle, CurrentActorInfo) };
	const double Now{ GetCurrentTriggerTime() };
	FEquipmentTriggerOutput Result;
	if (!StepTrigger(CurrentActorInfo, Instance, EEquipmentTriggerStep::Elapsed, Now, Result))
	{
		EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, HasAuthority(&CurrentActivationInfo), true);
		return;
	}
	ProcessTriggerEvent(Result.Event, Result.PreviousDeadline, Now);
}

void UGameplayAbility_EquipmentTrigger::HandleInputReleased(float /*TimeHeld*/)
{
	ActiveWaitReleaseTask = nullptr;
	if (!IsActive() || !CurrentActorInfo)
	{
		return;
	}

	auto* Instance{ GetEquipmentInstance(CurrentSpecHandle, CurrentActorInfo) };
	const double Now{ GetCurrentTriggerTime() };
	FEquipmentTriggerOutput Result;
	if (!StepTrigger(CurrentActorInfo, Instance, EEquipmentTriggerStep::Release, Now, Result))
	{
		EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, HasAuthority(&CurrentActivationInfo), true);
		return;
	}
	ProcessTriggerEvent(Result.Event, Result.PreviousDeadline, Now);

	if (IsActive() && !ActiveWaitPressTask && !ActiveWaitReleaseTask)
	{
		EnsureInputPressTaskActive();
	}
}

void UGameplayAbility_EquipmentTrigger::HandleInputPressed(float /*TimeWaited*/)
{
	ActiveWaitPressTask = nullptr;
	if (!IsActive() || !CurrentActorInfo)
	{
		return;
	}

	auto* Instance{ GetEquipmentInstance(CurrentSpecHandle, CurrentActorInfo) };
	const double Now{ GetCurrentTriggerTime() };
	FEquipmentTriggerOutput Result;
	if (!StepTrigger(CurrentActorInfo, Instance, EEquipmentTriggerStep::Press, Now, Result))
	{
		EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, HasAuthority(&CurrentActivationInfo), true);
		return;
	}
	Instance->NotifyLocalStage(EquipmentTags::Stage_TriggerPressed);
	if (!IsActive()) { return; }
	ProcessTriggerEvent(Result.Event, Result.PreviousDeadline, Now);

	if (IsActive() && !ActiveWaitReleaseTask && !ActiveWaitPressTask)
	{
		EnsureInputReleaseTaskActive();
	}
}

bool UGameplayAbility_EquipmentTrigger::StepTrigger(const FGameplayAbilityActorInfo* ActorInfo, UEquipmentInstance* Source,
	EEquipmentTriggerStep Step, double Now, FEquipmentTriggerOutput& Out, bool bSucceeded) const
{
	if (!IsValid(Source) || (CancelSource.IsValid() && CancelSource.Get() != Source)) { return false; }
	const auto* RateHost{ HostPolicy == EEquipmentAbilityHostPolicy::RootWeapon ? Source->GetRootInstance() : Source };
	if (!IsValid(RateHost)) { return false; }
	const auto* ASC{ ActorInfo ? ActorInfo->AbilitySystemComponent.Get() : nullptr };
	const FEquipmentTriggerInput Input{ Step, Now, GetActiveCadenceTolerance(),
		RateHost->EvaluateStat(EquipmentTags::Stat_TriggerRate, 1.f), RateHost->EvaluateStat(EquipmentTags::Stat_ChargeRate, 1.f),
		ASC ? ASC->GetOwnedGameplayTags() : FGameplayTagContainer::EmptyContainer, bSucceeded };
	return Source->DispatchTrigger(TriggerSelector, Input, Out);
}

double UGameplayAbility_EquipmentTrigger::GetCurrentTriggerTime() const
{
	if (const UEquipmentManagerComponent* Manager = GetEquipmentManager())
	{
		return Manager->GetServerWorldTimeSeconds();
	}

	const UWorld* World = GetWorld();
	return World ? static_cast<double>(World->GetTimeSeconds()) : 0.0;
}

double UGameplayAbility_EquipmentTrigger::GetActiveCadenceTolerance() const
{
	if (CurrentActorInfo && CurrentActorInfo->IsNetAuthority() && !CurrentActorInfo->IsLocallyControlled())
	{
		return static_cast<double>(FMath::Max(0.0f, ServerTriggerTolerance));
	}
	return 0.0;
}

FGameplayAbilitySpecHandle UGameplayAbility_EquipmentTrigger::FindAutoReload() const
{
	const auto* Host{ GetExecutionHostInstance() };
	FEquipmentResourceQuery Paid;
	if (!Host || Host->QueryBalance(TriggerResourceIdTag, Paid) != EEquipmentPaymentResult::Ready
		|| !Paid.bAutoReloadWhenEmpty || !Paid.bCanReload || Paid.bIsReloading || Paid.bInfiniteBalance
		|| Paid.CurrentAmount > KINDA_SMALL_NUMBER || Paid.ResourceComponentIndex == INDEX_NONE)
	{
		return {};
	}

	auto* ASC{ CurrentActorInfo ? CurrentActorInfo->AbilitySystemComponent.Get() : nullptr };
	if (!ASC) { return {}; }

	FGameplayAbilitySpecHandle Match;
	FScopedAbilityListLock Lock{ *ASC };
	for (const auto& Spec : ASC->GetActivatableAbilities())
	{
		const auto* Reload{ Cast<UGameplayAbility_EquipmentReload>(Spec.Ability.Get()) };
		if (!Reload || Spec.PendingRemove || Spec.RemoveAfterActivation || Spec.IsActive()
			|| Reload->GetExecutionHostInstance(Spec.Handle, CurrentActorInfo) != Host || !Reload->IsModuleEligible(Spec.Handle, CurrentActorInfo))
		{
			continue;
		}
		// An unnamed reload targets the first pool, even when fire pays a named one.
		FEquipmentResourceQuery Target;
		if (!Host->QueryResourceInfo(Reload->GetReloadResourceIdTag(), Target) || Target.ResourceComponentIndex != Paid.ResourceComponentIndex)
		{
			continue;
		}
		// Never choose between multiple reload actions by grant order.
		if (Match.IsValid()) { return {}; }
		Match = Spec.Handle;
	}
	return Match;
}

void UGameplayAbility_EquipmentTrigger::EndForAutoReload(FGameplayAbilitySpecHandle ReloadHandle, const FEquipmentTriggerEvent& Next)
{
	using EEvent = EEquipmentTriggerEventType;
	if (Next.Type != EEvent::Trigger && Next.EventTag.IsValid())
	{
		ForwardTriggerEventTag(Next.EventTag, Next.NormalizedPower);
		if (!IsActive()) { return; }
	}

	const bool bAuthority{ HasAuthority(&CurrentActivationInfo) };
	const auto ASC{ CurrentActorInfo->AbilitySystemComponent };
	const auto Host{ PaymentHost };
	// Interrupt unfinished bursts on both peers without synthesizing a release shot.
	const bool bInterrupted{ Next.Type != EEvent::Complete && Next.Type != EEvent::Failed && Next.Type != EEvent::Blocked };
	if (bInterrupted && CanBeCanceled())
	{
		CancelAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, bAuthority);
	}
	else
	{
		EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, bAuthority, bInterrupted);
	}

	// Only authority requests the grant. End callbacks can replace the item or refill the pool.
	if (bAuthority && !IsActive() && ASC.IsValid() && Host.IsValid() && Host.Get() == GetExecutionHostInstance()
		&& FindAutoReload() == ReloadHandle)
	{
		ASC->TryActivateAbility(ReloadHandle);
	}
}

bool UGameplayAbility_EquipmentTrigger::TryExecuteShot(FEquipmentTriggerParams& Params, const FEquipmentTriggerEvent& Event,
	FGameplayAbilitySpecHandle& OutAutoReload)
{
	UEquipmentInstance* Item{ Params.Instance.Get() };
	if (!IsValid(Item) || !IsActive() || Item->IsTriggerInhibited() || Item->IsTriggerBlockedByReload(TriggerLockResourceIdTag))
	{
		return false;
	}
	const FEquipmentResourceOperation ShotOperation{ ResourceOperation };
	// The server can process a held pulse before the owner's timer fires. Advance past that
	// attempt without paying or executing it again. Failing it would tear down the release
	// listener while the server is still firing. A closed activation (attempt zero) never qualifies.
	if (!Item->HasAuthority() && ShotOperation.IsAttempt()
		&& Item->GetShotState().ResolvedAttempts.ContainsByPredicate([ShotOperation](const FEquipmentResourceOperation& Through)
		{
			return Through.SameActivation(ShotOperation) && Through.Attempt >= ShotOperation.Attempt;
		}))
	{
		return true;
	}

	// A last round must retain its ability spec and shot provider through execution and notification.
	bool bDryFire{};
	const bool bFired{ Item->RunWithDeferredResourceNotifications([&]()
	{
		auto DryFire = [this, &bDryFire]()
		{
			bDryFire = true;
			if (UEquipmentInstance* Source{ CancelSource.Get() }; IsActive() && Source)
			{
				Source->NotifyLocalStage(EquipmentTags::Stage_DryTrigger);
			}
			return false;
		};
		CachedTriggerAmount = bChargeEquipment ? ComputeTriggerAmount(Params.NormalizedPower) : 0.0f;
		if (!IsActive() || !CheckTriggerCostPrerequisites())
		{
			return DryFire();
		}
		if (!IsActive())
		{
			return false;
		}
		Params.ShotOperation = ShotOperation;
		// CanExecuteResolvedShot decides whether this ability requires a valid shot.
		(void)Item->QueryShotWithSettings(ShotSettings, Params.Shot);
		if (!IsValid(Item) || !IsActive() || !CanExecuteResolvedShot(Params) || !IsActive())
		{
			return false;
		}
		// A blocked press, charge or failed shot preflight must leave the reload running.
		auto* ASC{ CurrentActorInfo ? CurrentActorInfo->AbilitySystemComponent.Get() : nullptr };
		if (!ASC || Item->IsTriggerInhibited() || Item->IsTriggerBlockedByReload(TriggerLockResourceIdTag))
		{
			return false;
		}
		FGameplayAbilitySpecHandle ReloadHandle;
		int32 ReloadIndex{ INDEX_NONE };
		for (const auto& Spec : ASC->GetActivatableAbilities())
		{
			const auto* Reload{ Spec.IsActive() ? Cast<UGameplayAbility_EquipmentReload>(Spec.Ability.Get()) : nullptr };
			if (!Reload || Reload->GetExecutionHostInstance(Spec.Handle, CurrentActorInfo) != Item)
			{
				continue;
			}
			FEquipmentResourceQuery FirePool;
			FEquipmentResourceQuery ReloadPool;
			if (!Reload->CanBeInterruptedByTrigger() || !Item->QueryResourceInfo(TriggerLockResourceIdTag, FirePool)
				|| !Item->QueryResourceInfo(Reload->GetReloadResourceIdTag(), ReloadPool)
				|| FirePool.ResourceComponentIndex != ReloadPool.ResourceComponentIndex || ReloadHandle.IsValid())
			{
				return false;
			}
			ReloadHandle = Spec.Handle;
			ReloadIndex = FirePool.ResourceComponentIndex;
		}
		if (ReloadHandle.IsValid() && HasAuthority(&CurrentActivationInfo))
		{
			const auto* Source{ GetEquipmentInstance() };
			ASC->CancelAbilityHandle(ReloadHandle);
			const auto* Remaining{ ASC->FindAbilitySpecFromHandle(ReloadHandle) };
			FEquipmentResourceQuery CurrentPool;
			if ((Remaining && Remaining->IsActive()) || !IsActive() || !IsValid(Item) || GetExecutionHostInstance() != Item
				|| GetEquipmentInstance() != Source || !ASC->FindAbilitySpecFromHandle(CurrentSpecHandle)
				|| !Item->QueryResourceInfo(TriggerLockResourceIdTag, CurrentPool) || CurrentPool.ResourceComponentIndex != ReloadIndex
				|| CurrentPool.bIsReloading || Item->IsTriggerBlockedByReload(TriggerLockResourceIdTag) || !CheckTriggerBlockingPrerequisites() || !IsActive())
			{
				return false;
			}
			if (!CheckTriggerCostPrerequisites() || !IsActive())
			{
				return DryFire();
			}
		}
		if (!IsActive() || !IsValid(Item) || !CancelSource.IsValid() || Item != PaymentHost.Get() || GetExecutionHostInstance() != Item
			|| GetEquipmentInstance() != CancelSource.Get() || Item->IsTriggerInhibited() || Item->IsTriggerBlockedByReload(TriggerLockResourceIdTag))
		{
			return false;
		}
		if (!CommitTriggerCost())
		{
			return DryFire();
		}
		if (!bChargeEquipment && IsValid(Item) && HasAuthority(&CurrentActivationInfo) && ShotOperation.IsAttempt())
		{
			// An owning client may have predicted payment for an attempt waived by the server.
			Item->ResolveResourceOperation(TriggerResourceIdTag, ShotOperation);
		}
		const float DebitedAmount{ CachedTriggerAmount };
		if (!TryExecuteCommittedShot(Params))
		{
			CompensateFailedLaunch(Params, DebitedAmount);
			return false;
		}
		if (IsActive() && !Event.bBypassCadence && GetCooldownGameplayEffect())
		{
			(void)CommitAbilityCooldown(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, false);
		}
		if (IsValid(Item))
		{
			Item->NotifyShotFired(ShotOperation, &Params.Shot);
		}
		if (Params.ShotIndex == 0 && Event.EventTag.IsValid())
		{
			ForwardTriggerEventTag(Event.EventTag, Event.NormalizedPower);
		}
		return true;
	}) };

	// Avoid a full reload path and reserve query while another shot is affordable.
	if ((bFired || bDryFire) && bChargeEquipment && CachedTriggerAmount > 0.f && IsActive() && PaymentHost.Get() == Item
		&& (bDryFire || !Item->CanConsumeResource(TriggerResourceIdTag, CachedTriggerAmount)))
	{
		OutAutoReload = FindAutoReload();
	}
	return bFired;
}

void UGameplayAbility_EquipmentTrigger::ProcessTriggerEvent(
	FEquipmentTriggerEvent Event,
	double PreStepNextTriggerTime,
	const double Now)
{
	for (int32 Iteration = 0; Iteration < MaxStepIterationsPerCall && IsActive(); ++Iteration)
	{
		if (Event.Type != EEquipmentTriggerEventType::Trigger && Event.EventTag.IsValid())
		{
			ForwardTriggerEventTag(Event.EventTag, Event.NormalizedPower);
			if (!IsActive())
			{
				return;
			}
		}

		switch (Event.Type)
		{
		case EEquipmentTriggerEventType::Trigger:
		{
			CachedPreStepNextTriggerTime = PreStepNextTriggerTime;
			CachedStepNow = Now;

			bool bPrereqsPassed = CheckTriggerBlockingPrerequisites();
			if (bPrereqsPassed && !Event.bBypassCadence)
			{
				bPrereqsPassed = CheckTriggerCadencePrerequisites();
			}

			const int32 TotalShots{ FMath::Min(FMath::Max(1, Event.ShotCount), MAX_uint16 - ResourceOperation.Attempt) };
			const int32 FirstAttempt{ ResourceOperation.Attempt + 1 };
			int32 CompletedShots{ 0 };
			FGameplayAbilitySpecHandle AutoReload;
			bool bAllShotsSucceeded = bPrereqsPassed;
			if (bPrereqsPassed)
			{
				const FGameplayTag ActivePoint = GetActiveWieldingPoint();
				UEquipmentInstance* FireInstance = GetExecutionHostInstance();

				for (int32 ShotIdx = 0; ShotIdx < TotalShots; ++ShotIdx)
				{
					ResourceOperation.Attempt = FirstAttempt + ShotIdx;
					if (ShotIdx > 0 && !CheckTriggerBlockingPrerequisites())
					{
						bAllShotsSucceeded = false;
						break;
					}

					FEquipmentTriggerParams Params;
					Params.Instance = FireInstance;
					Params.WieldingPoint = ActivePoint;
					Params.NormalizedPower = Event.NormalizedPower;
					Params.ShotIndex = ShotIdx;
					Params.ShotCount = TotalShots;
					if (!TryExecuteShot(Params, Event, AutoReload))
					{
						bAllShotsSucceeded = false;
						break;
					}
					++CompletedShots;
					if (!IsActive())
					{
						return;
					}
					if (AutoReload.IsValid())
					{
						bAllShotsSucceeded = CompletedShots == TotalShots;
						break;
					}
				}
			}

			if (!IsActive())
			{
				return;
			}
			if (!bAllShotsSucceeded)
			{
				// Reserve skipped ordinals on both peers even if the trigger mode keeps running.
				ResourceOperation.Attempt = FirstAttempt + TotalShots - 1;
				if (HasAuthority(&CurrentActivationInfo) && ResourceOperation.IsAttempt())
				{
					if (UEquipmentInstance* Item{ PaymentHost.Get() })
					{
						const FEquipmentResourceOperation Through{ ResourceOperation };
						Item->ResolveShotAttempts(Through);
						for (int32 Idx{ CompletedShots }; Idx < TotalShots; ++Idx)
						{
							Item->ResolveResourceOperation(TriggerResourceIdTag,
								{ Through.ActivationId, FirstAttempt + Idx, Through.SourceId });
						}
					}
				}
			}

			auto* Instance{ GetEquipmentInstance(CurrentSpecHandle, CurrentActorInfo) };
			FEquipmentTriggerOutput TriggerResult;
			if (!StepTrigger(CurrentActorInfo, Instance, EEquipmentTriggerStep::Result, Now, TriggerResult, bAllShotsSucceeded))
			{
				EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, HasAuthority(&CurrentActivationInfo), true);
				return;
			}

			const bool bEnforceFloor{ !Event.bBypassCadence };
			Event = TriggerResult.Event;
			if (CompletedShots && bEnforceFloor)
			{
				if (auto* Host{ PaymentHost.Get() })
				{
					Host->ChamberReadyTime = FMath::Max(Host->ChamberReadyTime, TriggerResult.NextDeadline);
				}
			}
			if (AutoReload.IsValid())
			{
				EndForAutoReload(AutoReload, Event);
				return;
			}
			if (ResourceOperation.Attempt >= MAX_uint16)
			{
				EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, HasAuthority(&CurrentActivationInfo), false);
				return;
			}
			PreStepNextTriggerTime = TriggerResult.NextDeadline;
			break;
		}

		case EEquipmentTriggerEventType::WaitUntil:
		{
			ClearWaitTimerTask();
			ActiveWaitTask = UAbilityTask_EquipmentTriggerWait::WaitUntilTime(this, Event.WaitUntilTime, Now);
			if (ActiveWaitTask)
			{
				ActiveWaitTask->OnWaitElapsed.AddDynamic(this, &UGameplayAbility_EquipmentTrigger::HandleTriggerWaitElapsed);
				ActiveWaitTask->ReadyForActivation();
			}
			return;
		}

		case EEquipmentTriggerEventType::WaitForRelease:
		case EEquipmentTriggerEventType::ChargeReady:
		{
			ClearWaitTimerTask();
			if (!ActiveWaitReleaseTask)
			{
				EnsureInputReleaseTaskActive();
			}
			return;
		}

		case EEquipmentTriggerEventType::None:
		{
			if (!ActiveWaitTask && !ActiveWaitReleaseTask && !ActiveWaitPressTask)
			{
				EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, HasAuthority(&CurrentActivationInfo), false);
			}
			return;
		}

		case EEquipmentTriggerEventType::Blocked:
		case EEquipmentTriggerEventType::Failed:
		case EEquipmentTriggerEventType::Complete:
		default:
		{
			ClearWaitTimerTask();
			EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, HasAuthority(&CurrentActivationInfo), false);
			return;
		}
		}
	}

	if (IsActive())
	{
		UE_LOG(LogEquipmentGAS, Warning,
			TEXT("UGameplayAbility_EquipmentTrigger: Reached MaxStepIterationsPerCall (%d) for '%s'; ending ability."),
			MaxStepIterationsPerCall,
			*GetName());
		EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, HasAuthority(&CurrentActivationInfo), false);
	}
}

void UGameplayAbility_EquipmentTrigger::ForwardTriggerEventTag(const FGameplayTag EventTag, const float NormalizedPower)
{
	if (!EventTag.IsValid())
	{
		return;
	}

	UEquipmentInstance* Instance = GetEquipmentInstance();
	UAbilitySystemComponent* ASC = CurrentActorInfo ? CurrentActorInfo->AbilitySystemComponent.Get() : nullptr;
	AActor* Avatar = CurrentActorInfo ? CurrentActorInfo->AvatarActor.Get() : nullptr;

	if (ASC)
	{
		FGameplayEventData EventData;
		EventData.EventTag = EventTag;
		EventData.Instigator = Avatar;
		EventData.Target = Avatar;
		EventData.OptionalObject = Instance;
		EventData.EventMagnitude = NormalizedPower;
		ASC->HandleGameplayEvent(EventTag, &EventData);
	}

	if (Instance)
	{
		FEquipmentEvent EquipEvent;
		EquipEvent.EventTag = EventTag;
		EquipEvent.Instigator = this;
		Instance->BroadcastEquipmentEvent(EquipEvent);
	}
}

void UGameplayAbility_EquipmentTrigger::EnsureInputReleaseTaskActive()
{
	if (ActiveWaitReleaseTask || !IsActive())
	{
		return;
	}

	ActiveWaitReleaseTask = UAbilityTask_WaitInputRelease::WaitInputRelease(this, false);
	if (ActiveWaitReleaseTask)
	{
		ActiveWaitReleaseTask->OnRelease.AddDynamic(this, &UGameplayAbility_EquipmentTrigger::HandleInputReleased);
		ActiveWaitReleaseTask->ReadyForActivation();
	}
}

void UGameplayAbility_EquipmentTrigger::EnsureInputPressTaskActive()
{
	if (ActiveWaitPressTask || !IsActive())
	{
		return;
	}

	ActiveWaitPressTask = UAbilityTask_WaitInputPress::WaitInputPress(this, false);
	if (ActiveWaitPressTask)
	{
		ActiveWaitPressTask->OnPress.AddDynamic(this, &UGameplayAbility_EquipmentTrigger::HandleInputPressed);
		ActiveWaitPressTask->ReadyForActivation();
	}
}

void UGameplayAbility_EquipmentTrigger::ClearWaitTimerTask()
{
	if (ActiveWaitTask)
	{
		ActiveWaitTask->OnWaitElapsed.RemoveAll(this);
		ActiveWaitTask->EndTask();
		ActiveWaitTask = nullptr;
	}
}
