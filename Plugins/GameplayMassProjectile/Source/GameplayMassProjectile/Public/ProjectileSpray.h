#pragma once

#include "Containers/Array.h"
#include "Containers/Map.h"
#include "CoreTypes.h"
#include "Engine/NetSerialization.h"
#include "Math/Vector.h"
#include "ProjectileBeam.h"
#include "UObject/ObjectPtr.h"
#include "UObject/WeakObjectPtr.h"
#include "ProjectileSpray.generated.h"

#define UE_API GAMEPLAYMASSPROJECTILE_API

class UProjectileSprayVisual;
class UProjectileWorldSubsystem;
struct FInstancedStruct;

/** Cosmetic cone with compact, independently clipped rays. Gameplay queries use the full cone. */
USTRUCT(BlueprintType)
struct FProjectileSprayCone
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category="Projectile|Spray")
	FVector_NetQuantize10 Origin{ FVector::ZeroVector };

	UPROPERTY(BlueprintReadOnly, Category="Projectile|Spray")
	FVector_NetQuantizeNormal Direction{ FVector::ForwardVector };

	UPROPERTY(BlueprintReadOnly, Category="Projectile|Spray")
	float Range{};

	UPROPERTY(BlueprintReadOnly, Category="Projectile|Spray")
	float HalfAngleDeg{};

	/** Fraction of each visual ray in bytes. 255 is unobstructed. */
	UPROPERTY()
	TArray<uint8> Reach;
};

/** A continuous, expanding spray. Each committed pulse affects each visible actor at most once. */
UCLASS(MinimalAPI, Blueprintable, NotPlaceable, Transient)
class AProjectileSpray : public AProjectileBeam
{
	GENERATED_BODY()

public:
	UE_API AProjectileSpray();

	/** Axial reach, also capped by Projectile Core's Max Range. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Projectile|Spray", meta=(ClampMin="1", Units="cm"))
	float SprayRange{ 800.f };

	/** Angle from the forward axis to the edge of the spray. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Projectile|Spray", meta=(ClampMin="1", ClampMax="75", Units="deg"))
	float HalfAngleDeg{ 20.f };

	/** Strength fades linearly from 1 at the nozzle to this value at maximum depth. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Projectile|Spray", meta=(ClampMin="0", ClampMax="1"))
	float EndStrength{ 1.f };

	/** Minimum game seconds between contacts per actor during this spray. Zero allows every pulse. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Projectile|Spray", meta=(ClampMin="0", Units="s"))
	float TargetInterval{};

	UFUNCTION(BlueprintPure, Category="Projectile|Spray")
	[[nodiscard]] FProjectileSprayCone GetSprayCone() const { return Cone; }

	/** World-space endpoints for the center ray, six inner rays and twelve outer rays. */
	UFUNCTION(BlueprintPure, Category="Projectile|Spray")
	[[nodiscard]] UE_API TArray<FVector> GetSprayTips() const;

	[[nodiscard]] UE_API virtual FProjectileBeamSegment GetBeamSegment() const override;
	[[nodiscard]] virtual bool CanEmitPulse() const override { return IsEmitting() && !bDispatching; }
	UE_API virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

protected:
	UFUNCTION(BlueprintImplementableEvent, BlueprintCosmetic, Category="Projectile|Spray")
	void SprayUpdated(const FProjectileSprayCone& NewCone, const TArray<FVector>& Tips);

	virtual void UpdateSprayEffects(const FProjectileSprayCone& NewCone, const TArray<FVector>& Tips) {}

	[[nodiscard]] UE_API virtual bool SupportsConfig(const UMassEntityConfigAsset& Config, const UProjectileCoreTrait& Trait) const override;
	[[nodiscard]] UE_API virtual bool UpdateAim(const FVector& Origin, const FVector& Direction) override;
	[[nodiscard]] UE_API virtual bool EmitPulse(UProjectileWorldSubsystem& Projectiles, const FInstancedStruct& Payload) override;

private:
	UFUNCTION()
	void OnRep_Cone();

	UPROPERTY(ReplicatedUsing=OnRep_Cone)
	FProjectileSprayCone Cone;

	UPROPERTY(Transient)
	TObjectPtr<UProjectileSprayVisual> SprayVisual;

	TMap<TWeakObjectPtr<AActor>, double> NextContact;
	double NextVisualTrace{};
	bool bDispatching{};
};

#undef UE_API
