#pragma once

#include "Chaos/ChaosEngineInterface.h"
#include "Containers/Map.h"
#include "CoreTypes.h"
#include "MassEntityTraitBase.h"
#include "ProjectilePenetrationTrait.generated.h"

struct FMassEntityTemplateBuildContext;
class UWorld;

/**
 * Optional Mass trait enabling thickness-based surface penetration.
 * Bakes designer-authored physical surface resistance overrides into a flat array at build time.
 */
UCLASS(meta=(DisplayName="Projectile Penetration"))
class GAMEPLAYMASSPROJECTILE_API UProjectilePenetrationTrait : public UMassEntityTraitBase
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, Category="Projectile|Penetration", meta=(ClampMin="0.0"))
	float InitialPower{100.0f};

	UPROPERTY(EditAnywhere, Category="Projectile|Penetration", meta=(ClampMin="0.0"))
	float EnergyLossPerCm{1.0f};

	UPROPERTY(EditAnywhere, Category="Projectile|Penetration", meta=(ClampMin="0.0", Units="cm/s"))
	float MinExitSpeed{100.0f};

	UPROPERTY(EditAnywhere, Category="Projectile|Penetration", meta=(ClampMin="1.0", Units="cm"))
	float MaxProbeThicknessCm{500.0f};

	UPROPERTY(EditAnywhere, Category="Projectile|Penetration", meta=(ClampMin="0.0"))
	float DefaultSurfaceResistance{1.0f};

	UPROPERTY(EditAnywhere, Category="Projectile|Penetration")
	TMap<TEnumAsByte<EPhysicalSurface>, float> SurfaceResistanceOverrides;

	virtual void BuildTemplate(FMassEntityTemplateBuildContext& BuildContext, const UWorld& World) const override;
};
