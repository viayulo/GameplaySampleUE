#pragma once

#include "CoreTypes.h"
#include "Math/Quat.h"
#include "Math/Vector.h"
#include "ProjectileTypes.h"

/**
 * Analytic intersection result produced by segment-vs-hitbox tests.
 */
struct GAMEPLAYMASSPROJECTILE_API FProjectileAnalyticHit
{
	float EntryT{0.0f};
	float ExitT{0.0f};
	FVector EntryPoint{FVector::ZeroVector};
	FVector EntryNormal{FVector::UpVector};
	FVector ExitPoint{FVector::ZeroVector};
	bool bStartInside{false};
};

namespace UE::MassProjectile::LagCompMath
{
	/** Fast segment-vs-bounding-sphere broadphase check. */
	[[nodiscard]] GAMEPLAYMASSPROJECTILE_API bool IntersectSegmentSphereBroadphase(
		const FVector& SegStart,
		const FVector& SegEnd,
		const FVector& Center,
		float Radius);

	/** Analytic segment-vs-sphere intersection supporting start-inside and ray exit point extraction. */
	[[nodiscard]] GAMEPLAYMASSPROJECTILE_API bool IntersectSegmentSphere(
		const FVector& SegStart,
		const FVector& SegEnd,
		const FVector& Center,
		float Radius,
		FProjectileAnalyticHit& OutHit);

	/** Analytic segment-vs-oriented-capsule (Z-aligned in local space) intersection with exit point extraction. */
	[[nodiscard]] GAMEPLAYMASSPROJECTILE_API bool IntersectSegmentCapsule(
		const FVector& SegStart,
		const FVector& SegEnd,
		const FVector& Center,
		const FQuat& Rotation,
		float Radius,
		float HalfLength,
		FProjectileAnalyticHit& OutHit);

	/** Analytic segment-vs-OBB slab intersection with start-inside and ray exit point extraction. */
	[[nodiscard]] GAMEPLAYMASSPROJECTILE_API bool IntersectSegmentBox(
		const FVector& SegStart,
		const FVector& SegEnd,
		const FVector& Center,
		const FQuat& Rotation,
		const FVector& HalfExtents,
		FProjectileAnalyticHit& OutHit);

	/** Closest point on a world-space sphere for lag-compensated detonation overlaps. */
	[[nodiscard]] GAMEPLAYMASSPROJECTILE_API FVector ClosestPointOnSphere(const FVector& Point, const FVector& Center, float Radius);

	/** Closest point on a world-space oriented capsule for lag-compensated detonation overlaps. */
	[[nodiscard]] GAMEPLAYMASSPROJECTILE_API FVector ClosestPointOnCapsule(
		const FVector& Point,
		const FVector& Center,
		const FQuat& Rotation,
		float Radius,
		float HalfLength);

	/** Closest point on a world-space oriented box for lag-compensated detonation overlaps. */
	[[nodiscard]] GAMEPLAYMASSPROJECTILE_API FVector ClosestPointOnBox(
		const FVector& Point,
		const FVector& Center,
		const FQuat& Rotation,
		const FVector& HalfExtents);

	/** Computes active rewind duration in seconds for a substep according to ELagCompMode. */
	[[nodiscard]] GAMEPLAYMASSPROJECTILE_API float ComputeRewindSeconds(
		ELagCompMode Mode,
		float InitialRewindSec,
		float DecayDurationSec,
		float ProjectileAgeSec,
		bool bIsCatchUpSubstep);
}
