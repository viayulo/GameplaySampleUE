#pragma once

#include "Components/ActorComponent.h"
#include "Containers/Array.h"
#include "CoreTypes.h"
#include "Math/Quat.h"
#include "Math/Rotator.h"
#include "Math/Vector.h"
#include "UObject/NameTypes.h"
#include "UObject/ObjectPtr.h"
#include "ProjectileLagCompensatedComponent.generated.h"

class UPhysicsAsset;
class UPrimitiveComponent;
class USceneComponent;

/**
 * Primitive shape type for an authored or PhysicsAsset-generated lag-compensation hitbox.
 */
UENUM(BlueprintType)
enum class EProjectileHitboxShape : uint8
{
	Capsule,
	Sphere,
	Box
};

/**
 * Single bone-bound analytic hitbox definition evaluated on the server against rewound actor history.
 */
USTRUCT(BlueprintType)
struct GAMEPLAYMASSPROJECTILE_API FProjectileHitboxDesc
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Projectile|LagComp")
	EProjectileHitboxShape Shape{EProjectileHitboxShape::Capsule};

	/** Bone or socket name on the target mesh component (NAME_None uses the component transform). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Projectile|LagComp")
	FName BoneName{NAME_None};

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Projectile|LagComp")
	FVector LocalOffset{FVector::ZeroVector};

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Projectile|LagComp")
	FRotator LocalRotation{FRotator::ZeroRotator};

	/** Radius in cm (used by Sphere and Capsule). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Projectile|LagComp", meta=(ClampMin="0.1", Units="cm"))
	float Radius{15.0f};

	/** Capsule axis half-length in cm excluding end cap radii (used by Capsule). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Projectile|LagComp", meta=(ClampMin="0.0", Units="cm"))
	float HalfLength{30.0f};

	/** Oriented box half-extents in cm along local X/Y/Z axes (used by Box). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Projectile|LagComp", meta=(Units="cm"))
	FVector HalfExtents{FVector(15.0, 15.0, 30.0)};
};

/**
 * Opt-in server-side lag-compensation component recording a circular history of bone/socket hitbox poses.
 * Auto-populates Sphere/Capsule/Box hitboxes from the owner's UPhysicsAsset when Hitboxes is empty.
 */
UCLASS(ClassGroup=(Projectile), meta=(BlueprintSpawnableComponent))
class GAMEPLAYMASSPROJECTILE_API UProjectileLagCompensatedComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UProjectileLagCompensatedComponent();

	//~UActorComponent interface
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	//~End of UActorComponent interface

	/** Authored or auto-generated hitbox list tracked by server lag compensation. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Projectile|LagComp")
	TArray<FProjectileHitboxDesc> Hitboxes;

	/** Automatically populates Hitboxes from the owning skeletal mesh UPhysicsAsset on BeginPlay when empty. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Projectile|LagComp")
	bool bAutoPopulateFromPhysicsAsset{true};

	/** Rolling server time history duration retained in seconds. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Projectile|LagComp", meta=(ClampMin="0.05", ClampMax="2.0", Units="s"))
	float HistorySeconds{0.5f};

	/** Optional muzzle socket name sampled alongside actor origin for rewound shooter-origin validation. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Projectile|LagComp")
	FName MuzzleSocketName{NAME_None};

	/** Optional explicit scene component used for bone/socket sampling instead of auto-detecting SkeletalMeshComponent. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Projectile|LagComp")
	TObjectPtr<USceneComponent> TargetMeshOverride{nullptr};

	/**
	 * Populates Hitboxes from SphereElems, SphylElems, and BoxElems in PhysicsAsset (or owner's active PhysicsAsset).
	 * Clears any existing entries in Hitboxes before populating. Returns the number of hitboxes generated.
	 */
	UFUNCTION(BlueprintCallable, Category="Projectile|LagComp")
	int32 PopulateHitboxesFromPhysicsAsset(const UPhysicsAsset* PhysicsAsset = nullptr);

	/** Resolves the component whose bones/sockets supply transforms for Hitboxes and HitResult reporting. */
	[[nodiscard]] USceneComponent* ResolveTargetComponent() const;

	/** Resolves the primitive component reported on FHitResult (nullptr if target component is not a UPrimitiveComponent). */
	[[nodiscard]] UPrimitiveComponent* ResolveTargetPrimitiveComponent() const;
};
