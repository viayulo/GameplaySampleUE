#pragma once

#include "CoreTypes.h"
#include "Engine/EngineTypes.h"
#include "Mass/EntityElementTypes.h"
#include "MassEntityTraitBase.h"
#include "Math/Color.h"
#include "Templates/SubclassOf.h"
#include "ProjectileAreaEffectTrait.generated.h"

#define UE_API GAMEPLAYMASSPROJECTILE_API

class AProjectileAreaEffect;
class UWorld;
struct FMassEntityTemplateBuildContext;

UENUM(BlueprintType)
enum class EProjectileAreaShape : uint8
{
	Cylinder,
	Sphere,
	Box
};

/** World-aligned dimensions in cm. Expansion affects the horizontal footprint and the full sphere. */
USTRUCT(BlueprintType)
struct FProjectileAreaSettings
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Area")
	EProjectileAreaShape Shape{ EProjectileAreaShape::Cylinder };

	/** Radius for spheres and cylinders, half length along world X for boxes. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Area", meta=(ClampMin="1", Units="cm"))
	float Radius{ 250.f };

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Area", meta=(ClampMin="1", Units="cm"))
	float BoxHalfWidth{ 150.f };

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Area", meta=(ClampMin="1", Units="cm"))
	float HalfHeight{ 40.f };

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Area", meta=(Units="cm"))
	float HeightOffset{};

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Area", meta=(ClampMin="0"))
	float EndScale{ 1.f };

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Area", meta=(ClampMin="0", Units="s"))
	float ActivationDelay{};

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Area", meta=(ClampMin="0.01", Units="s"))
	float Duration{ 6.f };

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Area", meta=(ClampMin="0.01", Units="s"))
	float PulseInterval{ 0.5f };

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Area")
	TEnumAsByte<ECollisionChannel> TraceChannel{ ECC_Visibility };

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Area")
	bool bRequireLineOfSight{ true };

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Area")
	bool bAffectInstigator{};

	/** Linear falloff from full strength at the center to this fraction at the boundary. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Area", meta=(ClampMin="0", ClampMax="1"))
	float EdgeStrength{ 1.f };

	/** Native damage. Leave at zero when dealing damage via Gameplay Effects. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Area", meta=(ClampMin="0"))
	float DamagePerPulse{};

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Area")
	bool bNativeVisual{ true };

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Area")
	FLinearColor Color{ 1.f, 0.18f, 0.02f, 0.8f };

	[[nodiscard]] UE_API bool IsValid() const;
};

USTRUCT()
struct FProjectileAreaConfigSharedFragment : public FMassConstSharedFragment
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category="Projectile|Area")
	FProjectileAreaSettings Settings;

	/** Optional visual or gameplay subclass. Empty uses the built-in area. */
	UPROPERTY(EditAnywhere, Category="Projectile|Area")
	TSubclassOf<AProjectileAreaEffect> AreaClass;

	UPROPERTY(EditAnywhere, Category="Projectile|Area")
	bool bOnTerminalImpact{ true };

	UPROPERTY(EditAnywhere, Category="Projectile|Area")
	bool bOnDetonation{ true };

	UPROPERTY(EditAnywhere, Category="Projectile|Area")
	bool bOnExpiry{};
};

/** Optional persistent area left by a projectile. Only the server spawns a zone. */
UCLASS(MinimalAPI, meta=(DisplayName="Projectile Area Effect"))
class UProjectileAreaEffectTrait : public UMassEntityTraitBase
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, Category="Projectile|Area")
	FProjectileAreaConfigSharedFragment AreaConfig;

	UE_API virtual void BuildTemplate(FMassEntityTemplateBuildContext& BuildContext, const UWorld& World) const override;
};

#undef UE_API
