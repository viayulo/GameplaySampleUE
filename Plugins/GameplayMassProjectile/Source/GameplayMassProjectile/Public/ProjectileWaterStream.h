#pragma once

#include "Containers/Array.h"
#include "CoreTypes.h"
#include "Engine/NetSerialization.h"
#include "Math/Vector.h"
#include "ProjectileBeam.h"
#include "StructUtils/InstancedStruct.h"
#include "UObject/ObjectPtr.h"
#include "ProjectileWaterStream.generated.h"

#define UE_API GAMEPLAYMASSPROJECTILE_API

class UProjectileWaterVisual;
class UProjectileWorldSubsystem;
struct FCollisionQueryParams;
struct FHitResult;

/** Bounded cosmetic snapshot, ordered from newest water to oldest. */
USTRUCT(BlueprintType)
struct FProjectileWaterPath
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category="Projectile|Water")
	TArray<FVector_NetQuantize10> Points;

	/** Bit i skips the line from Points[i-1] to Points[i] across a break in the jet. */
	UPROPERTY(BlueprintReadOnly, Category="Projectile|Water")
	int32 BreakBeforeMask{};

	/** Nozzle pressure, zero while the last water drains. */
	UPROPERTY(BlueprintReadOnly, Category="Projectile|Water")
	float Pressure{};

	UPROPERTY(BlueprintReadOnly, Category="Projectile|Water")
	bool bHasSplash{};

	UPROPERTY(BlueprintReadOnly, Category="Projectile|Water")
	FVector_NetQuantize10 SplashPosition{ FVector::ZeroVector };

	UPROPERTY(BlueprintReadOnly, Category="Projectile|Water")
	FVector_NetQuantizeNormal SplashNormal{ FVector::UpVector };
};

/** A sample carries its own velocity and optional paid impact payload for the duration of flight. */
USTRUCT()
struct FProjectileWaterSample
{
	GENERATED_BODY()

	FVector Position{ FVector::ZeroVector };
	FVector Velocity{ FVector::ZeroVector };
	double Birth{};
	double Age{};
	double Distance{};
	float LaunchSpeed{};
	float Pressure{};
	bool bPaid{};
	bool bFinished{};

	UPROPERTY()
	FInstancedStruct Payload;
};

/** Select as Beam Class on a launcher or equipment beam ability. One actor simulates the entire stream. */
UCLASS(MinimalAPI, Blueprintable, NotPlaceable, Transient)
class AProjectileWaterStream : public AProjectileBeam
{
	GENERATED_BODY()

public:
	UE_API AProjectileWaterStream();

	/** Pressure fraction in [0, 1]. Zero closes the nozzle. Water in flight retains its launch velocity. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="Projectile|Water")
	[[nodiscard]] UE_API bool SetWaterPressure(float NewPressure);

	UFUNCTION(BlueprintPure, Category="Projectile|Water")
	[[nodiscard]] FProjectileWaterPath GetWaterPath() const { return Path; }

	[[nodiscard]] UE_API virtual FProjectileBeamSegment GetBeamSegment() const override;
	[[nodiscard]] UE_API virtual bool CanEmitPulse() const override;
	UE_API virtual void Tick(float DeltaSeconds) override;
	UE_API virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

protected:
	/** Full pressure gives the configured initial speed. Speed scales with the square root of pressure. */
	UPROPERTY(EditDefaultsOnly, Category="Projectile|Water", meta=(ClampMin="0.01", ClampMax="1"))
	float Pressure{ 1.f };

	/** Optional impulse at full pressure for simulating bodies, once per paid contact. */
	UPROPERTY(EditDefaultsOnly, Category="Projectile|Water", meta=(ClampMin="0"))
	float ImpactImpulse{};

	UFUNCTION(BlueprintImplementableEvent, BlueprintCosmetic, Category="Projectile|Water")
	void WaterStreamUpdated(const FProjectileWaterPath& NewPath);

	virtual void UpdateWaterEffects(const FProjectileWaterPath& NewPath) {}

	[[nodiscard]] UE_API virtual bool SupportsConfig(const UMassEntityConfigAsset& Config, const UProjectileCoreTrait& Trait) const override;
	[[nodiscard]] UE_API virtual bool HasPendingFlow() const override;
	[[nodiscard]] UE_API virtual bool UpdateAim(const FVector& Origin, const FVector& Direction) override;
	[[nodiscard]] UE_API virtual bool EmitPulse(UProjectileWorldSubsystem& Projectiles, const FInstancedStruct& Payload) override;

private:
	UFUNCTION()
	void OnRep_Path();

	void AddSample(double Birth, const FVector& Position, const FVector& Velocity, const FInstancedStruct* Payment);
	void Advance(FProjectileWaterSample& Sample, double Now, double Gravity, const FCollisionQueryParams& Query, FHitResult& Hit);
	void PublishPath(double Now);

	UPROPERTY(Transient)
	TArray<FProjectileWaterSample> Samples;

	UPROPERTY(ReplicatedUsing=OnRep_Path)
	FProjectileWaterPath Path;

	UPROPERTY(Transient)
	TObjectPtr<UProjectileWaterVisual> WaterVisual;

	FVector Muzzle{ FVector::ZeroVector };
	FVector ExitVelocity{ FVector::ZeroVector };
	double FullSpeed{};
	double GravityScale{ 1.0 };
	double Drag{};
	double LastAimTime{ -1.0 };
	double NextSampleTime{};
	double SplashUntil{ -1.0 };
	bool bAdvancing{};
};

#undef UE_API
