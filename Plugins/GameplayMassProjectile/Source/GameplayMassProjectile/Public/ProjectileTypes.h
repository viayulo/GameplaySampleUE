#pragma once

#include "CoreTypes.h"
#include "Delegates/Delegate.h"
#include "Delegates/DelegateCombinations.h"
#include "Engine/HitResult.h"
#include "GameplayTagContainer.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "Mass/EntityHandle.h"
#include "Math/Vector.h"
#include "StructUtils/InstancedStruct.h"
#include "UObject/ObjectPtr.h"
#include "UObject/WeakObjectPtr.h"
#include "ProjectileTypes.generated.h"

class AActor;
class AProjectileBeam;
class UMassEntityConfigAsset;
class UObject;
class UProjectileLauncherComponent;
class USceneComponent;

/**
 * Classifies the lifecycle or collision outcome reported by a projectile event.
 */
UENUM(BlueprintType)
enum class EProjectileImpactType : uint8
{
	Penetrated,
	Ricocheted,
	Stuck,
	TerminalHit,
	Expired,
	Detached,
	/** Nonterminal contact at a continuous beam's damage cadence. Use Beam instead of Handle. */
	BeamPulse,
	/** An emitted water pulse reached its first blocker after ballistic travel. */
	WaterPulse,
	/** One visible target of a continuous cone spray. */
	SprayPulse
};

/**
 * Internal authority role assigned when spawning a projectile entity variant.
 */
enum class EProjectileSpawnRole : uint8
{
	Authoritative,
	Cosmetic,
	Predicted
};

/**
 * Policy applied when a sticky projectile detaches because its host became invalid or destroyed.
 */
UENUM(BlueprintType)
enum class EProjectileDetachPolicy : uint8
{
	Detonate,
	DestroySilently,
	FallWithInheritedVelocity
};

/**
 * Steering law used by guided projectiles.
 */
UENUM(BlueprintType)
enum class EProjectileGuidanceLaw : uint8
{
	PurePursuit,
	ProportionalNavigation
};

/**
 * Behavior when a guided projectile loses its target or seeker cone lock.
 */
UENUM(BlueprintType)
enum class EProjectileLockLossPolicy : uint8
{
	DropToNone,
	HoldLastLocation
};

/**
 * Runtime targeting mode for a guided projectile.
 */
UENUM(BlueprintType)
enum class EProjectileGuidanceMode : uint8
{
	None,
	WorldLocation,
	TargetComponent,
	SharedChannel
};

/**
 * Selects how a flying projectile body is rendered on clients and standalone worlds.
 */
UENUM(BlueprintType)
enum class EProjectileBodyMode : uint8
{
	None,
	NDCParticle,
	ISM
};

/**
 * Selects how an instanced static mesh projectile is oriented each frame.
 */
UENUM(BlueprintType)
enum class EProjectileOrientationMode : uint8
{
	Velocity,
	Fixed,
	RandomSpin
};

/**
 * Configures server-side lag compensation rewind behavior for networked projectiles.
 */
UENUM(BlueprintType)
enum class ELagCompMode : uint8
{
	None,
	CatchUpOnly,
	Decay,
	FullFlight
};

/**
 * RPC command discriminator for replicated client-to-server projectile commands.
 */
UENUM(BlueprintType)
enum class EProjectileNetCommandType : uint8
{
	Detonate,
	DetonateGroup,
	SetGuidanceTarget,
	Destroy
};

/**
 * Opaque runtime handle identifying a launched projectile across Mass and networking layers.
 */
USTRUCT(BlueprintType)
struct [[nodiscard("Check IsValid() before relying on a launch or lookup.")]] GAMEPLAYMASSPROJECTILE_API FProjectileHandle
{
	GENERATED_BODY()

	FMassEntityHandle Entity{};
	uint32 NetworkId{0};
	uint32 PredictionId{0};

	[[nodiscard]] bool IsValid() const
	{
		return Entity.IsSet();
	}

	[[nodiscard]] bool operator==(const FProjectileHandle& Other) const
	{
		return Entity == Other.Entity && NetworkId == Other.NetworkId && PredictionId == Other.PredictionId;
	}

	[[nodiscard]] bool operator!=(const FProjectileHandle& Other) const
	{
		return !(*this == Other);
	}

