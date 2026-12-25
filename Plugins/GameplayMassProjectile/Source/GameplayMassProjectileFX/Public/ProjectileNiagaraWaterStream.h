#pragma once

#include "ProjectileWaterStream.h"
#include "UObject/ObjectPtr.h"
#include "ProjectileNiagaraWaterStream.generated.h"

#define UE_API GAMEPLAYMASSPROJECTILEFX_API

class UNiagaraComponent;
class UNiagaraSystem;

/** Optional looping Niagara renderer. Uses the same authoritative path as the native water visual. */
UCLASS(MinimalAPI, Blueprintable, NotPlaceable, Transient)
class AProjectileNiagaraWaterStream : public AProjectileWaterStream
{
	GENERATED_BODY()

protected:
	/** Set Beam Width to zero to replace the built-in stream instead of layering an effect. */
	UPROPERTY(EditDefaultsOnly, Category="Projectile|Water")
	TObjectPtr<UNiagaraSystem> WaterSystem;

	UE_API virtual void UpdateWaterEffects(const FProjectileWaterPath& NewPath) override;

private:
	UPROPERTY(Transient)
	TObjectPtr<UNiagaraComponent> WaterFX;
};

#undef UE_API
