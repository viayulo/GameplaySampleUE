#pragma once

#include "Containers/Array.h"
#include "EquipmentComponent.h"
#include "GameplayTagContainer.h"
#include "Templates/SubclassOf.h"

#include "EquipmentComponent_AbilitySet.generated.h"

#define UE_API GAMEPLAYMODULAREQUIPMENTGAS_API

class UAttributeSet;
class UGameplayAbility;
class UGameplayEffect;

/** Controls when an item's AbilitySet is granted to the owner's AbilitySystemComponent. */
UENUM(BlueprintType)
enum class EEquipmentGrantPolicy : uint8
{
	/** Granted on OnSlotted and revoked on OnUnslotted (required for responsive predicted equipping). */
	WhileSlotted,
	/** Granted on OnEquipped and revoked on OnUnequipBegin / OnUnequipped / OnUnslotted. */
	WhileEquipped
};

/** Controls how an equipment ability responds to routed ActionTag inputs. */
UENUM(BlueprintType)
enum class EEquipmentAbilityActivationPolicy : uint8
{
	/** Activate on ActionInput Pressed edge. */
	OnInputPressed,
	/** Activate on Pressed and retry while Held until active or released. */
	WhileInputHeld,
	/** Activate immediately when granted by the authority. */
	OnGrant
};

/** Controls how UEquipmentGlobalSystem_AbilitySet responds to OnTriggerModeChanging while a fire ability is active. */
UENUM(BlueprintType)
enum class EEquipmentTriggerModeChangePolicy : uint8
{
	/** Veto the trigger-mode switch whenever a UGameplayAbility_EquipmentTrigger belonging to this instance is active. */
	BlockSwitchWhileTriggered,
	/** Cancel active fire abilities belonging to this instance and permit the trigger-mode switch. */
	CancelTriggerAbilityOnSwitch,
	/** Allow trigger-mode switches without blocking or canceling active fire abilities. */
	AllowSwitchWhileTriggered
};

/** GameplayAbility entry granted as part of FEquipmentComponent_AbilitySet. */
USTRUCT(BlueprintType)
struct FEquipmentAbilityEntry
{
	GENERATED_BODY()

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AbilitySet")
	TSubclassOf<UGameplayAbility> AbilityClass;

	/** Granted ability level passed to FGameplayAbilitySpec. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AbilitySet", meta = (ClampMin = "1", UIMin = "1", UIMax = "20"))
	int32 AbilityLevel{ 1 };

	/** Optional action tag added to FGameplayAbilitySpec::GetDynamicSpecSourceTags() for isolated input routing. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AbilitySet", meta = (Categories = "EquipmentAction"))
	FGameplayTag ActionTag;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AbilitySet")
	EEquipmentAbilityActivationPolicy ActivationPolicy{ EEquipmentAbilityActivationPolicy::OnInputPressed };

	/** If true, calls ClearAbility immediately on revoke; otherwise calls SetRemoveAbilityOnEnd. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AbilitySet")
	bool bCancelOnRemove{ true };
};

/** A revocable grant needs its own active handle. Use Stacking Type = None. */
USTRUCT(BlueprintType)
struct FEquipmentGameplayEffectEntry
{
	GENERATED_BODY()

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AbilitySet")
	TSubclassOf<UGameplayEffect> EffectClass;

	/** Applied GameplayEffect level passed to MakeOutgoingSpec. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AbilitySet", meta = (ClampMin = "1.0", UIMin = "1.0", UIMax = "20.0"))
	float EffectLevel{ 1.0f };
};

/**
 * Grant settings interpreted by the GAS integration. Handles stay private to that integration.
 */
USTRUCT(BlueprintType, meta = (DisplayName = "Ability Set"))
struct FEquipmentComponent_AbilitySet : public FEquipmentComponent
{
	GENERATED_BODY()

	[[nodiscard]] UE_API virtual const UScriptStruct* GetLocalStateType() const override;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AbilitySet")
	EEquipmentGrantPolicy GrantPolicy{ EEquipmentGrantPolicy::WhileSlotted };

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AbilitySet")
	EEquipmentTriggerModeChangePolicy TriggerModeChangePolicy{ EEquipmentTriggerModeChangePolicy::BlockSwitchWhileTriggered };

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AbilitySet")
	TArray<FEquipmentAbilityEntry> Abilities;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AbilitySet")
	TArray<FEquipmentGameplayEffectEntry> GameplayEffects;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AbilitySet")
	TArray<TSubclassOf<UAttributeSet>> AttributeSets;

#if WITH_EDITOR
	UE_API virtual void ValidateComponent(int32 ComponentIndex, FDataValidationContext& Context) const override;
#endif

};

#undef UE_API