	[[nodiscard]] FString ToString() const;
};

/**
 * Blueprint accessor library for opaque FProjectileHandle values.
 */
UCLASS()
class GAMEPLAYMASSPROJECTILE_API UProjectileHandleBlueprintLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/** Returns true if the handle references a set projectile entity. */
	UFUNCTION(BlueprintPure, Category="Projectile|Handle")
	[[nodiscard]] static bool IsValid(const FProjectileHandle& Handle);

	/** Returns true if both handles refer to the same projectile entity and IDs. */
	UFUNCTION(BlueprintPure, Category="Projectile|Handle", meta=(DisplayName="Equal (ProjectileHandle)", CompactNodeTitle="=="))
	[[nodiscard]] static bool Equal_ProjectileHandle(const FProjectileHandle& A, const FProjectileHandle& B);

	/** Formats the projectile handle for logging and debugging. */
	UFUNCTION(BlueprintPure, Category="Projectile|Handle", meta=(DisplayName="ToString (ProjectileHandle)", CompactNodeTitle="->", BlueprintAutocast))
	[[nodiscard]] static FString Conv_ProjectileHandleToString(const FProjectileHandle& Handle);
};

// CONTRACT: A bound token identifies one paid shot. Zero IDs are reserved for unbound launches.
struct [[nodiscard]] FProjectileLaunchToken
{
	static constexpr uint8 MaxSupportedPelletsPerShot{ 64 };
	uint32 IssuerId{ 0 };
	uint32 ActivationId{ 0 };
	uint16 AttemptIndex{ 0 };
	uint8 PelletCount{ 1 };

	[[nodiscard]] bool IsBound() const { return IssuerId != 0; }
	[[nodiscard]] bool IsValid() const
	{
		return IsBound() && ActivationId && AttemptIndex && PelletCount && PelletCount <= MaxSupportedPelletsPerShot;
	}
	[[nodiscard]] bool operator==(const FProjectileLaunchToken&) const = default;

	[[nodiscard]] static constexpr bool IsValidBlock(uint32 First, uint8 Count)
	{
		return Count && Count <= MaxSupportedPelletsPerShot && First != 0 && First <= MAX_uint32 - (Count - 1u);
	}
};

/**
 * Parameters passed to UProjectileWorldSubsystem::LaunchProjectile to stage a new projectile.
 */
USTRUCT(BlueprintType)
struct GAMEPLAYMASSPROJECTILE_API FProjectileLaunchRequest
{
	GENERATED_BODY()

	FProjectileLaunchToken Token;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Projectile")
	TObjectPtr<UMassEntityConfigAsset> Config{nullptr};

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Projectile")
	FVector Origin{FVector::ZeroVector};

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Projectile")
	FVector Direction{FVector::ForwardVector};

	/** Launch speed override in cm/s. Values <= 0 use the config asset's InitialSpeed. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Projectile", meta=(ClampMin="0.0", Units="cm/s"))
	float SpeedOverride{0.0f};

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Projectile")
	TWeakObjectPtr<AActor> Instigator;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Projectile")
	TWeakObjectPtr<UObject> SourceObject;

	/** Optional replicated identity for effect contexts. Local listeners and target filters use SourceObject. */
	TWeakObjectPtr<UObject> NetworkSourceObject;
	[[nodiscard]] UObject* GetNetworkSourceObject() const
	{
		return NetworkSourceObject.IsExplicitlyNull() ? SourceObject.Get() : NetworkSourceObject.Get();
	}

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Projectile")
	TWeakObjectPtr<UProjectileLauncherComponent> Launcher;

	UPROPERTY(EditAnywhere, Category="Projectile")
	TArray<TWeakObjectPtr<AActor>> ActorsToIgnore;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Projectile")
	FInstancedStruct CustomPayload;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Projectile")
	FGameplayTag GroupTag;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Projectile|Guidance")
	EProjectileGuidanceMode InitialGuidanceMode{EProjectileGuidanceMode::None};

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Projectile|Guidance")
	TWeakObjectPtr<USceneComponent> GuidanceTargetComponent;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Projectile|Guidance")
	FName GuidanceTargetSocket{NAME_None};

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Projectile|Guidance")
	FVector GuidanceTargetLocation{FVector::ZeroVector};

