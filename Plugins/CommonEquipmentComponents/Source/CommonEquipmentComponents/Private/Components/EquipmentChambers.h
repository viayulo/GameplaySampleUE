#pragma once

#include "Components/EquipmentComponent_Resource.h"
#include "Math/UnrealMathUtility.h"

namespace UE::CommonEquipment::Chamber
{
	[[nodiscard]] inline bool IsWhole(float Amount)
	{
		return FMath::IsFinite(Amount) && Amount >= 0.0f && FMath::FloorToFloat(Amount) == Amount;
	}

	[[nodiscard]] inline bool Enabled(const FEquipmentComponent_Resource& Comp)
	{
		// A float must represent every whole round up to the combined capacity exactly.
		return Comp.bEnableChamber && Comp.StorageMode == EEquipmentResourceStorageMode::PerItem
			&& (Comp.RefillMode == EEquipmentResourceRefillMode::ManualReload || Comp.RefillMode == EEquipmentResourceRefillMode::None)
			&& Comp.ChamberCapacity >= 1 && Comp.ChamberCapacity <= 32
			&& IsWhole(Comp.MaxCapacity) && Comp.MaxCapacity <= static_cast<float>((1 << 24) - Comp.ChamberCapacity);
	}

	[[nodiscard]] inline float Capacity(const FEquipmentComponent_Resource& Comp)
	{
		return Enabled(Comp) ? Comp.MaxCapacity + Comp.ChamberCapacity : Comp.MaxCapacity;
	}

	[[nodiscard]] inline float InitialLimit(const FEquipmentComponent_Resource& Comp)
	{
		return Comp.bStartChambered || Comp.MaxCapacity == 0 ? Capacity(Comp) : Comp.MaxCapacity;
	}

	[[nodiscard]] inline int32 Count(const FEquipmentChamberState& State)
	{
		return static_cast<int32>(FMath::CountBits(State.LoadedMask));
	}

	[[nodiscard]] inline uint32 LowBits(int32 Num)
	{
		return static_cast<uint32>((uint64{ 1 } << Num) - 1);
	}

	// Preserve a selected loaded barrel. After firing, wrap to the next loaded position.
	inline void FindNext(FEquipmentChamberState& State)
	{
		if (!State.LoadedMask)
		{
			State.NextIndex = 0;
			return;
		}
		const uint32 Remaining{ State.LoadedMask & ~LowBits(State.NextIndex) };
		State.NextIndex = static_cast<uint8>(FMath::CountTrailingZeros(Remaining ? Remaining : State.LoadedMask));
	}

	// Total already includes chambered rounds. Moving a round never changes the balance.
	inline void Fill(const FEquipmentComponent_Resource& Comp, FEquipmentChamberState& State, float Total)
	{
		const int32 Target{ FMath::Min(Comp.ChamberCapacity, static_cast<int32>(Total)) };
		if (Comp.ChamberTracking == EEquipmentChamberTracking::Shared)
		{
			State.LoadedMask = LowBits(Target);
			State.NextIndex = 0;
			return;
		}
		for (int32 I{ Count(State) }; I < Target; ++I)
		{
			State.LoadedMask |= State.LoadedMask + 1u; // Set the lowest vacant bit.
		}
		FindNext(State);
	}

	// Preserve empty manual actions and individual barrel positions across transfers and saves.
	inline void Restore(const FEquipmentComponent_Resource& Comp, FComponentState_Resource& State, FEquipmentChamberState Saved)
	{
		State.AnchorAmount = FMath::FloorToFloat(State.AnchorAmount);
		Saved.LoadedMask &= LowBits(Comp.ChamberCapacity);
		Saved.NextIndex = Saved.NextIndex < Comp.ChamberCapacity ? Saved.NextIndex : 0;
		while (Count(Saved) > State.AnchorAmount)
		{
			Saved.LoadedMask &= Saved.LoadedMask - 1u;
		}
		Fill(Comp, Saved, FMath::Max(static_cast<float>(Count(Saved)), State.AnchorAmount - Comp.MaxCapacity));
		State.Chambers = Saved;
	}

	[[nodiscard]] inline bool CanSpend(const FEquipmentComponent_Resource& Comp, const FEquipmentChamberState& State, float Cost)
	{
		return !Enabled(Comp) || (IsWhole(Cost) && Cost <= Count(State));
	}

	// Called only after CanSpend accepts the full cost. A multi-round shot feeds once, after discharge.
	inline void Spend(const FEquipmentComponent_Resource& Comp, FEquipmentChamberState& State, float Cost, float Remaining)
	{
		if (!Enabled(Comp) || Cost == 0)
		{
			return;
		}
		if (Comp.ChamberTracking == EEquipmentChamberTracking::Shared)
		{
			State.LoadedMask = LowBits(Count(State) - static_cast<int32>(Cost));
		}
		else
		{
			for (int32 I{}; I < static_cast<int32>(Cost); ++I)
			{
				State.LoadedMask &= ~(1u << State.NextIndex);
				++State.NextIndex;
				FindNext(State);
			}
		}
		if (Comp.bAutoChamberAfterShot && Comp.MaxCapacity > 0)
		{
			Fill(Comp, State, Remaining);
		}
	}
}
