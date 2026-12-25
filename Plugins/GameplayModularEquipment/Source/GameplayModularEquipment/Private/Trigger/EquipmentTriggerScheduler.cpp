#include "Trigger/EquipmentTriggerScheduler.h"

double FEquipmentTriggerScheduler::RpmToInterval(const float RPM)
{
	if (RPM <= KINDA_SMALL_NUMBER)
	{
		return 0.0;
	}
	return 60.0 / static_cast<double>(RPM);
}

bool FEquipmentTriggerScheduler::CanTriggerAt(
	const FEquipmentTriggerRuntimeState& State,
	const double Now,
	const double Tolerance)
{
	return (Now + FMath::Max(0.0, Tolerance)) >= State.NextTriggerTime;
}

void FEquipmentTriggerScheduler::ResetAnchor(FEquipmentTriggerRuntimeState& State, const double Now)
{
	State.NextTriggerTime = Now;
}

int32 FEquipmentTriggerScheduler::ConsumeShots(
	FEquipmentTriggerRuntimeState& State,
	const double Now,
	const double Interval,
	const int32 MaxCatchUp)
{
	if (State.LastTriggerTime < 0.0 && State.NextTriggerTime == 0.0)
	{
		ResetAnchor(State, Now);
	}

	if (!CanTriggerAt(State, Now))
	{
		return 0;
	}

	if (Interval <= KINDA_SMALL_NUMBER)
	{
		State.LastTriggerTime = Now;
		State.NextTriggerTime = Now;
		return 1;
	}

	const int32 Cap = FMath::Max(1, MaxCatchUp);
	int32 Fired = 0;

	while (Fired < Cap && State.NextTriggerTime <= Now)
	{
		++Fired;
		State.LastTriggerTime = Now;
		State.NextTriggerTime += Interval;
	}

	// Pause clamp: prevent unbounded catch-up bursts across subsequent frames after a stall.
	if (State.NextTriggerTime <= Now)
	{
		State.NextTriggerTime = Now + Interval;
	}

	return Fired;
}