	/** Optional shared guidance channel ID (index + generation) when InitialGuidanceMode == SharedChannel. */
	uint32 GuidanceChannelId{0};

	/** Deterministic spread seed populated by launcher or net layer. */
	uint32 SpreadSeed{0};
};

/**
 * Native zero-copy projectile impact or lifecycle event dispatched on the game thread.
 * CustomPayload is valid only for the duration of the dispatch callback.
 */
struct GAMEPLAYMASSPROJECTILE_API FProjectileImpactEvent
{
	EProjectileImpactType ImpactType{EProjectileImpactType::TerminalHit};
	FProjectileHandle Handle{};
	FHitResult Hit{};
	FVector ImpactVelocity{FVector::ZeroVector};
	float DistanceTraveled{0.0f};
	float SpeedRatio{1.0f};
	uint8 PenetrationCount{0};
	uint8 BounceCount{0};
	bool bAuthoritative{true};
	bool bPredicted{false};
	bool bFromHitbox{false};
	TWeakObjectPtr<AActor> Instigator;
	TWeakObjectPtr<UObject> SourceObject;

	/** Optional replicated identity for effect contexts. Local listeners and target filters use SourceObject. */
	TWeakObjectPtr<UObject> NetworkSourceObject;
	[[nodiscard]] UObject* GetNetworkSourceObject() const
	{
		return NetworkSourceObject.IsExplicitlyNull() ? SourceObject.Get() : NetworkSourceObject.Get();
	}
	const FInstancedStruct* CustomPayload{nullptr};

	TWeakObjectPtr<AProjectileBeam> Beam;
	/** Kept separately in case a source listener stops the beam before batch dispatch. */
	TWeakObjectPtr<UMassEntityConfigAsset> BeamConfig;
	float WaterPressure{};
	float SprayStrength{ 1.f };
};

/**
 * Blueprint-friendly copy of FProjectileImpactEvent with by-value CustomPayload.
 */
USTRUCT(BlueprintType)
struct GAMEPLAYMASSPROJECTILE_API FProjectileImpactEventBP
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category="Projectile")
	EProjectileImpactType ImpactType{EProjectileImpactType::TerminalHit};

	UPROPERTY(BlueprintReadOnly, Category="Projectile")
	FProjectileHandle Handle{};

	/** Set for beams, water and sprays. Continuous streams do not reserve a flying Mass entity. */
	UPROPERTY(BlueprintReadOnly, Category="Projectile")
	TWeakObjectPtr<AProjectileBeam> Beam;

	/** Normalized nozzle pressure when the water was emitted. */
	UPROPERTY(BlueprintReadOnly, Category="Projectile")
	float WaterPressure{};

	/** Multiplier at the point of contact after spray distance falloff. */
	UPROPERTY(BlueprintReadOnly, Category="Projectile")
	float SprayStrength{ 1.f };

	UPROPERTY(BlueprintReadOnly, Category="Projectile")
	FHitResult Hit{};

	UPROPERTY(BlueprintReadOnly, Category="Projectile")
	FVector ImpactVelocity{FVector::ZeroVector};

	UPROPERTY(BlueprintReadOnly, Category="Projectile")
	float DistanceTraveled{0.0f};

	UPROPERTY(BlueprintReadOnly, Category="Projectile")
	float SpeedRatio{1.0f};

	UPROPERTY(BlueprintReadOnly, Category="Projectile")
	uint8 PenetrationCount{0};

	UPROPERTY(BlueprintReadOnly, Category="Projectile")
	uint8 BounceCount{0};

	UPROPERTY(BlueprintReadOnly, Category="Projectile")
	bool bAuthoritative{true};

	UPROPERTY(BlueprintReadOnly, Category="Projectile")
	bool bPredicted{false};

	UPROPERTY(BlueprintReadOnly, Category="Projectile")
	bool bFromHitbox{false};

	UPROPERTY(BlueprintReadOnly, Category="Projectile")
	TWeakObjectPtr<AActor> Instigator;

	UPROPERTY(BlueprintReadOnly, Category="Projectile")
	TWeakObjectPtr<UObject> SourceObject;

	UPROPERTY(BlueprintReadOnly, Category="Projectile")
	FInstancedStruct CustomPayload;

	[[nodiscard]] static FProjectileImpactEventBP FromNative(const FProjectileImpactEvent& NativeEvent);
};

