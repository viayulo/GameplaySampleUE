#pragma once

#include "Containers/Array.h"
#include "Containers/Map.h"
#include "CoreTypes.h"
#include "Delegates/Delegate.h"
#include "Delegates/DelegateCombinations.h"
#include "Engine/EngineTypes.h"
#include "Engine/HitResult.h"
#include "GameFramework/Actor.h"
#include "Mass/EntityHandle.h"
#include "Math/Vector.h"
#include "ProjectileAreaEffectTrait.h"
#include "ProjectileTypes.h"
#include "UObject/ObjectPtr.h"
#include "UObject/WeakObjectPtr.h"
#include "ProjectileAreaEffect.generated.h"

#define UE_API GAMEPLAYMASSPROJECTILE_API

class FLifetimeProperty;
class UProjectileAreaVisual;
class UWorld;

UENUM(BlueprintType)
enum class EProjectileAreaPhase : uint8
{
	Enter,
	Pulse,
	Exit
};

USTRUCT(BlueprintType)
struct FProjectileAreaContact
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category="Projectile|Area")
	FHitResult Hit;

	UPROPERTY(BlueprintReadOnly, Category="Projectile|Area")
	float Strength{ 1.f };
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnProjectileAreaContact, EProjectileAreaPhase, Phase, const FProjectileAreaContact&, Contact);
DECLARE_MULTICAST_DELEGATE_TwoParams(FOnProjectileAreaScan, const TArray<FProjectileAreaContact>&, bool /*bPulse*/);

/** A stationary server-owned zone. Its lifetime is independent of the projectile and weapon. */
UCLASS(MinimalAPI, Blueprintable, Transient, NotPlaceable)
class AProjectileAreaEffect : public AActor
{
	GENERATED_BODY()

public:
	UE_API AProjectileAreaEffect();

	/** Entity is used only during creation, before the originating projectile is retired. */
	[[nodiscard]] UE_API static AProjectileAreaEffect* Create(UWorld& World, const FProjectileLaunchRequest& Request,
		const FProjectileAreaConfigSharedFragment& Config, FMassEntityHandle Entity = {});

	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="Projectile|Area")
	UE_API void StopArea();

	UFUNCTION(BlueprintPure, Category="Projectile|Area")
	[[nodiscard]] FVector GetAreaExtent() const { return Extent; }

	UFUNCTION(BlueprintPure, Category="Projectile|Area")
	[[nodiscard]] bool IsAreaActive() const { return bActive; }

	[[nodiscard]] const FProjectileLaunchRequest& GetAreaSource() const { return Source; }

	UPROPERTY(Replicated, BlueprintReadOnly, Category="Projectile|Area")
	FProjectileAreaSettings Settings;

	/** Server only. Exit also fires when this zone expires. */
	UPROPERTY(BlueprintAssignable, Category="Projectile|Area")
	FOnProjectileAreaContact OnAreaContact;

	/** Server only. Each snapshot contains one contact per eligible actor, nearest first. */
	FOnProjectileAreaScan OnAreaScan;

	UE_API virtual void Tick(float DeltaSeconds) override;
	UE_API virtual void EndPlay(const EEndPlayReason::Type Reason) override;
	UE_API virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

protected:
	UFUNCTION(BlueprintImplementableEvent, BlueprintCosmetic, Category="Projectile|Area")
	void AreaUpdated(FVector Center, FVector HalfExtent, float LifeFraction);

	virtual void UpdateAreaEffects(const FVector& Center, const FVector& HalfExtent, float LifeFraction) {}

private:
	void Scan(bool bPulse);
	void LeaveAll();

	UPROPERTY(Transient)
	FProjectileLaunchRequest Source;

	UPROPERTY(Replicated)
	double StartsAt{ -1.0 };

	UPROPERTY(Transient)
	TObjectPtr<UProjectileAreaVisual> Visual;

	TMap<TWeakObjectPtr<AActor>, FProjectileAreaContact> Occupants;
	FVector Extent{ FVector::ZeroVector };
	double NextScan{};
	double NextPulse{};
	bool bActive{};
	bool bStopping{};
};

#undef UE_API
