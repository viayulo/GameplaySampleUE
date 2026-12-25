#include "Trigger/TriggerMode_AutoUnstoppable.h"

#include "Trigger/EquipmentTriggerScheduler.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(TriggerMode_AutoUnstoppable)

#define LOCTEXT_NAMESPACE "CommonEquipmentTrigger"

FEquipmentTriggerEvent FTriggerMode_AutoUnstoppable::OnPress(const FEquipmentTriggerContext& Context) const
{
	FTriggerModeState_AutoUnstoppable* ModeState = Context.GetModeState<FTriggerModeState_AutoUnstoppable>();
	Context.State.bTriggerHeld = true;
	Context.State.ShotsThisActivation = 0;
	if (ModeState)
	{
		ModeState->bActive = true;
	}

	if (!FEquipmentTriggerScheduler::CanTriggerAt(Context.State, Context.Now))
	{
		return FEquipmentTriggerEvent::MakeWaitUntil(Context.State.NextTriggerTime);
	}

	FEquipmentTriggerScheduler::ResetAnchor(Context.State, Context.Now);
	const double Interval = FEquipmentTriggerScheduler::RpmToInterval(Context.ScaleRPM(RPM));
	const int32 Shots = FEquipmentTriggerScheduler::ConsumeShots(Context.State, Context.Now, Interval, MaxCatchUpShots);
	if (Shots > 0)
	{
		return FEquipmentTriggerEvent::MakeTrigger(Shots, 1.0f, false, TriggerEventTag);
	}

	return FEquipmentTriggerEvent::MakeWaitUntil(Context.State.NextTriggerTime);
}

FEquipmentTriggerEvent FTriggerMode_AutoUnstoppable::OnRelease(const FEquipmentTriggerContext& Context) const
{
	// Release is intentionally ignored; only prerequisite failure or OnCancel stops firing.
	Context.State.bTriggerHeld = false;
	return FEquipmentTriggerEvent::MakeNone();
}

FEquipmentTriggerEvent FTriggerMode_AutoUnstoppable::OnWaitElapsed(const FEquipmentTriggerContext& Context) const
{
	const FTriggerModeState_AutoUnstoppable* ModeState = Context.GetModeState<FTriggerModeState_AutoUnstoppable>();
	if (!ModeState || !ModeState->bActive)
	{
		return FEquipmentTriggerEvent::MakeComplete();
	}

	const double Interval = FEquipmentTriggerScheduler::RpmToInterval(Context.ScaleRPM(RPM));
	const int32 Shots = FEquipmentTriggerScheduler::ConsumeShots(Context.State, Context.Now, Interval, MaxCatchUpShots);
	if (Shots > 0)
	{
		return FEquipmentTriggerEvent::MakeTrigger(Shots, 1.0f, false, TriggerEventTag);
	}

	return FEquipmentTriggerEvent::MakeWaitUntil(Context.State.NextTriggerTime);
}

FEquipmentTriggerEvent FTriggerMode_AutoUnstoppable::OnTriggerResult(
	const FEquipmentTriggerContext& Context,
	const bool bPrerequisitesPassed) const
{
	FTriggerModeState_AutoUnstoppable* ModeState = Context.GetModeState<FTriggerModeState_AutoUnstoppable>();
	if (!bPrerequisitesPassed)
	{
		if (ModeState)
		{
			ModeState->bActive = false;
		}
		return FEquipmentTriggerEvent::MakeFailed();
	}

	++Context.State.ShotsThisActivation;
	if (!ModeState || !ModeState->bActive)
	{
		return FEquipmentTriggerEvent::MakeComplete();
	}

	return FEquipmentTriggerEvent::MakeWaitUntil(Context.State.NextTriggerTime);
}

FEquipmentTriggerEvent FTriggerMode_AutoUnstoppable::OnCancel(const FEquipmentTriggerContext& Context) const
{
	Context.State.bTriggerHeld = false;
	if (FTriggerModeState_AutoUnstoppable* ModeState = Context.GetModeState<FTriggerModeState_AutoUnstoppable>())
	{
		ModeState->bActive = false;
	}
	return FEquipmentTriggerEvent::MakeComplete();
}

const UScriptStruct* FTriggerMode_AutoUnstoppable::GetModeStateType() const
{
	return FTriggerModeState_AutoUnstoppable::StaticStruct();
}

float FTriggerMode_AutoUnstoppable::GetNormalizedProgress(
	const FEquipmentTriggerRuntimeState& State,
	FConstStructView ModeState,
	double Now) const
{
	const FTriggerModeState_AutoUnstoppable* Typed = ModeState.GetPtr<FTriggerModeState_AutoUnstoppable>();
	return (Typed && Typed->bActive) ? 1.0f : 0.0f;
}

FGameplayTag FTriggerMode_AutoUnstoppable::GetTelemetryTypeTag() const
{
	return TelemetryTypeTag;
}

FText FTriggerMode_AutoUnstoppable::GetDisplayName() const
{
	return DisplayName.IsEmpty() ? LOCTEXT("AutoUnstoppableDisplayName", "Auto (Unstoppable)") : DisplayName;
}

#if WITH_GAMEPLAY_DEBUGGER
FString FTriggerMode_AutoUnstoppable::GetGameplayDebuggerInfo(
	const FEquipmentTriggerRuntimeState& State,
	FConstStructView ModeState,
	double Now) const
{
	const FTriggerModeState_AutoUnstoppable* Typed = ModeState.GetPtr<FTriggerModeState_AutoUnstoppable>();
	return FString::Printf(
		TEXT("{grey}RPM: {white}%.0f  {grey}Active: {white}%s  {grey}Shots: {white}%d"),
		RPM,
		(Typed && Typed->bActive) ? TEXT("true") : TEXT("false"),
		State.ShotsThisActivation);
}
#endif

#undef LOCTEXT_NAMESPACE
