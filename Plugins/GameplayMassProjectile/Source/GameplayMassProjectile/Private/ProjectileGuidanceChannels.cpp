#include "ProjectileGuidanceChannels.h"
#include "Math/UnrealMathUtility.h"
#include "Misc/AssertionMacros.h"

uint32 FProjectileGuidanceChannelTable::Acquire(const FVector& InitialLocation)
{
	uint32 Index = 0;
	if (!FreeIndices.IsEmpty())
	{
		Index = FreeIndices.Pop(EAllowShrinking::No);
	}
	else
	{
		const uint32 MaxCapacity = IndexMask + 1u;
		if (!ensure(static_cast<uint32>(BackSlots.Num()) < MaxCapacity))
		{
			return InvalidChannelId;
		}
		Index = static_cast<uint32>(BackSlots.AddDefaulted());
	}

	FBackSlot& Slot = BackSlots[static_cast<int32>(Index)];
	if (Slot.Generation == 0 || Slot.Generation > GenerationMask)
	{
		Slot.Generation = 1;
	}
	Slot.Location = InitialLocation;
	Slot.PreviousPublishedLocation = InitialLocation;
	Slot.bHasPublishedBefore = false;
	Slot.bActive = true;

	return MakeId(Index, Slot.Generation);
}

bool FProjectileGuidanceChannelTable::Update(uint32 ChannelId, const FVector& NewLocation)
{
	if (ChannelId == InvalidChannelId)
	{
		return false;
	}

	const uint32 Index = ExtractIndex(ChannelId);
	const uint16 Generation = ExtractGeneration(ChannelId);
	if (!BackSlots.IsValidIndex(static_cast<int32>(Index)))
	{
		return false;
	}

	FBackSlot& Slot = BackSlots[static_cast<int32>(Index)];
	if (!Slot.bActive || Slot.Generation != Generation)
	{
		return false;
	}

	Slot.Location = NewLocation;
	return true;
}

bool FProjectileGuidanceChannelTable::IsActive(uint32 ChannelId) const
{
	const int32 Index{static_cast<int32>(ExtractIndex(ChannelId))};
	return BackSlots.IsValidIndex(Index) && BackSlots[Index].bActive
		&& BackSlots[Index].Generation == ExtractGeneration(ChannelId);
}

bool FProjectileGuidanceChannelTable::Release(uint32 ChannelId)
{
	if (ChannelId == InvalidChannelId)
	{
		return false;
	}

	const uint32 Index = ExtractIndex(ChannelId);
	const uint16 Generation = ExtractGeneration(ChannelId);
	if (!BackSlots.IsValidIndex(static_cast<int32>(Index)))
	{
		return false;
	}

	FBackSlot& Slot = BackSlots[static_cast<int32>(Index)];
	if (!Slot.bActive || Slot.Generation != Generation)
	{
		return false;
	}

	Slot.bActive = false;
	Slot.bHasPublishedBefore = false;
	++Slot.Generation;
	if (Slot.Generation == 0 || Slot.Generation > GenerationMask)
	{
		Slot.Generation = 1;
	}

	FreeIndices.Push(Index);
	return true;
}

void FProjectileGuidanceChannelTable::PublishSnapshot(float FrameDt)
{
	SnapshotDt = FMath::Max(FrameDt, KINDA_SMALL_NUMBER);
	const int32 NumSlots = BackSlots.Num();
	SnapshotSlots.SetNum(NumSlots, EAllowShrinking::No);

	for (int32 i = 0; i < NumSlots; ++i)
	{
		FBackSlot& Back = BackSlots[i];
		FSnapshotSlot& Front = SnapshotSlots[i];

		Front.Generation = Back.Generation;
		Front.bActive = Back.bActive;

		if (Back.bActive)
		{
			Front.Location = Back.Location;
			Front.PrevLocation = Back.bHasPublishedBefore ? Back.PreviousPublishedLocation : Back.Location;
			Front.bHasPrev = Back.bHasPublishedBefore;

			Back.PreviousPublishedLocation = Back.Location;
			Back.bHasPublishedBefore = true;
		}
		else
		{
			Front.bHasPrev = false;
		}
	}

	if (!ReplicatedBackSlots.IsEmpty())
	{
		ReplicatedSnapshotSlots.Reserve(ReplicatedBackSlots.Num());
		for (TPair<uint32, FBackSlot>& Pair : ReplicatedBackSlots)
		{
			FBackSlot& Back = Pair.Value;
			FSnapshotSlot& Front = ReplicatedSnapshotSlots.FindOrAdd(Pair.Key);
			Front.bActive = Back.bActive;
			Front.Generation = Back.Generation;
			Front.Location = Back.Location;
			Front.PrevLocation = Back.bHasPublishedBefore ? Back.PreviousPublishedLocation : Back.Location;
			Front.bHasPrev = Back.bHasPublishedBefore;

			Back.PreviousPublishedLocation = Back.Location;
			Back.bHasPublishedBefore = true;
		}
	}
	else if (!ReplicatedSnapshotSlots.IsEmpty())
	{
		ReplicatedSnapshotSlots.Reset();
	}
}

void FProjectileGuidanceChannelTable::UpdateReplicated(uint32 ChannelId, const FVector& NewLocation)
{
	if (ChannelId == InvalidChannelId)
	{
		return;
	}

	FBackSlot& Slot = ReplicatedBackSlots.FindOrAdd(ChannelId);
	if (!Slot.bActive)
	{
		Slot.bActive = true;
		Slot.Generation = ExtractGeneration(ChannelId);
		Slot.Location = NewLocation;
		Slot.PreviousPublishedLocation = NewLocation;
		Slot.bHasPublishedBefore = false;
	}
	else
	{
		Slot.Location = NewLocation;
	}
}

bool FProjectileGuidanceChannelTable::ReadSnapshot(
	uint32 ChannelId,
	FVector& OutLocation,
	FVector& OutPrevLocation,
	bool& OutHasPrev,
	float& OutSnapshotDt) const
{
	if (ChannelId == InvalidChannelId)
	{
		return false;
	}

	if (!ReplicatedSnapshotSlots.IsEmpty())
	{
		if (const FSnapshotSlot* RepSlot = ReplicatedSnapshotSlots.Find(ChannelId))
		{
			if (RepSlot->bActive)
			{
				OutLocation = RepSlot->Location;
				OutPrevLocation = RepSlot->PrevLocation;
				OutHasPrev = RepSlot->bHasPrev;
				OutSnapshotDt = SnapshotDt;
				return true;
			}
		}
	}

	const uint32 Index = ExtractIndex(ChannelId);
	const uint16 Generation = ExtractGeneration(ChannelId);
	if (!SnapshotSlots.IsValidIndex(static_cast<int32>(Index)))
	{
		return false;
	}

	const FSnapshotSlot& Front = SnapshotSlots[static_cast<int32>(Index)];
	if (!Front.bActive || Front.Generation != Generation)
	{
		return false;
	}

	OutLocation = Front.Location;
	OutPrevLocation = Front.PrevLocation;
	OutHasPrev = Front.bHasPrev;
	OutSnapshotDt = SnapshotDt;
	return true;
}

void FProjectileGuidanceChannelTable::Reset()
{
	BackSlots.Reset();
	FreeIndices.Reset();
	SnapshotSlots.Reset();
	ReplicatedBackSlots.Reset();
	ReplicatedSnapshotSlots.Reset();
	SnapshotDt = 1.0f / 60.0f;
}
