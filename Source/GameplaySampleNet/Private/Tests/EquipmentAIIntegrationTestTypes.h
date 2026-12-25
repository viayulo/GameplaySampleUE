#pragma once

#include "EquipmentComponent.h"
#include "EquipmentGlobalSystem.h"
#include "EquipmentNetworkTestTypes.h"
#include "Templates/Function.h"

#include "EquipmentAIIntegrationTestTypes.generated.h"

UCLASS()
class UEquipmentAIDeniedReload : public UEquipmentNetworkTestReload
{
	GENERATED_BODY()

public:
	virtual bool CommitAbility(FGameplayAbilitySpecHandle, const FGameplayAbilityActorInfo*,
		FGameplayAbilityActivationInfo, FGameplayTagContainer*) override { return false; }
};

USTRUCT()
struct FEquipmentAIInputProbe : public FEquipmentComponent
{
	GENERATED_BODY()

	FGameplayTag Action;
	TFunction<void(EEquipmentInputEvent)> Handle;
};

/** Exercises synchronous game callbacks without changing any production routing rules. */
UCLASS()
class UEquipmentAIProbeSystem : public UEquipmentGlobalSystem
{
	GENERATED_BODY()

public:
	virtual bool ShouldAutoRegister() const override { return false; }
	virtual const UScriptStruct* GetTargetComponentType() const override { return FEquipmentAIInputProbe::StaticStruct(); }

	virtual EEquipmentActionInputRole GetActionInputRole(const FEquipmentGlobalContext&, FConstStructView Data,
		FGameplayTag Action, int32& Priority) const override
	{
		Priority = 100;
		return Data.Get<FEquipmentAIInputProbe>().Action == Action ? EEquipmentActionInputRole::Consumer : EEquipmentActionInputRole::None;
	}

	virtual EEquipmentInputNetPolicy GetInputNetPolicy(FConstStructView, FGameplayTag) const override
	{
		return EEquipmentInputNetPolicy::Both;
	}

	virtual void OnActionInput(const FEquipmentGlobalContext&, FConstStructView Data,
		FGameplayTag, EEquipmentInputEvent Event) const override
	{
		Data.Get<FEquipmentAIInputProbe>().Handle(Event);
	}
};
