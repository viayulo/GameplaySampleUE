#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "CoreTypes.h"
#include "EditorValidatorBase.h"
#include "ProjectileConfigValidator.generated.h"

class FDataValidationContext;
class UMassEntityConfigAsset;
class UObject;
struct FAssetData;

/**
 * Editor Data Validation asset validator enforcing GameplayMassProjectile configuration invariants:
 * - UProjectileCoreTrait required whenever any projectile trait is present.
 * - EProjectileDetachPolicy::FallWithInheritedVelocity requires UProjectileBallisticsTrait.
 * - UProjectileFXTrait body/trail/impact asset presence and NDC channel types (GameplayBurst for impacts, Global for trails/bodies).
 * - Forwards per-trait IsDataValid (including optional UProjectileGASEffectTrait damage-GE no-cues rule).
 */
UCLASS()
class GAMEPLAYMASSPROJECTILEEDITOR_API UProjectileConfigValidator : public UEditorValidatorBase
{
	GENERATED_BODY()

public:
	/** Returns true if ConfigAsset contains any trait from a GameplayMassProjectile* module or known projectile trait base. */
	[[nodiscard]] static bool HasAnyProjectileTrait(const UMassEntityConfigAsset* ConfigAsset);

	/** Validates all projectile configuration invariants on ConfigAsset and appends human-readable errors to OutErrors. */
	[[nodiscard]] static bool ValidateProjectileConfigAsset(const UMassEntityConfigAsset* ConfigAsset, TArray<FString>& OutErrors);

protected:
	[[nodiscard]] virtual bool CanValidateAsset_Implementation(const FAssetData& InAssetData, UObject* InObject, FDataValidationContext& InContext) const override;
	[[nodiscard]] virtual EDataValidationResult ValidateLoadedAsset_Implementation(const FAssetData& InAssetData, UObject* InAsset, FDataValidationContext& Context) override;
};
