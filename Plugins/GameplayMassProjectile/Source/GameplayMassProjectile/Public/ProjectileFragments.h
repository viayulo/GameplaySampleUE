#pragma once

#include "Chaos/ChaosEngineInterface.h"
#include "CoreTypes.h"
#include "Engine/EngineTypes.h"
#include "Mass/EntityElementTypes.h"
#include "Math/Quat.h"
#include "Math/Vector.h"
#include "ProjectileTypes.h"
#include "UObject/NameTypes.h"
#include "UObject/WeakObjectPtr.h"
#include <type_traits>
#include "ProjectileFragments.generated.h"

class AActor;
class USceneComponent;

/**
 * Immutable shared configuration for core projectile flight, tracing, and lifetime bounds.
 */
USTRUCT()
struct GAMEPLAYMASSPROJECTILE_API FProjectileCoreConfigSharedFragment : public FMassConstSharedFragment
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category="Projectile|Core", meta=(ClampMin="1.0", Units="cm/s"))
	float InitialSpeed{3000.0f};

	UPROPERTY(EditAnywhere, Category="Projectile|Core", meta=(ClampMin="0.01", Units="s"))
	float MaxLifetime{5.0f};

	UPROPERTY(EditAnywhere, Category="Projectile|Core", meta=(ClampMin="1.0", Units="cm"))
	float MaxRange{50000.0f};

	/** Sphere sweep radius in cm. Zero uses a line trace. */
	UPROPERTY(EditAnywhere, Category="Projectile|Core", meta=(ClampMin="0.0", Units="cm"))
	float TraceRadius{0.0f};

	UPROPERTY(EditAnywhere, Category="Projectile|Core")
	TEnumAsByte<ECollisionChannel> TraceChannel{ECC_Visibility};

	UPROPERTY(EditAnywhere, Category="Projectile|Core", meta=(ClampMin="1", ClampMax="16"))
	int32 MaxResolveIterationsPerFrame{2};

	UPROPERTY(EditAnywhere, Category="Projectile|Core", meta=(ClampMin="0.0", Units="cm"))
	float SkinOffsetCm{1.0f};
};

/**
 * Immutable shared configuration for projectile gravity and quadratic aerodynamic drag.
 */
USTRUCT()
struct GAMEPLAYMASSPROJECTILE_API FProjectileBallisticsConfigSharedFragment : public FMassConstSharedFragment
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category="Projectile|Ballistics")
	float GravityScale{1.0f};

	/** Quadratic drag coefficient k in 1/cm (a = -k * |v| * v). */
	UPROPERTY(EditAnywhere, Category="Projectile|Ballistics", meta=(ClampMin="0.0"))
	float DragCoefficient{0.0f};
};

/**
 * Baked per-surface ricochet parameters stored inside FProjectileRicochetConfigSharedFragment.
 */
USTRUCT()
struct GAMEPLAYMASSPROJECTILE_API FProjectileRicochetSurfaceParams
{
	GENERATED_BODY()

	UPROPERTY()
	float MaxGrazingAngleDeg{30.0f};

	UPROPERTY()
	float SpeedRetention{0.8f};

	UPROPERTY()
	float RicochetChance{1.0f};

	UPROPERTY()
	float DirectionSpreadHalfAngleDeg{0.0f};
};

/**
 * Immutable shared configuration for surface ricochet behavior with a baked per-surface parameter table.
 */
USTRUCT()
struct GAMEPLAYMASSPROJECTILE_API FProjectileRicochetConfigSharedFragment : public FMassConstSharedFragment
{
	GENERATED_BODY()

	static constexpr int32 NumSurfaceTypes = 63;

	FProjectileRicochetConfigSharedFragment();

	UPROPERTY(EditAnywhere, Category="Projectile|Ricochet", meta=(ClampMin="0"))
	uint8 MaxBounces{1};

	/** Maximum angle in degrees between incoming velocity and the surface plane to allow ricochet. */
	UPROPERTY(EditAnywhere, Category="Projectile|Ricochet", meta=(ClampMin="0.0", ClampMax="90.0", Units="deg"))
	float MaxGrazingAngleDeg{30.0f};

	UPROPERTY(EditAnywhere, Category="Projectile|Ricochet", meta=(ClampMin="0.0", ClampMax="1.0"))
	float SpeedRetention{0.8f};

	UPROPERTY(EditAnywhere, Category="Projectile|Ricochet")
	bool bAllowRicochetOffHitboxes{false};

