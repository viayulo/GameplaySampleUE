#pragma once

#include "Containers/Array.h"
#include "Containers/Map.h"
#include "CoreTypes.h"
#include "Math/Vector.h"

/**
 * Double-buffered guidance target channel table.
 * Game thread writes to the back buffer; FrameSnapshot publishes a read-only front snapshot
 * with generation validation for lock-free parallel reads during simulation.
 */
class GAMEPLAYMASSPROJECTILE_API FProjectileGuidanceChannelTable
{
public:
	static constexpr uint32 InvalidChannelId = 0;
	static constexpr uint32 IndexBits = 20;
	static constexpr uint32 IndexMask = (1u << IndexBits) - 1u;
	static constexpr uint32 GenerationBits = 12;
	static constexpr uint32 GenerationMask = (1u << GenerationBits) - 1u;

	/** Allocates a guidance channel and returns its generation-tagged ID. Game thread only. */
	[[nodiscard("Keep the channel ID for updates and release.")]]
	uint32 Acquire(const FVector& InitialLocation = FVector::ZeroVector);

	/** Updates a guidance channel's target location in the back buffer. Game thread only. */
	[[nodiscard]] bool Update(uint32 ChannelId, const FVector& NewLocation);

	/** Releases a guidance channel and increments its generation. Game thread only. */
	bool Release(uint32 ChannelId);
	[[nodiscard]] bool IsActive(uint32 ChannelId) const;

	/** Publishes the back buffer to the read-only front snapshot for this frame. Game thread only. */
	void PublishSnapshot(float FrameDt);

	/** Reads a channel from the published front snapshot. Safe for parallel workers. */
	[[nodiscard]] bool ReadSnapshot(
		uint32 ChannelId,
		FVector& OutLocation,
		FVector& OutPrevLocation,
		bool& OutHasPrev,
		float& OutSnapshotDt) const;

	/** Updates or inserts a server-replicated guidance channel target location on a client. Game thread only. */
	void UpdateReplicated(uint32 ChannelId, const FVector& NewLocation);

	/** Clears all back and front slots. Game thread only. */
	void Reset();

private:
	struct FBackSlot
	{
		FVector Location{FVector::ZeroVector};
		FVector PreviousPublishedLocation{FVector::ZeroVector};
		uint16 Generation{1};
		bool bHasPublishedBefore{false};
		bool bActive{false};
	};

	struct FSnapshotSlot
	{
		FVector Location{FVector::ZeroVector};
		FVector PrevLocation{FVector::ZeroVector};
		uint16 Generation{1};
		bool bHasPrev{false};
		bool bActive{false};
	};

	[[nodiscard]] static constexpr uint32 MakeId(uint32 Index, uint16 Generation)
	{
		return ((static_cast<uint32>(Generation) & GenerationMask) << IndexBits) | (Index & IndexMask);
	}

	[[nodiscard]] static constexpr uint32 ExtractIndex(uint32 ChannelId)
	{
		return ChannelId & IndexMask;
	}

	[[nodiscard]] static constexpr uint16 ExtractGeneration(uint32 ChannelId)
	{
		return static_cast<uint16>((ChannelId >> IndexBits) & GenerationMask);
	}

	TArray<FBackSlot> BackSlots;
	TArray<uint32> FreeIndices;
	TArray<FSnapshotSlot> SnapshotSlots;
	TMap<uint32, FBackSlot> ReplicatedBackSlots;
	TMap<uint32, FSnapshotSlot> ReplicatedSnapshotSlots;
	float SnapshotDt{1.0f / 60.0f};
};
