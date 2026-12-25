#pragma once

#include "Abilities/GameplayAbility.h"
#include "EquipmentDefinition.h"
#include "EquipmentInstance.h"
#include "EquipmentTypes.h"
#include "GameplayAbilitySpec.h"
#include "GameplayAbilitySpecHandle.h"
#include "GameplayTagContainer.h"

#include <type_traits>

#include "GameplayAbility_Equipment.generated.h"

#define UE_API GAMEPLAYMODULAREQUIPMENTGAS_API

UENUM(BlueprintType)
enum class EEquipmentAbilityHostPolicy : uint8
{
	Self,
	RootWeapon
};

class UEquipmentManagerComponent;

/**
 * Abstract base GameplayAbility for equipment-granted abilities.
 * Enforces InstancedPerActor policy, resolves the owning UEquipmentInstance from the grant registry,
 * gates activation on equipment readiness, and isolates cooldowns per wielding point.
 */
UCLASS(MinimalAPI, Abstract, Blueprintable)
class UGameplayAbility_Equipment : public UGameplayAbility
{
	GENERATED_BODY()

public:
	UE_API UGameplayAbility_Equipment();

	UE_API virtual void PreActivate(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		FGameplayAbilityActivationInfo ActivationInfo, FOnGameplayAbilityEnded::FDelegate* Ended, const FGameplayEventData* Event) override;
	UE_API virtual void EndAbility(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled) override;
	UE_API virtual void OnRemoveAbility(const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilitySpec& Spec) override;

	UE_API virtual void CancelAbility(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateCancelAbility) override;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Equipment")
	EEquipmentAbilityHostPolicy HostPolicy{ EEquipmentAbilityHostPolicy::Self };

	[[nodiscard]] UE_API UEquipmentInstance* GetExecutionHostInstance(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo) const;
	[[nodiscard]] UE_API UEquipmentInstance* GetExecutionHostInstance() const;
	[[nodiscard]] UE_API bool IsModuleEligible(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo) const;
	[[nodiscard]] UE_API bool HasConflictingAction(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo) const;

	/** Returns the UEquipmentInstance registered for this ability spec. */
	UFUNCTION(BlueprintPure, Category = "Equipment|Ability")
	[[nodiscard]] UE_API UEquipmentInstance* GetEquipmentInstance() const;

	/** CDO-safe overload resolving UEquipmentInstance from (Handle, ActorInfo). */
	[[nodiscard]] UE_API UEquipmentInstance* GetEquipmentInstance(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo) const;

	UFUNCTION(BlueprintPure, Category = "Equipment|Ability")
	[[nodiscard]] UE_API const UEquipmentDefinition* GetEquipmentDefinition() const;

	UFUNCTION(BlueprintPure, Category = "Equipment|Ability")
	[[nodiscard]] UE_API UEquipmentManagerComponent* GetEquipmentManager() const;

	UFUNCTION(BlueprintPure, Category = "Equipment|Ability")
	[[nodiscard]] UE_API FGameplayTag GetActiveWieldingPoint() const;

	/** CDO-safe overload resolving ActiveWieldingPoint from the owning manager's effective slot state. */
	[[nodiscard]] UE_API FGameplayTag GetActiveWieldingPoint(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo) const;

	/** Returns ServerEquipReadyTolerance when ActorInfo has authority, or 0 on clients. */
	[[nodiscard]] UE_API float GetEquipReadyTolerance(const FGameplayAbilityActorInfo* ActorInfo, const UEquipmentInstance* Instance) const;

	/** Resolves the effective cooldown tags for this spec (incorporating per-wielding-point mapping when enabled). */
	[[nodiscard]] UE_API FGameplayTagContainer ResolveEffectiveCooldownTags(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo) const;

	template <typename TComponent>
	[[nodiscard]] const TComponent* GetEquipmentComponent(const int32 Occurrence = 0) const
	{
		static_assert(std::is_base_of_v<FEquipmentComponent, TComponent>, "TComponent must derive from FEquipmentComponent.");
		const UEquipmentDefinition* Def = GetEquipmentDefinition();
		return Def ? Def->FindComponent<TComponent>(Occurrence) : nullptr;
	}

	//~ Begin UGameplayAbility Interface
	[[nodiscard]] UE_API virtual bool CanActivateAbility(
		const FGameplayAbilitySpecHandle Handle,
		const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayTagContainer* SourceTags = nullptr,
		const FGameplayTagContainer* TargetTags = nullptr,
		OUT FGameplayTagContainer* OptionalRelevantTags = nullptr) const override;

	[[nodiscard]] UE_API virtual bool CheckCooldown(
		const FGameplayAbilitySpecHandle Handle,
		const FGameplayAbilityActorInfo* ActorInfo,
		OUT FGameplayTagContainer* OptionalRelevantTags = nullptr) const override;

	UE_API virtual void ApplyCooldown(
		const FGameplayAbilitySpecHandle Handle,
		const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo) const override;

	[[nodiscard]] UE_API virtual float GetCooldownTimeRemaining(const FGameplayAbilityActorInfo* ActorInfo) const override;

	UE_API virtual void GetCooldownTimeRemainingAndDuration(
		FGameplayAbilitySpecHandle Handle,
		const FGameplayAbilityActorInfo* ActorInfo,
		float& TimeRemaining,
		float& CooldownDuration) const override;
	//~ End UGameplayAbility Interface

private:
	// Retain only the running activation. CanActivateAbility always requires a live registry entry.
	UPROPERTY(Transient)
	TObjectPtr<UEquipmentInstance> ActiveGrantSource{};

public:

protected:
	/** If true, activation requires UEquipmentInstance::IsReadyForUse(Tolerance). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Equipment|Ability")
	bool bRequireEquipmentReady{ true };

	/** If true, applies/checks cooldown tags mapped per active wielding point (for dual-wield isolation). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Equipment|Cooldown")
	bool bUsePerWieldingPointCooldown{ true };

	/** Maps ActiveWieldingPoint -> per-point cooldown tag injected into Cooldown GE spec's DynamicGrantedTags. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Equipment|Cooldown", meta = (KeyCategories = "Equipment.WieldingPoint"))
	TMap<FGameplayTag, FGameplayTag> PointToCooldownTag;

	/** Fallback cooldown tags checked/granted when no per-point mapping matches (or bUsePerWieldingPointCooldown is false). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Equipment|Cooldown")
	FGameplayTagContainer BaseCooldownTags;
};

#undef UE_API