	/** Probability in [0, 1] that an eligible grazing-angle impact ricochets instead of falling through. */
	UPROPERTY(EditAnywhere, Category="Projectile|Ricochet", meta=(ClampMin="0.0", ClampMax="1.0"))
	float RicochetChance{1.0f};

	/** Maximum random angular deviation (cone half-angle in degrees) around the reflected direction to simulate uneven surfaces. Zero disables variation. */
	UPROPERTY(EditAnywhere, Category="Projectile|Ricochet", meta=(ClampMin="0.0", ClampMax="90.0", Units="deg"))
	float DirectionSpreadHalfAngleDeg{0.0f};

	/** Effective per-surface ricochet parameters indexed by EPhysicalSurface, baked from base defaults and trait overrides at template build time. */
	UPROPERTY()
	FProjectileRicochetSurfaceParams SurfaceParams[63];
};

static_assert(SurfaceType_Max == FProjectileRicochetConfigSharedFragment::NumSurfaceTypes, "SurfaceType_Max mismatch with SurfaceParams array size.");
static_assert(std::is_trivially_copyable_v<FProjectileRicochetSurfaceParams>, "FProjectileRicochetSurfaceParams must be trivially copyable.");

/**
 * Immutable shared configuration for surface penetration with a baked flat resistance table.
 */
USTRUCT()
struct GAMEPLAYMASSPROJECTILE_API FProjectilePenetrationConfigSharedFragment : public FMassConstSharedFragment
{
	GENERATED_BODY()

	static constexpr int32 NumSurfaceTypes = 63;

	FProjectilePenetrationConfigSharedFragment();

	UPROPERTY(EditAnywhere, Category="Projectile|Penetration", meta=(ClampMin="0.0"))
	float InitialPower{100.0f};

	UPROPERTY(EditAnywhere, Category="Projectile|Penetration", meta=(ClampMin="0.0"))
	float EnergyLossPerCm{1.0f};

	UPROPERTY(EditAnywhere, Category="Projectile|Penetration", meta=(ClampMin="0.0", Units="cm/s"))
	float MinExitSpeed{100.0f};

	UPROPERTY(EditAnywhere, Category="Projectile|Penetration", meta=(ClampMin="1.0", Units="cm"))
	float MaxProbeThicknessCm{500.0f};

	/** Resistance multiplier indexed by EPhysicalSurface, baked from trait overrides at template build time. */
	UPROPERTY()
	float SurfaceResistance[63];
};

static_assert(SurfaceType_Max == FProjectilePenetrationConfigSharedFragment::NumSurfaceTypes, "SurfaceType_Max mismatch with SurfaceResistance array size.");

/**
 * Immutable shared configuration for sticky surface attachment and detach behavior.
 */
USTRUCT()
struct GAMEPLAYMASSPROJECTILE_API FProjectileStickyConfigSharedFragment : public FMassConstSharedFragment
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category="Projectile|Sticky")
	bool bStickToMovingActors{true};

	/** Maximum duration in seconds to stay stuck before expiring. Values <= 0 disable the timer. */
	UPROPERTY(EditAnywhere, Category="Projectile|Sticky", meta=(ClampMin="0.0", Units="s"))
	float MaxStuckLifetime{10.0f};

	/** Bitmask of EPhysicalSurface values (bit N corresponds to EPhysicalSurface value N) that allow sticking. */
	UPROPERTY(EditAnywhere, Category="Projectile|Sticky")
	uint64 StickableSurfaceMask{~uint64(0)};

	UPROPERTY(EditAnywhere, Category="Projectile|Sticky")
	EProjectileDetachPolicy DetachPolicy{EProjectileDetachPolicy::DestroySilently};
};

/**
 * Immutable shared configuration for radial detonation overlap and line-of-sight rules.
 */
USTRUCT()
struct GAMEPLAYMASSPROJECTILE_API FProjectileDetonationConfigSharedFragment : public FMassConstSharedFragment
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category="Projectile|Detonation", meta=(ClampMin="1.0", Units="cm"))
	float ExplosionRadius{300.0f};

	UPROPERTY(EditAnywhere, Category="Projectile|Detonation")
	TEnumAsByte<ECollisionChannel> DetonationTraceChannel{ECC_Visibility};

	UPROPERTY(EditAnywhere, Category="Projectile|Detonation")
	bool bRequireLineOfSight{true};

	UPROPERTY(EditAnywhere, Category="Projectile|Detonation")
	bool bDetonateOnExpiry{false};

	UPROPERTY(EditAnywhere, Category="Projectile|Detonation")
	bool bDetonateOnTerminalImpact{true};

	UPROPERTY(EditAnywhere, Category="Projectile|Detonation")
	bool bLagCompensateDetonation{false};
};

