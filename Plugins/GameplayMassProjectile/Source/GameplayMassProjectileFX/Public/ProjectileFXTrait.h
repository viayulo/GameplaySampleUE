#pragma once

#include "Chaos/ChaosEngineInterface.h"
#include "Containers/Array.h"
#include "Containers/Map.h"
#include "CoreTypes.h"
#include "MassEntityTraitBase.h"
#include "Math/Vector.h"
#include "ProjectileTypes.h"
#include "UObject/SoftObjectPtr.h"
#include "ProjectileFXTrait.generated.h"

class UMaterialInterface;
class UNiagaraDataChannelAsset;
class UNiagaraSystem;
class UStaticMesh;
class UWorld;
struct FMassEntityTemplateBuildContext;

/**
 * Attaches visual FX routing (Niagara Data Channels for impacts, trails, and small bodies;
 * Instanced Static Mesh pooling for mesh bodies and stuck projectiles) to a projectile config.
 */
UCLASS(meta=(DisplayName="Projectile FX"))
class GAMEPLAYMASSPROJECTILEFX_API UProjectileFXTrait : public UMassEntityTraitBase
{
	GENERATED_BODY()

public:
	/** How flying projectile bodies are rendered (None, NDCParticle, or ISM). */
	UPROPERTY(EditAnywhere, Category="Projectile|FX")
	EProjectileBodyMode BodyMode{EProjectileBodyMode::None};

	/** Niagara Data Channel asset used when BodyMode == NDCParticle. */
	UPROPERTY(EditAnywhere, Category="Projectile|FX", meta=(EditCondition="BodyMode == EProjectileBodyMode::NDCParticle"))
	TSoftObjectPtr<UNiagaraDataChannelAsset> BodyNDC;

	/** Optional looping system that reads Body NDC. Starts on the first body write and is shared across the world. */
	UPROPERTY(EditAnywhere, Category="Projectile|FX",
		meta=(DisplayName="Body NDC System", EditCondition="BodyMode == EProjectileBodyMode::NDCParticle"))
	TSoftObjectPtr<UNiagaraSystem> BodyNDCSystem;

	/** Optional Niagara Data Channel asset for ribbon/trail points (Global NDC). */
	UPROPERTY(EditAnywhere, Category="Projectile|FX")
	TSoftObjectPtr<UNiagaraDataChannelAsset> TrailNDC;

	/** Optional looping system that reads Trail NDC. Assign the same system as Body NDC System if it reads both. */
	UPROPERTY(EditAnywhere, Category="Projectile|FX", meta=(DisplayName="Trail NDC System"))
	TSoftObjectPtr<UNiagaraSystem> TrailNDCSystem;

	/** Optional Niagara Data Channel asset for surface impact bursts (Gameplay Burst NDC). */
	UPROPERTY(EditAnywhere, Category="Projectile|FX")
	TSoftObjectPtr<UNiagaraDataChannelAsset> ImpactNDC;

	/** Category byte forwarded in impact FX entries and audio sink hooks. */
	UPROPERTY(EditAnywhere, Category="Projectile|FX")
	uint8 ImpactCategory{0};

	/** Designer map converting EPhysicalSurface to an NDC SurfaceVariant index (0..255). Baked at build time. */
	UPROPERTY(EditAnywhere, Category="Projectile|FX")
	TMap<TEnumAsByte<EPhysicalSurface>, uint8> SurfaceVariantMap;

	/** Maximum distance in cm from the nearest local camera beyond which FX entries are culled (<= 0 disables culling). */
	UPROPERTY(EditAnywhere, Category="Projectile|FX", meta=(ClampMin="0.0", Units="cm"))
	float MaxFXDistance{15000.0f};

	/** Maximum interpolated trail points appended per projectile per frame. */
	UPROPERTY(EditAnywhere, Category="Projectile|FX", meta=(ClampMin="1", ClampMax="32"))
	uint8 TrailPointsPerFrameMax{4};

	/** Desired spacing in cm between interpolated trail segments per frame. */
	UPROPERTY(EditAnywhere, Category="Projectile|FX", meta=(ClampMin="5.0", Units="cm"))
	float TrailStepDistanceCm{100.0f};

	/** Uniform scale forwarded in NDCParticle body entries. */
	UPROPERTY(EditAnywhere, Category="Projectile|FX", meta=(ClampMin="0.01"))
	float BodyScale{1.0f};

	/** Uniform scale forwarded in NDC impact entries. */
	UPROPERTY(EditAnywhere, Category="Projectile|FX", meta=(ClampMin="0.01"))
	float ImpactScale{1.0f};

	/** Static mesh used for ISM flying bodies and all stuck projectiles. */
	UPROPERTY(EditAnywhere, Category="Projectile|FX")
	TSoftObjectPtr<UStaticMesh> BodyMesh;

	/** Optional material overrides applied to the pooled ISM component. */
	UPROPERTY(EditAnywhere, Category="Projectile|FX")
	TArray<TSoftObjectPtr<UMaterialInterface>> MaterialOverrides;

	/** Mesh scale applied to ISM instances. */
	UPROPERTY(EditAnywhere, Category="Projectile|FX")
	FVector3f MeshScale{1.0f, 1.0f, 1.0f};

	/** Orientation mode for ISM instances while flying. */
	UPROPERTY(EditAnywhere, Category="Projectile|FX")
	EProjectileOrientationMode OrientationMode{EProjectileOrientationMode::Velocity};

	/** Optional per-frame cap for the Body NDC channel (0 = uncapped). */
	UPROPERTY(EditAnywhere, Category="Projectile|FX|Budget", meta=(ClampMin="0"))
	int32 MaxBodyEntriesPerFrame{0};

	/** Optional per-frame cap for the Trail NDC channel (0 = uncapped). */
	UPROPERTY(EditAnywhere, Category="Projectile|FX|Budget", meta=(ClampMin="0"))
	int32 MaxTrailEntriesPerFrame{0};

	/** Optional per-frame cap for the Impact NDC channel (0 = uncapped). */
	UPROPERTY(EditAnywhere, Category="Projectile|FX|Budget", meta=(ClampMin="0"))
	int32 MaxImpactEntriesPerFrame{0};

	virtual void BuildTemplate(FMassEntityTemplateBuildContext& BuildContext, const UWorld& World) const override;
};
