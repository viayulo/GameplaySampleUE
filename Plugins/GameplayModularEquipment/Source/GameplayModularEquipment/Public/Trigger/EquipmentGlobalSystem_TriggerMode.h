#pragma once

#include "EquipmentGlobalSystem.h"

#include "EquipmentGlobalSystem_TriggerMode.generated.h"

#define UE_API GAMEPLAYMODULAREQUIPMENT_API

/**
 * Stateless global system managing FEquipmentComponent_TriggerMode initialization, teardown cleanup,
 * and EquipmentAction.CycleTriggerMode input handling.
 */
UCLASS(MinimalAPI, Hidden, NotBlueprintable)
class UEquipmentGlobalSystem_TriggerMode : public UEquipmentGlobalSystem
{
	GENERATED_BODY()

public:
#if WITH_GAMEPLAY_DEBUGGER
	[[nodiscard]] UE_API virtual FString DescribeIntegration(const FEquipmentGlobalDebugContext& Context, FConstStructView Config) const override;
#endif
	[[nodiscard]] UE_API virtual const UScriptStruct* GetTargetComponentType() const override;
	[[nodiscard]] UE_API virtual EEquipmentActionInputRole GetActionInputRole(
		const FEquipmentGlobalContext& Context,
		FConstStructView ComponentData,
		FGameplayTag ActionTag, int32& OutInputPriority) const override;
	[[nodiscard]] UE_API virtual EEquipmentInputNetPolicy GetInputNetPolicy(FConstStructView ComponentData, FGameplayTag ActionTag) const override;

	UE_API virtual void OnSlotted(const FEquipmentGlobalContext& Context, FConstStructView ComponentData) const override;
	UE_API virtual void OnUnequipBegin(const FEquipmentGlobalContext& Context, FConstStructView ComponentData) const override;
	UE_API virtual void OnUnequipped(const FEquipmentGlobalContext& Context, FConstStructView ComponentData) const override;
	UE_API virtual void OnUnslotted(const FEquipmentGlobalContext& Context, FConstStructView ComponentData) const override;
	UE_API virtual void OnOwnerControllerChanged(const FEquipmentGlobalContext& Context, FConstStructView ComponentData) const override;

	UE_API virtual void OnActionInput(
		const FEquipmentGlobalContext& Context,
		FConstStructView ComponentData,
		FGameplayTag ActionTag,
		EEquipmentInputEvent InputEvent) const override;
};

#undef UE_API
