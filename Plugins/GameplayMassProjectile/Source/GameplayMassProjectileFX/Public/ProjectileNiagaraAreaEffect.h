#pragma once

#include "Math/Vector.h"
#include "ProjectileAreaEffect.h"
#include "UObject/ObjectPtr.h"
#include "ProjectileNiagaraAreaEffect.generated.h"

#define UE_API GAMEPLAYMASSPROJECTILEFX_API

class UNiagaraComponent;
class UNiagaraSystem;

/** Optional looping effect that follows the replicated area dimensions and lifetime. */
UCLASS(MinimalAPI, Blueprintable, Transient, NotPlaceable)
class AProjectileNiagaraAreaEffect : public AProjectileAreaEffect
{
	GENERATED_BODY()

protected:
	UPROPERTY(EditDefaultsOnly, Category="Projectile|Area")
	TObjectPtr<UNiagaraSystem> AreaSystem;

	UE_API virtual void UpdateAreaEffects(const FVector& Center, const FVector& HalfExtent, float LifeFraction) override;

private:
	UPROPERTY(Transient)
	TObjectPtr<UNiagaraComponent> AreaFX;
};

#undef UE_API
