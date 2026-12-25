#pragma once

#include "EquipmentGlobalSystem.h"
#include "GameplayAbilitySpec.h"

#include "EquipmentGlobalSystem_AbilitySet.generated.h"

#define UE_API GAMEPLAYMODULAREQUIPMENTGAS_API

class UAbilitySystemComponent;
struct FComponentLocalState_AbilitySet;
struct FEquipmentComponent_AbilitySet;

/**
 * Stateless global system managing authority-only AbilitySet granting/revocation,
 * LocalOnly ASC input forwarding (via grant registry and DynamicSpecSourceTags),
 * and OnTriggerModeChanging veto/cancellation bindings.
 */
UCLASS(MinimalAPI, Hidden, NotBlueprintable)
class UEquipmentGlobalSystem_AbilitySet : public UEquipmentGlobalSystem
{
	GENERATED_BODY()

public:
	[[nodiscard]] static UE_API FGameplayAbilitySpecHandle GiveEquipmentAbility(UAbilitySystemComponent& ASC,
		UEquipmentInstance& Source, FGameplayAbilitySpec Spec, int32 ComponentIndex = INDEX_NONE);
	virtual void OnExecutionPartitionChanged(const FEquipmentGlobalContext& Context, FConstStructView ComponentData) const override
	{
		OnModuleDeactivated(Context, ComponentData);
	}
#if WITH_GAMEPLAY_DEBUGGER
	[[nodiscard]] UE_API virtual FString DescribeIntegration(const FEquipmentGlobalDebugContext& Context, FConstStructView Config) const override;
#endif
#if WITH_EDITOR
	UE_API virtual void ValidateBinding(const UEquipmentDefinition& Definition, int32 Index, FDataValidationContext& Context) const override;
#endif
	[[nodiscard]] UE_API virtual const UScriptStruct* GetTargetComponentType() const override;
	UE_API virtual void OnModuleDeactivated(const FEquipmentGlobalContext& Context, FConstStructView ComponentData) const override;
	[[nodiscard]] UE_API virtual EEquipmentActionInputRole GetActionInputRole(
		const FEquipmentGlobalContext& Context,
		FConstStructView ComponentData,
		FGameplayTag ActionTag, int32& OutInputPriority) const override;
	[[nodiscard]] UE_API virtual EEquipmentInputNetPolicy GetInputNetPolicy(FConstStructView ComponentData, FGameplayTag ActionTag) const override;

	UE_API virtual void OnSlotted(const FEquipmentGlobalContext& Context, FConstStructView ComponentData) const override;
	UE_API virtual void OnUnslotted(const FEquipmentGlobalContext& Context, FConstStructView ComponentData) const override;
	UE_API virtual void OnEquipped(const FEquipmentGlobalContext& Context, FConstStructView ComponentData) const override;
	UE_API virtual void OnUnequipBegin(const FEquipmentGlobalContext& Context, FConstStructView ComponentData) const override;
	UE_API virtual void OnUnequipped(const FEquipmentGlobalContext& Context, FConstStructView ComponentData) const override;
	UE_API virtual void OnOwnerControllerChanged(const FEquipmentGlobalContext& Context, FConstStructView ComponentData) const override;

	UE_API virtual void OnActionInput(
		const FEquipmentGlobalContext& Context,
		FConstStructView ComponentData,
		FGameplayTag ActionTag,
		EEquipmentInputEvent InputEvent) const override;

private:
	[[nodiscard]] static UAbilitySystemComponent* ResolveASC(const AActor* OwnerActor);
	static void GrantAbilitySet(
		const FEquipmentGlobalContext& Context,
		const FEquipmentComponent_AbilitySet& Comp,
		FComponentLocalState_AbilitySet& LocalState);
	static void RevokeAbilitySet(
		const FEquipmentGlobalContext& Context,
		FComponentLocalState_AbilitySet& LocalState);
	static void CancelItemActions(
		UAbilitySystemComponent& ASC,
		const UEquipmentInstance& Instance,
		bool bStowing);
};

#undef UE_API
