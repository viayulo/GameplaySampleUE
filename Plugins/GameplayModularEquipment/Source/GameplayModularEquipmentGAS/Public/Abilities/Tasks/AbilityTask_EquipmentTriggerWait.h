#pragma once

#include "Abilities/Tasks/AbilityTask.h"
#include "Engine/TimerHandle.h"

#include "AbilityTask_EquipmentTriggerWait.generated.h"

#define UE_API GAMEPLAYMODULAREQUIPMENTGAS_API

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FEquipmentTriggerWaitElapsedDelegate);

/**
 * Latent ability task waiting until a trigger mode's scheduled WaitUntilTime elapses,
 * matching FEquipmentTriggerEvent::WaitUntil without polling ticks.
 */
UCLASS(MinimalAPI)
class UAbilityTask_EquipmentTriggerWait : public UAbilityTask
{
	GENERATED_BODY()

public:
	UE_API UAbilityTask_EquipmentTriggerWait(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

	UPROPERTY(BlueprintAssignable)
	FEquipmentTriggerWaitElapsedDelegate OnWaitElapsed;
	FSimpleDelegate OnNativeWaitElapsed;

	/** Creates and initializes a trigger-wait task scheduled to elapse at InWaitUntilTime relative to InCurrentTime. */
	UFUNCTION(BlueprintCallable, Category = "Ability|Tasks", meta = (HidePin = "OwningAbility", DefaultToSelf = "OwningAbility", BlueprintInternalUseOnly = "TRUE"))
	[[nodiscard("Bind the wait task and call ReadyForActivation to start it.")]]
	static UE_API UAbilityTask_EquipmentTriggerWait* WaitUntilTime(
		UGameplayAbility* OwningAbility,
		double InWaitUntilTime,
		double InCurrentTime,
		FName TaskInstanceName = NAME_None);

	//~ Begin UGameplayTask Interface
	UE_API virtual void Activate() override;
	UE_API virtual void OnDestroy(bool bInOwnerFinished) override;
	[[nodiscard]] UE_API virtual FString GetDebugString() const override;
	//~ End UGameplayTask Interface

	[[nodiscard]] double GetTargetWaitUntilTime() const { return TargetWaitUntilTime; }

private:
	void HandleTimerExpired();

	double TargetWaitUntilTime{ 0.0 };
	double InitialCurrentTime{ 0.0 };
	FTimerHandle WaitTimerHandle;
};

#undef UE_API
