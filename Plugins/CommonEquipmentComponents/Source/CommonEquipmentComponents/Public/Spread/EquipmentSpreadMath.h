#pragma once

#include "CoreTypes.h"
#include "Math/Rotator.h"
#include "Math/Vector.h"

#define UE_API COMMONEQUIPMENTCOMPONENTS_API

class UEquipmentSpreadProfile;
struct FComponentState_Spread;

namespace UE::Equipment::Spread
{
	inline constexpr float MaxHalfAngleDegrees{ 89.0f };

	/** Remaining fraction [0, 1] of previously accumulated bloom at timestamp Now. */
	[[nodiscard]] UE_API float RemainingRecoveryWeight(
		const FComponentState_Spread& State, const UEquipmentSpreadProfile& Profile, double Now);

	/** Accumulate one executed shot's bloom onto State at timestamp Now. */
	UE_API void Advance(FComponentState_Spread& State, const UEquipmentSpreadProfile& Profile, double Now);

	/** Evaluate current cone half-angle in degrees at timestamp Now with movement and ADS modifiers. */
	[[nodiscard]] UE_API float Angle(const FComponentState_Spread& State, const UEquipmentSpreadProfile& Profile,
		double Now, bool bMoving, bool bAiming);

	/** Deterministic uniform-disk ray direction sampled from Seed, Sequence, and cone HalfAngle in degrees. */
	[[nodiscard]] UE_API FVector Direction(const FRotator& View, int32 Seed, int32 Sequence, float HalfAngle);
}

#undef UE_API
