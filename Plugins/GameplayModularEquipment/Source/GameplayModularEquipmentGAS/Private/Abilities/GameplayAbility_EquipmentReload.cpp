#include "Abilities/GameplayAbility_EquipmentReload.h"

#include "Abilities/Tasks/AbilityTask_EquipmentTriggerWait.h"
#include "GameplayPrediction.h"
#include "EquipmentTypes.h"
#include "Engine/World.h"
#include "EquipmentInstance.h"
#include "EquipmentManagerComponent.h"
#include "EquipmentReloadCoordinatorComponent.h"
#include "GameFramework/Controller.h"
#include "GameFramework/Pawn.h"
#include "StructUtils/InstancedStruct.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(GameplayAbility_EquipmentReload)

UGameplayAbility_EquipmentReload::UGameplayAbility_EquipmentReload()
{
	InstancingPolicy = EGameplayAbilityInstancingPolicy::InstancedPerActor;
}

bool UGameplayAbility_EquipmentReload::CanActivateAbility(
	const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayTagContainer* SourceTags,
	const FGameplayTagContainer* TargetTags,
	OUT FGameplayTagContainer* OptionalRelevantTags) const
{
	if (HasConflictingAction(Handle, ActorInfo) || !Super::CanActivateAbility(Handle, ActorInfo, SourceTags, TargetTags, OptionalRelevantTags))
	{
		return false;
	}

	const UEquipmentInstance* Instance = GetExecutionHostInstance(Handle, ActorInfo);
	return Instance && Instance->CanReloadResource(ReloadResourceIdTag);
}

void UGameplayAbility_EquipmentReload::ActivateAbility(
	const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo,
	const FGameplayEventData* TriggerEventData)
{
	if (auto* Previous{ ReloadSource.Get() })
	{
		Previous->OnEquipmentEventNative.Remove(EventHandle);
	}
	const uint64 CurrentGeneration{ ++Generation };
	bBegan = false;
	Step = {};
	ReloadSource = GetExecutionHostInstance(Handle, ActorInfo);
	GrantSource = GetEquipmentInstance(Handle, ActorInfo);
	auto* Instance{ ReloadSource.Get() };
	if (!Instance || !GrantSource.IsValid())
	{
		EndAbility(Handle, ActorInfo, ActivationInfo, HasAuthority(&ActivationInfo), true);
		return;
	}
	OriginalSlot = Instance->GetRootInstance()->GetSlotTag();
	auto* Manager{ Instance->GetOwningManager() };
	const auto* Pawn{ Instance->GetOwnerPawn() };
	ReloadController = Pawn ? Pawn->GetController() : nullptr;
	ReloadProvider = Manager ? Manager->ResolveResourceProvider() : nullptr;
	bCheckReloadProvider = false;
	PoolIndex = INDEX_NONE;
	FPredictionKey Key{ ActivationInfo.GetActivationPredictionKey() };
	const int32 Serial{ GrantSource->GetInstanceSerialId() };
	Request = Key.IsLocalClientKey() ? FEquipmentReloadRequest{ Key.Current, Serial } : Instance->AllocateReloadRequest(Serial);
	OnGameplayAbilityEndedWithData.AddUObject(this, &ThisClass::HandleEnded);
	if (!HasAuthority(&ActivationInfo) && Key.IsLocalClientKey())
	{
		Key.NewRejectedDelegate().BindLambda([Weak = TWeakObjectPtr<ThisClass>{ this }, CurrentGeneration,
			Source = ReloadSource, Id = ReloadResourceIdTag, Pending = Request]()
		{
			if (Weak.IsValid() && Weak->Generation == CurrentGeneration && Source.IsValid())
			{
				Source->ReleaseReloadPrediction(Id, Pending, true);
			}
		});
	}
	const TWeakObjectPtr<ThisClass> Weak{ this };
	FEquipmentReloadDriverHooks Hooks;
	Hooks.IsCurrent = [Weak, CurrentGeneration]()
	{
		return Weak.IsValid() && Weak->Generation == CurrentGeneration && Weak->IsActive()
			&& Weak->IsReloadContextCurrent(Weak->ReloadSource.Get());
	};
	Hooks.Schedule = [Weak, CurrentGeneration](const auto& Next, double Deadline)
	{
		if (Weak.IsValid() && Weak->Generation == CurrentGeneration) { Weak->ScheduleStep(Next, Deadline); }
	};
	Hooks.End = [Weak, CurrentGeneration](const auto& Result)
	{
		if (Weak.IsValid() && Weak->Generation == CurrentGeneration && Weak->IsActive()) { Weak->FinishRun(Result); }
	};
	auto* Reload{ UEquipmentReloadCoordinatorComponent::Find(Manager) };
	DriverId = Reload ? Reload->RegisterReloadDriver(*GrantSource, *Instance, ReloadResourceIdTag, CanReloadWhileStowed(), MoveTemp(Hooks)) : 0;
	if (!DriverId)
	{
		EndAbility(Handle, ActorInfo, ActivationInfo, HasAuthority(&ActivationInfo), true);
		return;
	}
	Super::ActivateAbility(Handle, ActorInfo, ActivationInfo, TriggerEventData);
	if (!IsActive() || Generation != CurrentGeneration)
	{
		return;
	}
	FEquipmentResourceQuery Info;
	const bool bReady{ CommitAbility(Handle, ActorInfo, ActivationInfo) && IsActive()
		&& Instance->QueryResourceInfo(ReloadResourceIdTag, Info) && Info.bCanReload };
	if (!IsActive() || Generation != CurrentGeneration)
	{
		return;
	}
	PoolIndex = Info.ResourceComponentIndex;
	bCheckReloadProvider = Info.ReserveResourceTag.IsValid() && HasAuthority(&ActivationInfo);
	if (!bReady || !IsReloadContextCurrent(Instance))
	{
		EndAbility(Handle, ActorInfo, ActivationInfo, HasAuthority(&ActivationInfo), true);
		return;
	}
	EventHandle = Instance->OnEquipmentEventNative.AddUObject(this, &ThisClass::HandleEvent);
	CorrectionHandle = Instance->OnReloadCorrection.AddUObject(this, &ThisClass::HandleCorrection);
	// Begin fills Step before dispatch. A listener can synchronously end the spec.
	bBegan = true;
	const bool bStarted{ Instance->BeginReload(ReloadResourceIdTag, Request, Step) };
	if (!IsActive() || Generation != CurrentGeneration)
	{
		return;
	}
	if (!bStarted)
	{
		bBegan = false;
		EndAbility(Handle, ActorInfo, ActivationInfo, HasAuthority(&ActivationInfo), true);
		return;
	}
	if ((!IsValid(Reload) || !Reload->BindReloadDriver(DriverId, Step)) && IsActive() && CurrentGeneration == Generation)
	{
		EndAbility(Handle, ActorInfo, ActivationInfo, HasAuthority(&ActivationInfo), true);
	}
}