/**
 * Single actor hit entry inside an FProjectileDetonationEvent.
 */
USTRUCT(BlueprintType)
struct GAMEPLAYMASSPROJECTILE_API FProjectileDetonationTarget
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category="Projectile")
	FHitResult Hit{};

	UPROPERTY(BlueprintReadOnly, Category="Projectile")
	float ClosestPointDistance{0.0f};
};

/**
 * Native zero-copy projectile radial detonation event dispatched on the game thread.
 * CustomPayload is valid only for the duration of the dispatch callback.
 */
struct GAMEPLAYMASSPROJECTILE_API FProjectileDetonationEvent
{
	FProjectileHandle Handle{};
	FVector Origin{FVector::ZeroVector};
	float Radius{0.0f};
	TArray<FProjectileDetonationTarget> Targets;
	bool bAuthoritative{true};
	bool bPredicted{false};
	TWeakObjectPtr<AActor> Instigator;
	TWeakObjectPtr<UObject> SourceObject;

	/** Optional replicated identity for effect contexts. Local listeners and target filters use SourceObject. */
	TWeakObjectPtr<UObject> NetworkSourceObject;
	[[nodiscard]] UObject* GetNetworkSourceObject() const
	{
		return NetworkSourceObject.IsExplicitlyNull() ? SourceObject.Get() : NetworkSourceObject.Get();
	}
	const FInstancedStruct* CustomPayload{nullptr};
};

/**
 * Blueprint-friendly copy of FProjectileDetonationEvent with by-value CustomPayload.
 */
USTRUCT(BlueprintType)
struct GAMEPLAYMASSPROJECTILE_API FProjectileDetonationEventBP
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category="Projectile")
	FProjectileHandle Handle{};

	UPROPERTY(BlueprintReadOnly, Category="Projectile")
	FVector Origin{FVector::ZeroVector};

	UPROPERTY(BlueprintReadOnly, Category="Projectile")
	float Radius{0.0f};

	UPROPERTY(BlueprintReadOnly, Category="Projectile")
	TArray<FProjectileDetonationTarget> Targets;

	UPROPERTY(BlueprintReadOnly, Category="Projectile")
	bool bAuthoritative{true};

	UPROPERTY(BlueprintReadOnly, Category="Projectile")
	bool bPredicted{false};

	UPROPERTY(BlueprintReadOnly, Category="Projectile")
	TWeakObjectPtr<AActor> Instigator;

	UPROPERTY(BlueprintReadOnly, Category="Projectile")
	TWeakObjectPtr<UObject> SourceObject;

	UPROPERTY(BlueprintReadOnly, Category="Projectile")
	FInstancedStruct CustomPayload;

	[[nodiscard]] static FProjectileDetonationEventBP FromNative(const FProjectileDetonationEvent& NativeEvent);
};

DECLARE_MULTICAST_DELEGATE_OneParam(FOnProjectileImpactNative, const FProjectileImpactEvent& /*Event*/);
DECLARE_MULTICAST_DELEGATE_OneParam(FOnProjectileImpactsBatchNative, TConstArrayView<FProjectileImpactEvent> /*Events*/);
DECLARE_MULTICAST_DELEGATE_OneParam(FOnProjectileDetonationNative, const FProjectileDetonationEvent& /*Event*/);
DECLARE_MULTICAST_DELEGATE_OneParam(FOnProjectileDetonationsBatchNative, TConstArrayView<FProjectileDetonationEvent> /*Events*/);
DECLARE_MULTICAST_DELEGATE_OneParam(FOnProjectileEntitiesDestroyedNative, TConstArrayView<FMassEntityHandle> /*DestroyedEntities*/);
DECLARE_MULTICAST_DELEGATE_OneParam(FOnPredictionRejectedNative, const FProjectileHandle& /*Handle*/);

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnAnyProjectileImpactBP, const FProjectileImpactEventBP&, Event);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnAnyProjectileDetonationBP, const FProjectileDetonationEventBP&, Event);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnPredictionRejectedBP, const FProjectileHandle&, Handle);
