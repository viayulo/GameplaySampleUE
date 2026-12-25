#pragma once

#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Containers/LockFreeList.h"
#include "CoreTypes.h"
#include "Engine/EngineTypes.h"
#include "Engine/HitResult.h"
#include "HAL/CriticalSection.h"
#include "Mass/EntityHandle.h"
#include "Math/Transform.h"
#include "Math/Vector.h"
#include "ProjectileTypes.h"
#include "Templates/UniquePtr.h"

/**
 * Per-worker record emitted when a projectile hits a sticky-eligible surface.
 */
struct GAMEPLAYMASSPROJECTILE_API FProjectileStickRequest
{
	FMassEntityHandle Entity{};
	uint32 ContextHandle{0};
	FHitResult Hit{};
	FVector SnapLocation{FVector::ZeroVector};
	FVector ImpactVelocity{FVector::ZeroVector};
	FTransform RewoundBoneTransform{FTransform::Identity};
	float DistanceTraveled{0.0f};
	float SpeedRatio{1.0f};
	uint8 PenetrationCount{0};
	uint8 BounceCount{0};
	bool bAuthoritative{true};
	bool bPredicted{false};
	bool bHasRewoundBoneTransform{false};
	bool bFromHitbox{false};
};

/**
 * Game-thread request to execute a radial detonation overlap and line-of-sight pass.
 */
struct GAMEPLAYMASSPROJECTILE_API FProjectileDetonationRequest
{
	FMassEntityHandle Entity{};
	uint32 ContextHandle{0};
	FVector Origin{FVector::ZeroVector};
	float Radius{300.0f};
	TEnumAsByte<ECollisionChannel> DetonationTraceChannel{ECC_Visibility};
	bool bRequireLineOfSight{true};
	bool bAuthoritative{true};
	bool bPredicted{false};
	bool bLagCompensateDetonation{false};
};

/**
 * Per-worker record emitted when a projectile hits a terminal surface.
 */
struct GAMEPLAYMASSPROJECTILE_API FProjectileTerminalHitRecord
{
	FMassEntityHandle Entity{};
	uint32 ContextHandle{0};
	FHitResult Hit{};
	FVector ImpactVelocity{FVector::ZeroVector};
	float DistanceTraveled{0.0f};
	float SpeedRatio{1.0f};
	uint8 PenetrationCount{0};
	uint8 BounceCount{0};
	bool bAuthoritative{true};
	bool bPredicted{false};
	bool bFromHitbox{false};
};

/**
 * Per-worker record emitted when a projectile expires by lifetime or range.
 */
struct GAMEPLAYMASSPROJECTILE_API FProjectileExpiryRecord
{
	FMassEntityHandle Entity{};
	uint32 ContextHandle{0};
	FVector Location{FVector::ZeroVector};
	FVector Velocity{FVector::ZeroVector};
	float DistanceTraveled{0.0f};
	float SpeedRatio{1.0f};
	uint8 PenetrationCount{0};
	uint8 BounceCount{0};
	bool bAuthoritative{true};
	bool bPredicted{false};
};

/**
 * Per-worker record emitted for non-terminal mid-flight events (ricochet, penetration).
 */
struct GAMEPLAYMASSPROJECTILE_API FProjectileMidFlightEventRecord
{
	FProjectileImpactEvent Event{};
	uint32 ContextHandle{0};
};

/**
 * Per-worker POD impact FX record emitted during simulation hits and flushed on GT via Niagara Data Channels.
 */
struct GAMEPLAYMASSPROJECTILE_API FProjectileImpactFXEntry
{
	uint16 ChannelIndex{0xFFFF};
	FVector Location{FVector::ZeroVector};
	FVector3f Normal{FVector3f::UpVector};
	uint8 SurfaceVariant{0};
	uint8 ImpactCategory{0};
	float Scale{1.0f};
	bool bAuthoritative{true};
};

/**
 * Per-worker POD body FX record emitted when BodyMode == NDCParticle.
 */
struct GAMEPLAYMASSPROJECTILE_API FProjectileBodyFXEntry
{
	uint16 ChannelIndex{0xFFFF};
	FVector Location{FVector::ZeroVector};
	FVector PreviousLocation{FVector::ZeroVector};
	FVector3f Velocity{FVector3f::ZeroVector};
	float Scale{1.0f};
};

/**
 * Per-worker POD trail ribbon point record emitted along entity motion per frame.
 */
struct GAMEPLAYMASSPROJECTILE_API FProjectileTrailFXEntry
{
	uint16 ChannelIndex{0xFFFF};
	FVector Location{FVector::ZeroVector};
	FVector PreviousLocation{FVector::ZeroVector};
	uint32 TrailId{0};
	float Age{0.0f};
};

/**
 * Lock-free append buffers used by a single simulation worker at a time.
 */
struct GAMEPLAYMASSPROJECTILE_API FProjectileWorkerBuffer
{
	TArray<FProjectileTerminalHitRecord> TerminalHits;
	TArray<FProjectileExpiryRecord> Expiries;
	TArray<FProjectileMidFlightEventRecord> ImpactEvents;
	TArray<FProjectileStickRequest> StickRequests;
	TArray<FProjectileImpactFXEntry> ImpactFX;
	TArray<FProjectileBodyFXEntry> BodyFX;
	TArray<FProjectileTrailFXEntry> TrailFX;
};

/**
 * Pool of reusable per-worker frame record buffers.
 * Workers acquire/release buffers without contention; the game thread merges and resets them while keeping capacity.
 */
class GAMEPLAYMASSPROJECTILE_API FProjectileWorkerBufferPool
{
public:
	/** Acquires a worker buffer for exclusive use during the current chunk/task. Thread-safe. */
	[[nodiscard("Return the acquired buffer to the pool with Release.")]]
	FProjectileWorkerBuffer* Acquire();

	/** Returns a worker buffer to the free list after task completion. Thread-safe. */
	void Release(FProjectileWorkerBuffer* Buffer);

	/** Returns all allocated buffers for game-thread merging after simulation finishes. */
	[[nodiscard]] TConstArrayView<TUniquePtr<FProjectileWorkerBuffer>> GetAllBuffers() const
	{
		return AllBuffers;
	}

	/** Clears outcome/simulation event buffers while retaining capacity and tracking peak sizes. Game thread only. */
	void ResetOutcomeBuffersAndTrackPeaks();

	/** Clears staged FX buffers while retaining capacity and tracking peak sizes. Game thread only. */
	void ResetFXBuffersAndTrackPeaks();

	/** Clears all buffers while retaining capacity and tracks frame peak sizes for pre-sizing. Game thread only. */
	void ResetBuffersAndTrackPeaks();

	/** Destroys all pooled buffers during subsystem shutdown. Game thread only. */
	void Empty();

private:
	FCriticalSection AllocMutex;
	TArray<TUniquePtr<FProjectileWorkerBuffer>> AllBuffers;
	TLockFreePointerListUnordered<FProjectileWorkerBuffer, PLATFORM_CACHE_LINE_SIZE> FreeList;

	int32 PeakTerminalHits{64};
	int32 PeakExpiries{64};
	int32 PeakImpactEvents{64};
	int32 PeakStickRequests{64};
	int32 PeakImpactFX{64};
	int32 PeakBodyFX{256};
	int32 PeakTrailFX{512};
};