void UGameplayAbility_EquipmentReload::EndAbility(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled)
{
	// GAS may defer this call. HandleEnded is bound to the actual end.
	Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicateEndAbility, bWasCancelled);
}

void UGameplayAbility_EquipmentReload::HandleEnded(const FAbilityEndedData& Ended)
{
	StopWait();
	if (UEquipmentInstance* Instance{ ReloadSource.Get() })
	{
		if (auto* Reload{ UEquipmentReloadCoordinatorComponent::Find(Instance->GetOwningManager()) }) { Reload->ReleaseReloadDriver(DriverId); }
		DriverId = 0;
		Instance->OnReloadCorrection.Remove(CorrectionHandle);
		if (HasAuthority(&CurrentActivationInfo))
		{
			if (bBegan)
			{
				// A naturally completed run no longer has a live handle.
				Instance->InterruptReload(ReloadResourceIdTag, Step.Handle);
			}
			else
			{
				Instance->RejectReloadRequest(ReloadResourceIdTag, Request);
			}
		}
		else
		{
			Instance->ReleaseReloadPrediction(ReloadResourceIdTag, Request, Ended.bWasCancelled);
		}
		// A cancellation inside Started or a provider withdrawal queues its terminal
		// on the instance bus. Keep the authority listener until that dispatch.
		if (!bBegan || !HasAuthority(&CurrentActivationInfo))
		{
			Instance->OnEquipmentEventNative.Remove(EventHandle);
		}
	}
	bBegan = false;
}

void UGameplayAbility_EquipmentReload::HandleEvent(UEquipmentInstance& Source, const FEquipmentEvent& Event)
{
	const auto* Payload{ Event.Payload.GetPtr<FEquipmentReloadEventPayload>() };
	if (!Payload || &Source != ReloadSource.Get() || Payload->bHistorical || Payload->bPredicted || !HasAuthority(&CurrentActivationInfo)
		|| Payload->ResourceComponentIndex != PoolIndex || Payload->Run != Step.Handle)
	{
		return;
	}
	if (Payload->EventType == EEquipmentReloadEventType::Interrupted || Payload->EventType == EEquipmentReloadEventType::Completed)
	{
		Source.OnEquipmentEventNative.Remove(EventHandle);
	}
	else if (!bBegan)
	{
		return;
	}
	switch (Payload->EventType)
	{
	case EEquipmentReloadEventType::Started: OnReloadStarted(*Payload); break;
	case EEquipmentReloadEventType::StageEntered: OnReloadStageEntered(*Payload); break;
	case EEquipmentReloadEventType::StageCompleted: OnReloadStageCompleted(*Payload); break;
	case EEquipmentReloadEventType::StageSkipped: OnReloadStageSkipped(*Payload); break;
	case EEquipmentReloadEventType::Completed: OnReloadCompleted(*Payload); break;
	case EEquipmentReloadEventType::Interrupted: OnReloadInterrupted(*Payload); break;
	default: break;
	}
}

