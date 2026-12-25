#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "CoreTypes.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "ProjectileEditorToolsLibrary.generated.h"

class UProjectileNetConfigRegistry;

/**
 * Editor Blueprint/Python function library for validating projectile configs,
 * regenerating the deterministic UProjectileNetConfigRegistry, and generating/validating plugin sample assets.
 */
UCLASS()
class GAMEPLAYMASSPROJECTILEEDITOR_API UProjectileEditorToolsLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/**
	 * Validates all entries in Registry (count within uint16 limit, no null/duplicate paths,
	 * and each resolved UMassEntityConfigAsset passes UProjectileConfigValidator).
	 */
	UFUNCTION(BlueprintCallable, Category="Projectile|Editor")
	[[nodiscard]] static bool ValidateNetConfigRegistry(const UProjectileNetConfigRegistry* Registry, TArray<FString>& OutErrors);

	/**
	 * Scans ScanPaths (defaults to /Game and /GameplayMassProjectile when empty) for UMassEntityConfigAsset assets
	 * containing UProjectileCoreTrait, sorts deterministically by soft path, and updates Registry unless bDryRun is true.
	 */
	UFUNCTION(BlueprintCallable, Category="Projectile|Editor")
	static int32 RegenerateNetConfigRegistry(
		UProjectileNetConfigRegistry* Registry,
		const TArray<FString>& ScanPaths,
		bool bDryRun,
		TArray<FString>& OutReport);

	/**
	 * Generates plugin-local sample NDC assets, sample Niagara system, 6 projectile config presets,
	 * and L_ProjectileTestRange map under /GameplayMassProjectile/Samples/. Respects bDryRun preview logging.
	 */
	UFUNCTION(BlueprintCallable, Category="Projectile|Editor")
	[[nodiscard]] static bool GenerateSampleContent(bool bDryRun, TArray<FString>& OutReport);

	/** Loads all generated sample projectile configs under /GameplayMassProjectile/Samples/Configs/ and validates them. */
	UFUNCTION(BlueprintCallable, Category="Projectile|Editor")
	[[nodiscard]] static bool ValidateSampleContent(TArray<FString>& OutErrors);

	/** Returns the canonical asset paths for the 6 generated sample projectile configs. */
	[[nodiscard]] static TArray<FString> GetSampleConfigPackagePaths();
};
