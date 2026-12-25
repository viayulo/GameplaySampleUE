#pragma once

#include "AbilitySystemComponent.h"
#include "GameplayEffect.h"
#include "GameplayEffectTypes.h"
#include "GameplayPrediction.h"
#include "GameplayTagContainer.h"

#include "EquipmentGameplayEffectsTestTypes.generated.h"

UCLASS()
class UEquipmentGameplayEffectsTestASC : public UAbilitySystemComponent
{
	GENERATED_BODY()

public:
	int32 Executions{};
	FGameplayCueParameters LastCue;

	virtual void NetMulticast_InvokeGameplayCueExecuted_WithParams_Implementation(
		FGameplayTag Tag, FPredictionKey Key, FGameplayCueParameters Params) override
	{
		++Executions;
		LastCue = Params;
		Super::NetMulticast_InvokeGameplayCueExecuted_WithParams_Implementation(Tag, Key, Params);
	}
};

UCLASS()
class UEquipmentGameplayEffectsTestGrant : public UGameplayEffect
{
	GENERATED_BODY()

public:
	UEquipmentGameplayEffectsTestGrant()
	{
		DurationPolicy = EGameplayEffectDurationType::Infinite;
	}
};
