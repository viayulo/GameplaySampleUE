#pragma once

#include "Abilities/GameplayAbility_EquipmentTrigger.h"
#include "EquipmentComponent.h"
#include "GameplayTagContainer.h"
#include "Math/Vector.h"
#include "Templates/SubclassOf.h"
#include "UObject/WeakObjectPtr.h"

#include "GameplayAbility_EquipmentTriggerProjectile.generated.h"

#define UE_API COMMONEQUIPMENTPROJECTILEGAS_API

class AProjectileBeam;
class UGameplayEffect;

USTRUCT(BlueprintType)
struct FEquipmentComponent_ProjectileGAS : public FEquipmentComponent
{
	GENERATED_BODY()

	[[nodiscard]] virtual bool RequiresGlobalSystem() const override { return false; }

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Projectile")
	TSubclassOf<UGameplayEffect> ImpactEffectOverride;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Projectile")
	TSubclassOf<UGameplayEffect> DetonationEffectOverride;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Projectile")
	float BaseDamageMagnitude{ 0.f };

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Projectile", meta = (Categories = "SetByCaller"))
	FGameplayTag DamageSetByCallerTag;
};

UCLASS(MinimalAPI, Blueprintable)
class UGameplayAbility_EquipmentTriggerProjectile : public UGameplayAbility_EquipmentTrigger
{
	GENERATED_BODY()

public:
	[[nodiscard]] UE_API virtual bool CanExecuteResolvedShot(const FEquipmentTriggerParams& Params) const override;
	/** Launch or authorize first. Only a successful batch reaches the game's ExecuteTrigger event. */
	[[nodiscard]] UE_API virtual bool TryExecuteCommittedShot(const FEquipmentTriggerParams& Params) override;
};

/** Use with Full Auto. One committed shot pays for exactly one server pulse of the held beam. */
UCLASS(MinimalAPI, Blueprintable)
class UGameplayAbility_EquipmentTriggerBeam : public UGameplayAbility_EquipmentTrigger
{
	GENERATED_BODY()

public:
	[[nodiscard]] UE_API virtual bool CanExecuteResolvedShot(const FEquipmentTriggerParams& Params) const override;
	[[nodiscard]] UE_API virtual bool TryExecuteCommittedShot(const FEquipmentTriggerParams& Params) override;
	UE_API virtual void EndAbility(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled) override;

protected:
	/** Empty uses the native laser. The trigger's RPM sets the pulse rate. */
	UPROPERTY(EditDefaultsOnly, Category="Projectile|Beam")
	TSubclassOf<AProjectileBeam> BeamClass;

private:
	[[nodiscard]] bool ResolveBeamAim(FVector& Origin, FVector& Direction) const;
	TWeakObjectPtr<AProjectileBeam> ActiveBeam;
};

#undef UE_API
