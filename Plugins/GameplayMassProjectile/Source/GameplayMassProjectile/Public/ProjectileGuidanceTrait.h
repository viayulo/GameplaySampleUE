#pragma once

#include "MassEntityTraitBase.h"
#include "ProjectileFragments.h"
#include "ProjectileGuidanceTrait.generated.h"

struct FMassEntityTemplateBuildContext;
class UWorld;

/**
 * Optional Mass trait enabling mid-flight PurePursuit or ProportionalNavigation guidance.
 */
UCLASS(meta=(DisplayName="Projectile Guidance"))
class GAMEPLAYMASSPROJECTILE_API UProjectileGuidanceTrait : public UMassEntityTraitBase
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, Category="Projectile|Guidance")
	FProjectileGuidanceConfigSharedFragment GuidanceConfig;

	virtual void BuildTemplate(FMassEntityTemplateBuildContext& BuildContext, const UWorld& World) const override;
};