/**
 * Immutable shared configuration for mid-flight missile/seeker guidance.
 */
USTRUCT()
struct GAMEPLAYMASSPROJECTILE_API FProjectileGuidanceConfigSharedFragment : public FMassConstSharedFragment
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category="Projectile|Guidance")
	EProjectileGuidanceLaw GuidanceLaw{EProjectileGuidanceLaw::ProportionalNavigation};

	UPROPERTY(EditAnywhere, Category="Projectile|Guidance", meta=(ClampMin="1.0", ClampMax="10.0"))
	float NavigationConstant{3.0f};

	UPROPERTY(EditAnywhere, Category="Projectile|Guidance", meta=(ClampMin="0.0", Units="deg/s"))
	float TurnRateDegPerSec{180.0f};

	UPROPERTY(EditAnywhere, Category="Projectile|Guidance", meta=(ClampMin="0.0", Units="s"))
	float ArmingDelay{0.0f};

	UPROPERTY(EditAnywhere, Category="Projectile|Guidance", meta=(ClampMin="0.0", ClampMax="180.0", Units="deg"))
	float MaxSeekerHalfAngleDeg{90.0f};

	UPROPERTY(EditAnywhere, Category="Projectile|Guidance")
	EProjectileLockLossPolicy LockLossPolicy{EProjectileLockLossPolicy::DropToNone};

	UPROPERTY(EditAnywhere, Category="Projectile|Guidance", meta=(ClampMin="0.0"))
	float Acceleration{0.0f};

	UPROPERTY(EditAnywhere, Category="Projectile|Guidance", meta=(ClampMin="1.0", Units="cm/s"))
	float MaxSpeed{6000.0f};
};

/**
 * Immutable POD FX routing configuration evaluated by parallel simulation and NDC/ISM flush processors.
 */
USTRUCT()
struct GAMEPLAYMASSPROJECTILE_API FProjectileFXRoutingSharedFragment : public FMassConstSharedFragment
{
	GENERATED_BODY()

	static constexpr uint16 InvalidChannel = 0xFFFF;

	UPROPERTY()
	EProjectileBodyMode BodyMode{EProjectileBodyMode::None};
	UPROPERTY()
	uint16 BodyChannel{InvalidChannel};
	UPROPERTY()
	uint16 TrailChannel{InvalidChannel};
	UPROPERTY()
	uint16 ImpactChannel{InvalidChannel};
	UPROPERTY()
	uint8 ImpactCategory{0};
	UPROPERTY()
	uint8 SurfaceVariant[63]{};
	UPROPERTY()
	float MaxFXDistance{15000.0f};
	UPROPERTY()
	uint8 TrailPointsPerFrameMax{4};
	UPROPERTY()
	float TrailStepDistanceCm{100.0f};
	UPROPERTY()
	float BodyScale{1.0f};
	UPROPERTY()
	float ImpactScale{1.0f};
};

/**
 * Immutable shared configuration for networked prediction, catch-up, lag compensation, and reconciliation.
 * Authored on UProjectileCoreTrait and materialized ONLY into networked archetype variants.
 */
