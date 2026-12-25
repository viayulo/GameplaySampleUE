#pragma once

#include "Containers/Array.h"
#include "Math/Vector.h"
#include "ProjectileSpray.h"
#include "UObject/ObjectPtr.h"
#include "ProjectileNiagaraSpray.generated.h"

#define UE_API GAMEPLAYMASSPROJECTILEFX_API

class UNiagaraComponent;
class UNiagaraSystem;

/** One optional looping Niagara effect for a flame jet or healing mist. */
UCLASS(MinimalAPI, Blueprintable, NotPlaceable, Transient)
class AProjectileNiagaraSpray : public AProjectileSpray
{
	GENERATED_BODY()

protected:
	/** A Beam Width of zero hides the native plume. */
	UPROPERTY(EditDefaultsOnly, Category="Projectile|Spray")
	TObjectPtr<UNiagaraSystem> SpraySystem;

	UE_API virtual void UpdateSprayEffects(const FProjectileSprayCone& NewCone, const TArray<FVector>& Tips) override;

private:
	UPROPERTY(Transient)
	TObjectPtr<UNiagaraComponent> SprayFX;
};

#undef UE_API
