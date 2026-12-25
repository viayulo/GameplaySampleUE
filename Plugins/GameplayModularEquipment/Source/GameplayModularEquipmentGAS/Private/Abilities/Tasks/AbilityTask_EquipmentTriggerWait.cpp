#include "Abilities/Tasks/AbilityTask_EquipmentTriggerWait.h"

#include "Engine/World.h"
#include "TimerManager.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(AbilityTask_EquipmentTriggerWait)

UAbilityTask_EquipmentTriggerWait::UAbilityTask_EquipmentTriggerWait(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
}

UAbilityTask_EquipmentTriggerWait* UAbilityTask_EquipmentTriggerWait::WaitUntilTime(
	UGameplayAbility* OwningAbility,
	const double InWaitUntilTime,
	const double InCurrentTime,
	const FName TaskInstanceName)
{
	UAbilityTask_EquipmentTriggerWait* Task = NewAbilityTask<UAbilityTask_EquipmentTriggerWait>(OwningAbility, TaskInstanceName);
	Task->TargetWaitUntilTime = InWaitUntilTime;
	Task->InitialCurrentTime = InCurrentTime;
	return Task;
}

void UAbilityTask_EquipmentTriggerWait::Activate()
{
	UWorld* World = GetWorld();
	if (!World)
	{
		HandleTimerExpired();
		return;
	}

	const float DelaySeconds = static_cast<float>(TargetWaitUntilTime - InitialCurrentTime);
	if (DelaySeconds <= 0.0f)
	{
		WaitTimerHandle = World->GetTimerManager().SetTimerForNextTick(this, &UAbilityTask_EquipmentTriggerWait::HandleTimerExpired);
	}
	else
	{
		World->GetTimerManager().SetTimer(
			WaitTimerHandle,
			this,
			&UAbilityTask_EquipmentTriggerWait::HandleTimerExpired,
			DelaySeconds,
			false);
	}
}

void UAbilityTask_EquipmentTriggerWait::OnDestroy(const bool bInOwnerFinished)
{
	if (UWorld* World = GetWorld())
	{
		if (WaitTimerHandle.IsValid())
		{
			World->GetTimerManager().ClearTimer(WaitTimerHandle);
		}
	}
	WaitTimerHandle.Invalidate();

	Super::OnDestroy(bInOwnerFinished);
}

FString UAbilityTask_EquipmentTriggerWait::GetDebugString() const
{
	const float DelaySeconds = static_cast<float>(FMath::Max(0.0, TargetWaitUntilTime - InitialCurrentTime));
	return FString::Printf(TEXT("EquipmentTriggerWait. WaitUntil=%.3f Delay=%.3fs"), TargetWaitUntilTime, DelaySeconds);
}

void UAbilityTask_EquipmentTriggerWait::HandleTimerExpired()
{
	WaitTimerHandle.Invalidate();

	if (ShouldBroadcastAbilityTaskDelegates())
	{
		OnNativeWaitElapsed.ExecuteIfBound();
		OnWaitElapsed.Broadcast();
	}

	EndTask();
}