USTRUCT()
struct GAMEPLAYMASSPROJECTILE_API FProjectileNetConfigSharedFragment : public FMassConstSharedFragment
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category="Projectile|Net")
	bool bRequireExternalAuthorization{ false };

	UPROPERTY(EditAnywhere, Category="Projectile|Net", meta=(ClampMin="1", ClampMax="64"))
	uint8 MaxPelletsPerShot{ 1 };

	UPROPERTY(EditAnywhere, Category="Projectile|Net")
	ELagCompMode LagCompMode{ELagCompMode::Decay};

	UPROPERTY(EditAnywhere, Category="Projectile|Net", meta=(ClampMin="0.0", Units="s"))
	float MaxRewind{0.25f};

	UPROPERTY(EditAnywhere, Category="Projectile|Net", meta=(ClampMin="0.0", Units="s"))
	float ProxyInterpDelay{0.0f};

	UPROPERTY(EditAnywhere, Category="Projectile|Net", meta=(ClampMin="0.0", Units="s"))
	float DecayDuration{0.25f};

	UPROPERTY(EditAnywhere, Category="Projectile|Net", meta=(ClampMin="0.0", Units="s"))
	float MaxCatchUp{0.2f};

	UPROPERTY(EditAnywhere, Category="Projectile|Net", meta=(ClampMin="0.0", Units="s"))
	float MaxRemoteCatchUp{0.3f};

	UPROPERTY(EditAnywhere, Category="Projectile|Net", meta=(ClampMin="0.0", Units="s"))
	float RemoteCatchUpBlendTime{0.15f};

	UPROPERTY(EditAnywhere, Category="Projectile|Net", meta=(ClampMin="0.0", Units="cm"))
	float MaxOriginErrorCm{150.0f};

	UPROPERTY(EditAnywhere, Category="Projectile|Net", meta=(ClampMin="0.0", Units="s"))
	float MinFireInterval{0.05f};

	UPROPERTY(EditAnywhere, Category="Projectile|Net", meta=(ClampMin="1"))
	int32 BurstBudget{4};

	UPROPERTY(EditAnywhere, Category="Projectile|Net", meta=(ClampMin="0.05", Units="s"))
	float PredictionTimeout{1.0f};

	UPROPERTY(EditAnywhere, Category="Projectile|Net", meta=(ClampMin="0.0", Units="cm"))
	float CorrectionThresholdCm{10.0f};

	UPROPERTY(EditAnywhere, Category="Projectile|Net", meta=(ClampMin="0.0", Units="s"))
	float CorrectionBlendTime{0.1f};

	UPROPERTY(EditAnywhere, Category="Projectile|Net", meta=(ClampMin="0.0", Units="cm"))
	float CueDedupeDistanceCm{50.0f};

	UPROPERTY(EditAnywhere, Category="Projectile|Net", meta=(ClampMin="0.1", Units="Hz"))
	float GuidanceChannelReplicationHz{20.0f};
};

/**
 * Per-entity kinematic state (location, previous location, and velocity in cm/s).
 */
USTRUCT()
struct GAMEPLAYMASSPROJECTILE_API FProjectileKinematicsFragment : public FMassFragment
{
	GENERATED_BODY()

	FVector Location{FVector::ZeroVector};
	FVector PreviousLocation{FVector::ZeroVector};
	FVector3f Velocity{FVector3f::ZeroVector};
};

/**
 * Per-entity lifecycle counters and context-pool handle.
 */
USTRUCT()
struct GAMEPLAYMASSPROJECTILE_API FProjectileLifecycleFragment : public FMassFragment
{
	GENERATED_BODY()

	float Age{0.0f};
	float DistanceTraveled{0.0f};
	float InitialSpeed{0.0f};
	uint32 ContextHandle{0};

	// Deferred Mass tag changes are invisible to later processors in the same phase.
	bool bSkipFlight{false};
	bool bTerminalSegment{false};
};

/**
 * Per-entity ricochet bounce counter, attempt index, and deterministic RNG seed.
 */
USTRUCT()
struct GAMEPLAYMASSPROJECTILE_API FProjectileRicochetStateFragment : public FMassFragment
{
	GENERATED_BODY()

	uint32 Seed{0};
	uint16 AttemptCount{0};
	uint8 RemainingBounces{0};
};

/**
 * Per-entity penetration energy state and recent-actor re-hit suppression buffer.
 */
USTRUCT()
struct GAMEPLAYMASSPROJECTILE_API FProjectilePenetrationStateFragment : public FMassFragment
{
	GENERATED_BODY()

	float RemainingPower{0.0f};
	uint8 PenetrationCount{0};
	uint8 NextRecentHitSlot{0};
	TWeakObjectPtr<AActor> RecentHits[2];
};

/**
 * Per-entity sticky attachment transform relative to host component or bone.
 */
USTRUCT()
struct GAMEPLAYMASSPROJECTILE_API FProjectileAttachmentFragment : public FMassFragment
{
	GENERATED_BODY()

	TWeakObjectPtr<USceneComponent> AttachedComp;
	FName BoneName{NAME_None};
	FVector3f RelativeLoc{FVector3f::ZeroVector};
	FQuat4f RelativeRot{FQuat4f::Identity};
	FQuat4f WorldRot{FQuat4f::Identity};
	FQuat4f PrevWorldRot{FQuat4f::Identity};
	float StuckAge{0.0f};
	FVector3f LastHostVelocity{FVector3f::ZeroVector};
	FVector LastWorldLocation{FVector::ZeroVector};
	bool bHostInitialized{false};
	bool bPendingCleanup{false};
};

