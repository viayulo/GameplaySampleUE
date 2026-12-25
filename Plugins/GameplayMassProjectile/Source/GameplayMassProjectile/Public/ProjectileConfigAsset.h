#pragma once

#include "MassEntityConfigAsset.h"
#include "UObject/ObjectMacros.h"

#include "ProjectileConfigAsset.generated.h"

/** Configure projectile flight, collision and optional behaviors with Mass traits. */
UCLASS(MinimalAPI, BlueprintType, meta=(DisplayName="Projectile Config"))
class UProjectileConfigAsset : public UMassEntityConfigAsset
{
	GENERATED_BODY()
};
