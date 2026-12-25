#pragma once

#include "Containers/Array.h"
#include "Containers/ContainerAllocationPolicies.h"
#include "CoreTypes.h"

#define UE_API COMMONEQUIPMENTCOMPONENTS_API

struct FEquipmentRecoilAxis;
struct FEquipmentRecoilRecovery;

namespace UE::Equipment::Recoil
{
	/** Accumulates incremental rotation for one recoil axis, never an absolute camera target. */
	struct FAxisMotion
	{
		UE_API void Kick(float Angle, const FEquipmentRecoilAxis& Axis, const FEquipmentRecoilRecovery& Recovery, int32 ShotIndex);
		UE_API float Advance(const FEquipmentRecoilAxis& Axis, const FEquipmentRecoilRecovery& Recovery, float DeltaTime,
			float Input, double View, double Min, double Max, bool bAllowCounterInput = true);

		[[nodiscard]] bool IsActive() const { return !Impulses.IsEmpty() || Recoverable != 0.0f; }
		[[nodiscard]] bool HasActiveImpulses() const { return !Impulses.IsEmpty(); }
		[[nodiscard]] bool IsWaitingToReturn() const { return Impulses.IsEmpty() && Recoverable != 0.0f && TimeToReturn > 0.0f; }
		[[nodiscard]] float GetRecoverableDegrees() const { return Recoverable; }

	private:
		struct FImpulse
		{
			float Angle{};
			float RecoveryRatio{};
			float Age{};
		};

		TArray<FImpulse, TInlineAllocator<2>> Impulses;
		float TimeToReturn{ 0.0f };
		float Recoverable{ 0.0f };
		float ReturnStart{ 0.0f };
		float ReturnElapsed{ 0.0f };
	};
}

#undef UE_API
