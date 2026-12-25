#pragma once

#include "MassEntityTraitBase.h"
#include "ProjectileFragments.h"
#include "ProjectileStickyTrait.generated.h"

struct FMassEntityTemplateBuildContext;
class UWorld;

/**
 * Optional Mass trait enabling projectiles to stick to hit components or skeletal bones.
 */
UCLASS(meta=(DisplayName="Projectile Sticky"))
class GAMEPLAYMASSPROJECTILE_API UProjectileStickyTrait : public UMassEntityTraitBase
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, Category="Projectile|Sticky")
	FProjectileStickyConfigSharedFragment StickyConfig;

	virtual void BuildTemplate(FMassEntityTemplateBuildContext& BuildContext, const UWorld& World) const override;
};
