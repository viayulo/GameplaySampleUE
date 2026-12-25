#pragma once

#include "Chaos/ChaosEngineInterface.h"
#include "Containers/Map.h"
#include "CoreTypes.h"
#include "MassEntityTraitBase.h"
#include "Math/Vector.h"
#include "ProjectileFragments.h"
#include "ProjectileRicochetTrait.generated.h"

struct FMassEntityTemplateBuildContext;
class UWorld;

/**
 * Optional per-physical-surface overrides for ricochet behavior.
 * Unchecked fields inherit the base values from UProjectileRicochetTrait::RicochetConfig.
 */
USTRUCT(BlueprintType)
struct GAMEPLAYMASSPROJECTILE_API FProjectileRicochetSurfaceOverride
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Projectile|Ricochet", meta=(InlineEditConditionToggle))
	bool bOverrideMaxGrazingAngle{false};

	/** Override for maximum angle in degrees between incoming velocity and the surface plane to allow ricochet. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Projectile|Ricochet", meta=(EditCondition="bOverrideMaxGrazingAngle", ClampMin="0.0", ClampMax="90.0", Units="deg"))
	float MaxGrazingAngleDeg{30.0f};

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Projectile|Ricochet", meta=(InlineEditConditionToggle))
	bool bOverrideSpeedRetention{false};

	/** Override for speed multiplier retained after ricocheting off this surface. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Projectile|Ricochet", meta=(EditCondition="bOverrideSpeedRetention", ClampMin="0.0", ClampMax="1.0"))
	float SpeedRetention{0.8f};

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Projectile|Ricochet", meta=(InlineEditConditionToggle))
	bool bOverrideRicochetChance{false};

	/** Override for probability in [0, 1] that an eligible grazing-angle impact ricochets off this surface. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Projectile|Ricochet", meta=(EditCondition="bOverrideRicochetChance", ClampMin="0.0", ClampMax="1.0"))
	float RicochetChance{1.0f};

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Projectile|Ricochet", meta=(InlineEditConditionToggle))
	bool bOverrideDirectionSpread{false};

	/** Override for maximum random angular deviation (cone half-angle in degrees) around the reflected direction on this surface. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Projectile|Ricochet", meta=(EditCondition="bOverrideDirectionSpread", ClampMin="0.0", ClampMax="90.0", Units="deg"))
	float DirectionSpreadHalfAngleDeg{0.0f};
};

/**
 * Optional Mass trait enabling grazing-angle surface ricochets with deterministic chance, direction spread,
 * and baked per-physical-surface overrides.
 */
UCLASS(meta=(DisplayName="Projectile Ricochet"))
class GAMEPLAYMASSPROJECTILE_API UProjectileRicochetTrait : public UMassEntityTraitBase
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, Category="Projectile|Ricochet")
	FProjectileRicochetConfigSharedFragment RicochetConfig;

	/** Optional per-physical-surface overrides baked into RicochetConfig.SurfaceParams at template build time. */
	UPROPERTY(EditAnywhere, Category="Projectile|Ricochet")
	TMap<TEnumAsByte<EPhysicalSurface>, FProjectileRicochetSurfaceOverride> SurfaceOverrides;

	virtual void BuildTemplate(FMassEntityTemplateBuildContext& BuildContext, const UWorld& World) const override;

	/** Derives a deterministic RNG seed from a projectile's spread seed and zero-based ricochet attempt index. */
	[[nodiscard]] static uint32 ComputeDeterministicRicochetSeed(uint32 SpreadSeed, uint32 AttemptIndex);

	/** Evaluates whether a ricochet succeeds for the configured probability [0, 1] using SpreadSeed and AttemptIndex. */
	[[nodiscard]] static bool RollDeterministicRicochetChance(float RicochetChance, uint32 SpreadSeed, uint32 AttemptIndex);

	/**
	 * Applies deterministic cone variation around ReflectedDirection to simulate uneven surfaces,
	 * keeping the output strictly on the outgoing side of SurfaceNormal and within SpreadHalfAngleDeg.
	 */
	[[nodiscard]] static FVector ApplyDeterministicRicochetSpread(
		const FVector& ReflectedDirection,
		const FVector& SurfaceNormal,
		float SpreadHalfAngleDeg,
		uint32 SpreadSeed,
		uint32 AttemptIndex);
};
