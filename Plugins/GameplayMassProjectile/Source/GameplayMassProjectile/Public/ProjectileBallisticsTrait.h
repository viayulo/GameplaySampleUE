#pragma once

#include "MassEntityTraitBase.h"
#include "ProjectileFragments.h"
#include "ProjectileBallisticsTrait.generated.h"

struct FMassEntityTemplateBuildContext;
class UWorld;

/**
 * Optional Mass trait adding gravity scaling and quadratic aerodynamic drag to a projectile.
 */
UCLASS(meta=(DisplayName="Projectile Ballistics"))
class GAMEPLAYMASSPROJECTILE_API UProjectileBallisticsTrait : public UMassEntityTraitBase
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, Category="Projectile|Ballistics")
	FProjectileBallisticsConfigSharedFragment BallisticsConfig;

	virtual void BuildTemplate(FMassEntityTemplateBuildContext& BuildContext, const UWorld& World) const override;
};
