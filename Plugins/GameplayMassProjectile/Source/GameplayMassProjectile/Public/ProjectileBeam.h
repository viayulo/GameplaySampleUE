#pragma once

#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "CoreTypes.h"
#include "Delegates/Delegate.h"
#include "Delegates/DelegateCombinations.h"
#include "Engine/HitResult.h"
#include "Engine/NetSerialization.h"
#include "GameFramework/Actor.h"
#include "Math/Color.h"
#include "Math/Vector.h"
#include "ProjectileTypes.h"
#include "Templates/SubclassOf.h"
#include "UObject/ObjectPtr.h"
#include "ProjectileBeam.generated.h"

#define UE_API GAMEPLAYMASSPROJECTILE_API

class UMassEntityConfigAsset;
class UProjectileBeamVisual;
class UProjectileCoreTrait;
class UProjectileWorldSubsystem;
class FLifetimeProperty;
struct FCollisionQueryParams;
struct FInstancedStruct;

/** A live server-side aim source. Return false to end the beam. */
DECLARE_DELEGATE_RetVal_TwoParams(bool, FProjectileBeamAim, FVector& /* Origin */, FVector& /* Direction */);

USTRUCT(BlueprintType)
struct FProjectileBeamSegment
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category="Projectile|Beam")
	FVector_NetQuantize10 Start{ FVector::ZeroVector };

	UPROPERTY(BlueprintReadOnly, Category="Projectile|Beam")
	FVector_NetQuantize10 End{ FVector::ZeroVector };

	UPROPERTY(BlueprintReadOnly, Category="Projectile|Beam")
	bool bBlockingHit{ false };
};

/** Shared aim, cadence, and impact routing for a held laser, water stream or cone spray. */
UCLASS(MinimalAPI, Blueprintable, NotPlaceable, Transient)
class AProjectileBeam : public AActor
{
	GENERATED_BODY()

public:
	UE_API AProjectileBeam();

	[[nodiscard]] UE_API static bool IsValidConfig(const UMassEntityConfigAsset* Config, TSubclassOf<AProjectileBeam> BeamClass = nullptr);

	/** Store the result before the first FirePulse so an impact listener can stop it synchronously.
	 *  A zero interval leaves all pulses to the caller (e.g. a paid equipment trigger). */
	[[nodiscard]] UE_API static AProjectileBeam* Create(const FProjectileLaunchRequest& Request,
		TSubclassOf<AProjectileBeam> BeamClass, float PulseInterval, FProjectileBeamAim Aim);

	/** A miss still consumes the pulse. No damage is banked for a future hit. */
	[[nodiscard]] UE_API bool FirePulse(const FVector& Origin, const FVector& Direction, const FInstancedStruct& Payload);

	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="Projectile|Beam")
	UE_API void StopBeam();

	UFUNCTION(BlueprintPure, Category="Projectile|Beam")
	[[nodiscard]] virtual FProjectileBeamSegment GetBeamSegment() const { return Segment; }

	/** Server-side emission state. Stopped water can still be in flight. */
	[[nodiscard]] bool IsEmitting() const { return bEmitting; }
	[[nodiscard]] virtual bool CanEmitPulse() const { return bEmitting; }

	[[nodiscard]] bool MatchesSource(const UObject* Object, const UMassEntityConfigAsset* Config) const
	{
		return Source.SourceObject.Get() == Object && Source.Config.Get() == Config;
	}

	UE_API virtual void Tick(float DeltaSeconds) override;
	UE_API virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

protected:
	[[nodiscard]] virtual bool SupportsConfig(const UMassEntityConfigAsset& Config, const UProjectileCoreTrait& Trait) const { return true; }
	[[nodiscard]] virtual bool HasPendingFlow() const { return false; }
	[[nodiscard]] UE_API virtual bool UpdateAim(const FVector& Origin, const FVector& Direction);
	[[nodiscard]] UE_API virtual bool EmitPulse(UProjectileWorldSubsystem& Projectiles, const FInstancedStruct& Payload);
	UE_API void DispatchContact(UProjectileWorldSubsystem& Projectiles, FProjectileImpactEvent& Event, const FInstancedStruct& Payload);
	UE_API void DispatchContacts(UProjectileWorldSubsystem& Projectiles, TArrayView<FProjectileImpactEvent> Events,
		const FInstancedStruct& Payload);
	[[nodiscard]] UE_API FCollisionQueryParams MakeTraceQuery() const;
	[[nodiscard]] UE_API bool TracePath(FHitResult& Hit, const FVector& Start, const FVector& End, const FCollisionQueryParams& Query) const;

	UPROPERTY(Transient)
	FProjectileLaunchRequest Source;

	UPROPERTY(Transient)
	TObjectPtr<const UProjectileCoreTrait> Core;

	/** Set to zero when supplying a custom visual in Beam Updated. */
	UPROPERTY(EditDefaultsOnly, Category="Projectile|Beam", meta=(ClampMin="0", Units="cm"))
	float BeamWidth{ 2.0f };

	UPROPERTY(EditDefaultsOnly, Category="Projectile|Beam")
	FLinearColor BeamColor{ 1.f, 0.035f, 0.012f, 1.f };

	/** Optional native point damage for non-GAS games. Leave at zero when using projectile effects. */
	UPROPERTY(EditDefaultsOnly, Category="Projectile|Beam", meta=(ClampMin="0"))
	float PointDamagePerPulse{ 0.f };

	/** Cosmetic hook for an optional looping effect. Called locally and on replicated updates. */
	UFUNCTION(BlueprintImplementableEvent, BlueprintCosmetic, Category="Projectile|Beam")
	void BeamUpdated(const FProjectileBeamSegment& NewSegment);

private:
	UFUNCTION()
	void OnRep_Segment();

	UPROPERTY(ReplicatedUsing=OnRep_Segment)
	FProjectileBeamSegment Segment;

	UPROPERTY(Transient)
	TObjectPtr<UProjectileBeamVisual> Visual;

	FProjectileBeamAim ResolveAim;
	bool bEmitting{};
	FHitResult Contact;
	double Interval{};
	double NextPulseTime{};
};

#undef UE_API
