#pragma once

#include "MassEntityTraitBase.h"
#include "ProjectileFragments.h"
#include "ProjectileCoreTrait.generated.h"

struct FMassEntityTemplateBuildContext;
class UWorld;

/**
 * Required base Mass trait adding core projectile configuration, kinematics, lifecycle, and flying state.
 */
UCLASS(meta=(DisplayName="Projectile Core"))
class GAMEPLAYMASSPROJECTILE_API UProjectileCoreTrait : public UMassEntityTraitBase
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, Category="Projectile|Core")
	FProjectileCoreConfigSharedFragment CoreConfig;

	UPROPERTY(EditAnywhere, Category="Projectile|Net")
	FProjectileNetConfigSharedFragment NetConfig;

	virtual void BuildTemplate(FMassEntityTemplateBuildContext& BuildContext, const UWorld& World) const override;
};