void UGameplayAbility_EquipmentReload::HandleCorrection(int32 ComponentIndex, const FEquipmentReloadStepResult& Correction)
{
	if (!bBegan || PoolIndex != ComponentIndex || Request != Correction.Handle.Request || !IsActive())
	{
		return;
	}
	StopWait();
	Step = Correction;
	if (ReloadSource.IsValid() && ReloadSource->GetOwningManager())
	{
		if (auto* Reload{ UEquipmentReloadCoordinatorComponent::Find(ReloadSource->GetOwningManager()) })
		{
			Reload->CorrectReloadDriver(DriverId, Step);
		}
	}
}

void UGameplayAbility_EquipmentReload::StopWait()
{
	++TaskGeneration;
	if (ActiveWaitTask)
	{
		ActiveWaitTask->OnNativeWaitElapsed.Unbind();
		ActiveWaitTask->EndTask();
		ActiveWaitTask = nullptr;
	}
}

void UGameplayAbility_EquipmentReload::FinishRun(const FEquipmentReloadStepResult& Result)
{
	const bool bAuthority{ HasAuthority(&CurrentActivationInfo) };
	const bool bInterrupted{ Result.Status != EEquipmentReloadStatus::Completed };
	if (bInterrupted && CanBeCanceled())
	{
		CancelAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, bAuthority);
	}
	else
	{
		EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, bAuthority, bInterrupted);
	}
}

void UGameplayAbility_EquipmentReload::ScheduleStep(const FEquipmentReloadStepResult& Next, double Deadline)
{
	StopWait();
	Step = Next;
	if (Deadline < 0 || !ReloadSource.IsValid()) { return; }
	auto* Manager{ ReloadSource->GetOwningManager() };
	ActiveWaitTask = UAbilityTask_EquipmentTriggerWait::WaitUntilTime(this, Deadline, Manager->GetServerWorldTimeSeconds());
	if (!ActiveWaitTask)
	{
		EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, HasAuthority(&CurrentActivationInfo), true);
		return;
	}
	ActiveWaitTask->OnNativeWaitElapsed.BindWeakLambda(this, [this, Key = Step.Key, Id = DriverId, Task = TaskGeneration]()
	{
		if (Task == TaskGeneration && Id == DriverId && ReloadSource.IsValid() && ReloadSource->GetOwningManager())
		{
			ActiveWaitTask = nullptr;
			if (auto* Reload{ UEquipmentReloadCoordinatorComponent::Find(ReloadSource->GetOwningManager()) })
			{
				Reload->WakeReloadDriver(Id, Key);
			}
		}
	});
	ActiveWaitTask->ReadyForActivation();
}

bool UGameplayAbility_EquipmentReload::IsReloadContextCurrent(const UEquipmentInstance* Instance) const
{
	if (!Instance || Instance != ReloadSource.Get() || !CurrentActorInfo || Instance != GetExecutionHostInstance()
		|| !GrantSource.IsValid() || GrantSource.Get() != GetEquipmentInstance() || Instance->GetRootInstance()->GetSlotTag() != OriginalSlot)
	{
		return false;
	}
	const auto* Manager{ Instance->GetOwningManager() };
	const auto* Pawn{ Manager ? Cast<APawn>(Manager->GetOwner()) : nullptr };
	if (!Pawn || Pawn != CurrentActorInfo->AvatarActor.Get() || !Manager->IsInstanceAttachedToLiveSlot(Instance)
		|| !IsModuleEligible(CurrentSpecHandle, CurrentActorInfo)
		|| ReloadController.IsStale() || Pawn->GetController() != ReloadController.Get())
	{
		return false;
	}
	if (bCheckReloadProvider && (ReloadProvider.IsStale() || Manager->ResolveResourceProvider() != ReloadProvider.Get()))
	{
		return false;
	}
	return CanReloadWhileStowed() || Instance->IsReadyForUse(GetEquipReadyTolerance(CurrentActorInfo, Instance));
}
