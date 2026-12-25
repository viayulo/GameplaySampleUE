#pragma once

#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "CoreTypes.h"
#include "Engine/HitResult.h"
#include "Math/Quat.h"
#include "Math/Transform.h"
#include "Math/Vector.h"
#include "ProjectileLagCompensatedComponent.h"
#include "UObject/NameTypes.h"
#include "UObject/WeakObjectPtr.h"

class AActor;
class UPrimitiveComponent;

/**
 * Single world-space hitbox pose recorded for one bone/shape at a server timestamp.
 */
struct GAMEPLAYMASSPROJECTILE_API FProjectileLagCompHitboxPose
{
	EProjectileHitboxShape Shape{EProjectileHitboxShape::Capsule};
	FName BoneName{NAME_None};
	FVector WorldCenter{FVector::ZeroVector};
	FQuat WorldRotation{FQuat::Identity};
	float Radius{15.0f};
	float HalfLength{30.0f};
	FVector HalfExtents{FVector(15.0, 15.0, 30.0)};
	FTransform BoneWorldTransform{FTransform::Identity};
};

/**
 * Circular-buffer timestamp sample holding actor origin, broadphase bounding sphere, and slice into RingHitboxes.
 */
struct GAMEPLAYMASSPROJECTILE_API FProjectileLagCompActorSample
{
	double ServerTime{0.0};
	FVector BoundsCenter{FVector::ZeroVector};
	float BoundsRadius{0.0f};
	FVector ActorOrigin{FVector::ZeroVector};
	FVector MuzzleOrigin{FVector::ZeroVector};
	int32 HitboxStartIndex{0};
	int32 HitboxCount{0};
};

/**
 * Per-actor fixed-capacity POD ring buffer storing lagged hitbox history across HistorySeconds.
 */
struct GAMEPLAYMASSPROJECTILE_API FProjectileLagCompActorHistory
{
	uint32 ActorUniqueId{0};
	TWeakObjectPtr<AActor> Actor;
	TWeakObjectPtr<UPrimitiveComponent> MeshComponent;
	TWeakObjectPtr<UProjectileLagCompensatedComponent> LagCompComponent;
	float HistorySeconds{0.5f};
	int32 Capacity{0};
	int32 HitboxesPerSample{0};
	int32 WriteIndex{0};
	int32 SampleCount{0};
	TArray<FProjectileLagCompActorSample> RingSamples;
	TArray<FProjectileLagCompHitboxPose> RingHitboxes;

	/** Allocates fixed capacity slots for InCapacity samples and InHitboxesPerSample hitboxes each. */
	void Configure(int32 InCapacity, int32 InHitboxesPerSample);

	/** Writes a new chronological sample into the ring buffer, overwriting the oldest entry when full. */
	void RecordSample(
		double ServerTime,
		const FVector& ActorOrigin,
		const FVector& MuzzleOrigin,
		TConstArrayView<FProjectileLagCompHitboxPose> Poses);

	/**
	 * Queries the interpolated sample at QueryTime, clamping at oldest and newest sample boundaries.
	 * Pass OutHitboxes = nullptr when only broadphase bounds or origins are needed.
	 */
	[[nodiscard]] bool SampleAtTime(
		double QueryTime,
		FVector& OutBoundsCenter,
		float& OutBoundsRadius,
		FVector& OutActorOrigin,
		FVector& OutMuzzleOrigin,
		TArray<FProjectileLagCompHitboxPose, TInlineAllocator<16>>* OutHitboxes) const;

	/** Resets ring indices without freeing allocated backing memory. */
	void ResetSamples();
};

/**
 * Analytic narrowphase hit result against a rewound actor hitbox.
 */
struct GAMEPLAYMASSPROJECTILE_API FProjectileLagCompHit
{
	FHitResult Hit{};
	FVector ExitPoint{FVector::ZeroVector};
	float ThicknessCm{0.0f};
	FTransform RewoundBoneTransform{FTransform::Identity};
	uint32 ActorUniqueId{0};
	bool bStartInside{false};
};

/**
 * Closest-point overlap result against a rewound actor hitbox for radial detonation.
 */
struct GAMEPLAYMASSPROJECTILE_API FProjectileLagCompOverlap
{
	TWeakObjectPtr<AActor> Actor;
	TWeakObjectPtr<UPrimitiveComponent> MeshComponent;
	FName BoneName{NAME_None};
	FVector ClosestPoint{FVector::ZeroVector};
	float ClosestDist{0.0f};
	uint32 ActorUniqueId{0};
};

/**
 * Read-only snapshot published once per PrePhysics frame for thread-safe parallel reads during simulation and detonation.
 */
class GAMEPLAYMASSPROJECTILE_API FProjectileLagCompSnapshot
{
public:
	TArray<FProjectileLagCompActorHistory> Actors;
	TArray<uint32> TrackedActorIds;

	[[nodiscard]] bool HasActors() const { return !Actors.IsEmpty(); }
	[[nodiscard]] TConstArrayView<uint32> GetTrackedActorIds() const { return TrackedActorIds; }

	/** Queries rewound actor and muzzle origins for shooter-origin validation. Thread-safe on published snapshot. */
	[[nodiscard]] bool QueryActorOriginAtTime(
		uint32 ActorUniqueId,
		double QueryTime,
		FVector& OutOrigin,
		FVector* OutMuzzleOrigin = nullptr) const;

	/** Runs broadphase sphere check followed by analytic narrowphase against all tracked non-ignored actors at QueryTime. */
	[[nodiscard]] bool TraceSegment(
		const FVector& SegStart,
		const FVector& SegEnd,
		float SweepRadius,
		double QueryTime,
		TConstArrayView<uint32> IgnoredActorIds,
		FProjectileLagCompHit& OutHit) const;

	/** Runs broadphase + analytic closest-point overlap against all tracked non-ignored actors at QueryTime. */
	void OverlapSphere(
		const FVector& Origin,
		float Radius,
		double QueryTime,
		TConstArrayView<uint32> IgnoredActorIds,
		TArray<FProjectileLagCompOverlap>& OutOverlaps) const;

	void Reset();
};