/**
 * Hot per-entity guidance state read and updated by parallel simulation.
 */
USTRUCT()
struct GAMEPLAYMASSPROJECTILE_API FProjectileGuidanceStateFragment : public FMassFragment
{
	GENERATED_BODY()

	EProjectileGuidanceMode Mode{EProjectileGuidanceMode::None};
	bool bHasValidTargetLocation{false};
	bool bAwaitingChannelSnapshot{false};
	bool bHasPrevTargetLocation{false};
	FVector TargetLocation{FVector::ZeroVector};
	FVector PrevTargetLocation{FVector::ZeroVector};
	uint32 ChannelId{0};
};

/**
 * Cold per-entity guidance component/socket reference read only on the game thread.
 */
USTRUCT()
struct GAMEPLAYMASSPROJECTILE_API FProjectileGuidanceTargetRefFragment : public FMassFragment
{
	GENERATED_BODY()

	TWeakObjectPtr<USceneComponent> TargetComponent;
	FName TargetSocketName{NAME_None};
};

/**
 * Per-entity network replication, prediction, catch-up, rewind, and visual-blend state.
 * Present only on networked projectile entity variants.
 */
USTRUCT()
struct GAMEPLAYMASSPROJECTILE_API FProjectileNetFragment : public FMassFragment
{
	GENERATED_BODY()

	uint32 NetworkId{0};
	uint32 PredictionId{0};
	float InitialRewindMs{0.0f};
	float CurrentRewindMs{0.0f};
	float CatchUpRemaining{0.0f};
	uint8 OwnerPlayerIndex{0};
	FVector3f VisualOffset{FVector3f::ZeroVector};
	FVector3f PreviousVisualOffset{FVector3f::ZeroVector};
	float VisualBlendRemaining{0.0f};
	float VisualBlendDuration{0.0f};
	float SpawnClientTime{0.0f};
	bool bPredictionConfirmed{false};
	bool bPendingRemoteMuzzleBlend{false};
};

static_assert(std::is_trivially_copyable_v<FProjectileKinematicsFragment>, "FProjectileKinematicsFragment must be trivially copyable.");
static_assert(std::is_trivially_copyable_v<FProjectileLifecycleFragment>, "FProjectileLifecycleFragment must be trivially copyable.");
static_assert(std::is_trivially_copyable_v<FProjectileRicochetStateFragment>, "FProjectileRicochetStateFragment must be trivially copyable.");
static_assert(std::is_trivially_copyable_v<FProjectilePenetrationStateFragment>, "FProjectilePenetrationStateFragment must be trivially copyable.");
static_assert(std::is_trivially_copyable_v<FProjectileAttachmentFragment>, "FProjectileAttachmentFragment must be trivially copyable.");
static_assert(std::is_trivially_copyable_v<FProjectileGuidanceStateFragment>, "FProjectileGuidanceStateFragment must be trivially copyable.");
static_assert(std::is_trivially_copyable_v<FProjectileGuidanceTargetRefFragment>, "FProjectileGuidanceTargetRefFragment must be trivially copyable.");
static_assert(std::is_trivially_copyable_v<FProjectileNetFragment>, "FProjectileNetFragment must be trivially copyable.");

/** Tag marking projectiles currently in free flight. */
USTRUCT()
struct GAMEPLAYMASSPROJECTILE_API FProjectileFlyingTag : public FMassTag
{
	GENERATED_BODY()
};

/** Tag marking projectiles attached to a hit surface. */
USTRUCT()
struct GAMEPLAYMASSPROJECTILE_API FProjectileStuckTag : public FMassTag
{
	GENERATED_BODY()
};

/** Tag marking server/standalone authoritative projectiles that apply gameplay effects. */
USTRUCT()
struct GAMEPLAYMASSPROJECTILE_API FProjectileAuthoritativeTag : public FMassTag
{
	GENERATED_BODY()
};

/** Tag marking client cosmetic projectiles. */
USTRUCT()
struct GAMEPLAYMASSPROJECTILE_API FProjectileCosmeticTag : public FMassTag
{
	GENERATED_BODY()
};

/** Tag marking owning-client predicted projectiles awaiting server confirmation. */
USTRUCT()
struct GAMEPLAYMASSPROJECTILE_API FProjectilePredictedTag : public FMassTag
{
	GENERATED_BODY()
};
