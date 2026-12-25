#pragma once

#include "Components/SceneComponent.h"
#include "Containers/Array.h"
#include "CoreTypes.h"
#include "GameplayTagContainer.h"
#include "Math/Vector.h"
#include "ProjectileTypes.h"
#include "StructUtils/InstancedStruct.h"
#include "Templates/SubclassOf.h"
#include "UObject/ObjectPtr.h"
#include "UObject/WeakObjectPtr.h"
#include "ProjectileLauncherComponent.generated.h"

class UMassEntityConfigAsset;
class AProjectileBeam;
class AProjectileAreaEffect;

/**
 * Reusable scene component for launching projectiles with deterministic cone spread,
 * burst count, owner collision ignore, and direct impact/detonation event forwarding.
 */
UCLASS(ClassGroup=(Projectile), meta=(BlueprintSpawnableComponent))
class GAMEPLAYMASSPROJECTILE_API UProjectileLauncherComponent : public USceneComponent
{
	GENERATED_BODY()

public:
	UProjectileLauncherComponent();

	/** Projectile config asset used when launching from this component. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Projectile|Launcher")
	TObjectPtr<UMassEntityConfigAsset> DefaultConfig{nullptr};

	/** Cone half-angle in degrees applied deterministically per projectile. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Projectile|Launcher", meta=(ClampMin="0.0", ClampMax="90.0", Units="deg"))
	float SpreadHalfAngleDeg{0.0f};

	/** Number of projectiles spawned per launch call. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Projectile|Launcher", meta=(ClampMin="1", ClampMax="64"))
	int32 BurstCount{1};

	/** Multiplier applied to the config asset's default InitialSpeed. Values <= 0 use the asset default. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Projectile|Launcher", meta=(ClampMin="0.0"))
	float SpeedMultiplier{1.0f};

	/** Automatically adds the owning actor to ActorsToIgnore on launch. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Projectile|Launcher")
	bool bAutoIgnoreOwner{true};

	/** Optional group tag attached to launched projectiles for remote group detonation. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Projectile|Launcher")
	FGameplayTag GroupTag;

	/** Choose Projectile Spray or Projectile Water Stream, or leave empty for the native laser. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Projectile|Beam")
	TSubclassOf<AProjectileBeam> BeamClass;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Projectile|Beam", meta=(ClampMin="0.01", Units="s"))
	float BeamPulseInterval{ 0.1f };

	/** Starts one beam following this component. Repeated starts return the live beam. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="Projectile|Beam")
	[[nodiscard]] AProjectileBeam* StartBeam();

	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="Projectile|Beam")
	[[nodiscard]] AProjectileBeam* StartBeamWithPayload(const FInstancedStruct& CustomPayload);

	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="Projectile|Beam")
	void StopBeam();

	/** Spawn a standalone area using the Projectile Area Effect trait on Default Config. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="Projectile|Area")
	[[nodiscard]] AProjectileAreaEffect* SpawnAreaEffect(FVector Origin);

	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	/** Launches along the component forward direction. Returns the first handle in the burst. */
	UFUNCTION(BlueprintCallable, Category="Projectile|Launcher")
	FProjectileHandle LaunchProjectile(int32 SpreadSeed = 0);

	/** Launches aimed toward TargetLocation. Returns the first handle in the burst. */
	UFUNCTION(BlueprintCallable, Category="Projectile|Launcher")
	FProjectileHandle LaunchTowardLocation(FVector TargetLocation, int32 SpreadSeed = 0);

	/** Launches along component forward with custom payload attached. Returns the first handle in the burst. */
	UFUNCTION(BlueprintCallable, Category="Projectile|Launcher")
	FProjectileHandle LaunchWithPayload(const FInstancedStruct& CustomPayload, int32 SpreadSeed = 0);

	/** Launches a full burst along AimDirection with optional custom payload and deterministic spread seed. */
	UFUNCTION(BlueprintCallable, Category="Projectile|Launcher")
	[[nodiscard]] TArray<FProjectileHandle> LaunchBurst(FVector AimDirection, const FInstancedStruct& CustomPayload, int32 SpreadSeed = 0);

	/** Applies deterministic cone spread matching client prediction and server verification. */
	[[nodiscard]] static FVector ApplyDeterministicSpread(const FVector& BaseDirection, float HalfAngleDeg, uint32 Seed, int32 PelletIndex);

	/** Internal dispatch entry point invoked by UProjectileEventDispatchProcessor. */
	void NotifyProjectileImpact(const FProjectileImpactEvent& Event);

	/** Internal dispatch entry point invoked by UProjectileEventDispatchProcessor. */
	void NotifyProjectileDetonation(const FProjectileDetonationEvent& Event);

	/** Native per-launcher impact delegate. */
	FOnProjectileImpactNative OnProjectileImpactNative;

	/** Native per-launcher detonation delegate. */
	FOnProjectileDetonationNative OnProjectileDetonationNative;

	/** Blueprint per-launcher impact delegate. */
	UPROPERTY(BlueprintAssignable, Category="Projectile|Launcher")
	FOnAnyProjectileImpactBP OnProjectileImpact;

	/** Blueprint per-launcher detonation delegate. */
	UPROPERTY(BlueprintAssignable, Category="Projectile|Launcher")
	FOnAnyProjectileDetonationBP OnProjectileDetonation;

private:
	[[nodiscard]] bool ResolveBeamAim(FVector& Origin, FVector& Direction) const;
	TWeakObjectPtr<AProjectileBeam> ActiveBeam;
	uint32 NextAutoSeed{1};
};
