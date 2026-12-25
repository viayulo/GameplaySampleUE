#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "MassEntityTraitBase.h"
#include "ProjectileGASTypes.h"
#include "ProjectileGASEffectTrait.generated.h"

struct FMassEntityTemplateBuildContext;
class FDataValidationContext;
class UGameplayEffect;
class UWorld;

/**
 * Optional Mass trait attaching fallback GAS GameplayEffect classes and radial falloff settings to a projectile archetype.
 */
UCLASS(meta=(DisplayName="Projectile GAS Effect"))
class GAMEPLAYMASSPROJECTILEGAS_API UProjectileGASEffectTrait : public UMassEntityTraitBase
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, Category="Projectile|GAS")
	FProjectileGASEffectConfigSharedFragment EffectConfig;

	virtual void BuildTemplate(FMassEntityTemplateBuildContext& BuildContext, const UWorld& World) const override;

	/**
	 * Validates that a damage GameplayEffect definition carries no GameplayCues (§8 cue policy:
	 * impact visuals come from NDC and optional reaction cues go through ExecuteGameplayCue_NonReplicated).
	 */
	[[nodiscard]] static bool ValidateGameplayEffectHasNoCues(const UGameplayEffect* EffectDef, FString* OutError = nullptr);

	/** Validates all GameplayEffect classes referenced by EffectConfig against the no-cue rule. */
	[[nodiscard("Check the result before using the effects. OutErrors collects validation failures.")]]
	bool ValidateEffects(TArray<FString>& OutErrors) const;

#if WITH_EDITOR
	[[nodiscard]] virtual EDataValidationResult IsDataValid(FDataValidationContext& Context) const override;
#endif
};
