#pragma once

#include "MassEntityTraitBase.h"
#include "ProjectileFragments.h"
#include "ProjectileDetonationTrait.generated.h"

struct FMassEntityTemplateBuildContext;
class UWorld;

/**
 * Optional Mass trait enabling radial detonation on impact, expiry, detach, or remote trigger.
 */
UCLASS(meta=(DisplayName="Projectile Detonation"))
class GAMEPLAYMASSPROJECTILE_API UProjectileDetonationTrait : public UMassEntityTraitBase
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, Category="Projectile|Detonation")
	FProjectileDetonationConfigSharedFragment DetonationConfig;

	virtual void BuildTemplate(FMassEntityTemplateBuildContext& BuildContext, const UWorld& World) const override;
};
