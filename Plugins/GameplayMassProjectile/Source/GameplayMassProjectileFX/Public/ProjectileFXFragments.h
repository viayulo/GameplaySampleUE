#pragma once

#include "Containers/Array.h"
#include "CoreTypes.h"
#include "Mass/EntityElementTypes.h"
#include "Math/Vector.h"
#include "ProjectileTypes.h"
#include "UObject/SoftObjectPtr.h"
#include "ProjectileFXFragments.generated.h"

class UMaterialInterface;
class UNiagaraDataChannelAsset;
class UStaticMesh;

/**
 * Immutable shared FX asset references and mesh rendering configuration managed by GameplayMassProjectileFX.
 */
USTRUCT()
struct GAMEPLAYMASSPROJECTILEFX_API FProjectileFXAssetConfigSharedFragment : public FMassConstSharedFragment
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category="Projectile|FX")
	TSoftObjectPtr<UNiagaraDataChannelAsset> BodyNDC;

	UPROPERTY(EditAnywhere, Category="Projectile|FX")
	TSoftObjectPtr<UNiagaraDataChannelAsset> TrailNDC;

	UPROPERTY(EditAnywhere, Category="Projectile|FX")
	TSoftObjectPtr<UNiagaraDataChannelAsset> ImpactNDC;

	UPROPERTY(EditAnywhere, Category="Projectile|FX")
	TSoftObjectPtr<UStaticMesh> BodyMesh;

	UPROPERTY(EditAnywhere, Category="Projectile|FX")
	TArray<TSoftObjectPtr<UMaterialInterface>> MaterialOverrides;

	UPROPERTY(EditAnywhere, Category="Projectile|FX")
	FVector3f MeshScale{1.0f, 1.0f, 1.0f};

	UPROPERTY(EditAnywhere, Category="Projectile|FX")
	EProjectileOrientationMode OrientationMode{EProjectileOrientationMode::Velocity};

	UPROPERTY(EditAnywhere, Category="Projectile|FX", meta=(ClampMin="0"))
	int32 MaxBodyEntriesPerFrame{0};

	UPROPERTY(EditAnywhere, Category="Projectile|FX", meta=(ClampMin="0"))
	int32 MaxTrailEntriesPerFrame{0};

	UPROPERTY(EditAnywhere, Category="Projectile|FX", meta=(ClampMin="0"))
	int32 MaxImpactEntriesPerFrame{0};
};
