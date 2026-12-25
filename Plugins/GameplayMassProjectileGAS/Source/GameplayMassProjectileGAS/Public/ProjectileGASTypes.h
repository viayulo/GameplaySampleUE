#pragma once

#include "Containers/Array.h"
#include "CoreTypes.h"
#include "Curves/CurveFloat.h"
#include "GameplayEffectTypes.h"
#include "GameplayTagContainer.h"
#include "Mass/EntityElementTypes.h"
#include "Templates/SubclassOf.h"
#include "ProjectileGASTypes.generated.h"

class UGameplayEffect;

/**
 * Per-launch GAS payload passed inside FProjectileLaunchRequest::CustomPayload.
 * Carries pre-built outgoing GameplayEffectSpecs and optional extra non-replicated cue tags.
 */
USTRUCT(BlueprintType)
struct GAMEPLAYMASSPROJECTILEGAS_API FProjectileGASPayload
{
	GENERATED_BODY()

	/** Primary GameplayEffectSpec applied on penetrating and terminal hits or continuous weapon pulses. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Projectile|GAS")
	FGameplayEffectSpecHandle ImpactEffectSpec;

	/** Primary GameplayEffectSpec applied to targets caught in a radial detonation. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Projectile|GAS")
	FGameplayEffectSpecHandle DetonationEffectSpec;

	/** Additional GameplayEffectSpecs applied alongside the primary impact or detonation spec. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Projectile|GAS")
	TArray<FGameplayEffectSpecHandle> AdditionalEffectSpecs;

	/** Optional extra GameplayCue tags executed non-replicated on owning/cosmetic or listen-server impact paths. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Projectile|GAS", meta=(Categories="GameplayCue"))
	FGameplayTagContainer ExtraImpactCueTags;

	/** Optional extra GameplayCue tags executed non-replicated on owning/cosmetic or listen-server detonation paths. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Projectile|GAS", meta=(Categories="GameplayCue"))
	FGameplayTagContainer ExtraDetonationCueTags;

	/** Distance threshold for suppressing duplicate extra cues across predicted and authoritative events (§7.6). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Projectile|GAS", meta=(ClampMin="0.0", Units="cm"))
	float CueDedupeDistanceCm{50.0f};

	/** Optional per-target falloff on this SetByCaller value in the primary impact spec for sprays. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Projectile|GAS")
	FGameplayTag SprayMagnitudeTag;

	/** Area effects are independent of the initial hit or explosion. Active enter effects are removed on exit. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Projectile|GAS")
	FGameplayEffectSpecHandle AreaEnterSpec;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Projectile|GAS")
	FGameplayEffectSpecHandle AreaPulseSpec;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Projectile|GAS")
	FGameplayEffectSpecHandle AreaExitSpec;

	/** Optional SetByCaller amount to scale on the area's pulse spec. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Projectile|GAS")
	FGameplayTag AreaMagnitudeTag;
};

/**
 * Shared fallback GAS configuration authored on UProjectileGASEffectTrait.
 * Used when FProjectileGASPayload is absent or has unset specs, and provides radial falloff for detonations.
 */
USTRUCT()
struct GAMEPLAYMASSPROJECTILEGAS_API FProjectileGASEffectConfigSharedFragment : public FMassConstSharedFragment
{
	GENERATED_BODY()

	/** Fallback GameplayEffect class instantiated when Payload.ImpactEffectSpec is unset. */
	UPROPERTY(EditAnywhere, Category="Projectile|GAS")
	TSubclassOf<UGameplayEffect> ImpactEffectClass{nullptr};

	/** Fallback GameplayEffect class instantiated when Payload.DetonationEffectSpec is unset. */
	UPROPERTY(EditAnywhere, Category="Projectile|GAS")
	TSubclassOf<UGameplayEffect> DetonationEffectClass{nullptr};

	/** Applied once per visit. Duration and infinite handles are removed when leaving the area. */
	UPROPERTY(EditAnywhere, Category="Projectile|GAS")
	TSubclassOf<UGameplayEffect> AreaEnterEffectClass;

	UPROPERTY(EditAnywhere, Category="Projectile|GAS")
	TSubclassOf<UGameplayEffect> AreaPulseEffectClass;

	UPROPERTY(EditAnywhere, Category="Projectile|GAS")
	TSubclassOf<UGameplayEffect> AreaExitEffectClass;

	/** Fallback additional GameplayEffect classes applied when AdditionalEffectSpecs is empty. */
	UPROPERTY(EditAnywhere, Category="Projectile|GAS")
	TArray<TSubclassOf<UGameplayEffect>> AdditionalEffectClasses;

	/** GameplayEffect level applied when building fallback specs. */
	UPROPERTY(EditAnywhere, Category="Projectile|GAS", meta=(ClampMin="0.0"))
	float EffectLevel{1.0f};

	/** Normalized radial falloff curve mapping clamp(1 - ClosestPointDist / Radius, 0, 1) -> [0, 1]. Empty = linear. */
	UPROPERTY(EditAnywhere, Category="Projectile|GAS")
	FRuntimeFloatCurve RadialFalloff;

	/** Extra impact cue tags executed non-replicated in addition to Payload.ExtraImpactCueTags. */
	UPROPERTY(EditAnywhere, Category="Projectile|GAS", meta=(Categories="GameplayCue"))
	FGameplayTagContainer ExtraImpactCueTags;

	/** Extra detonation cue tags executed non-replicated in addition to Payload.ExtraDetonationCueTags. */
	UPROPERTY(EditAnywhere, Category="Projectile|GAS", meta=(Categories="GameplayCue"))
	FGameplayTagContainer ExtraDetonationCueTags;

	/** Distance threshold for suppressing duplicate extra cues (§7.6). */
	UPROPERTY(EditAnywhere, Category="Projectile|GAS", meta=(ClampMin="0.0", Units="cm"))
	float CueDedupeDistanceCm{50.0f};

	/** Evaluates RadialFalloff at LinearRatio in [0, 1]. Returns LinearRatio when no curve keys are authored. */
	[[nodiscard]] float EvaluateRadialFalloff(float LinearRatio) const;
};
