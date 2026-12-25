#pragma once

#include "Trigger/EquipmentTriggerTypes.h"

#define UE_API GAMEPLAYMODULAREQUIPMENT_API

/**
 * Pure, drift-compensated shot cadence scheduler for trigger modes.
 * Advances NextTriggerTime += Interval rather than Now + Interval to eliminate frame-rate jitter drift.
 */
class FEquipmentTriggerScheduler
{
public:
	[[nodiscard]] static UE_API double RpmToInterval(float RPM);
	[[nodiscard]] static UE_API bool CanTriggerAt(const FEquipmentTriggerRuntimeState& State, double Now, double Tolerance = 0.0);
	static UE_API void ResetAnchor(FEquipmentTriggerRuntimeState& State, double Now);

	/**
	 * Consumes up to MaxCatchUp due shots at Now, advancing NextTriggerTime by Interval per shot
	 * and pause-clamping NextTriggerTime ahead of Now if a long stall exceeded MaxCatchUp.
	 */
	[[nodiscard("The schedule advances even if the returned shot count is ignored.")]]
	static UE_API int32 ConsumeShots(FEquipmentTriggerRuntimeState& State, double Now, double Interval, int32 MaxCatchUp = 3);
};

#undef UE_API
