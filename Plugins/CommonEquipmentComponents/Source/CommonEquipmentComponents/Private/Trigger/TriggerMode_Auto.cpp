#include "Trigger/TriggerMode_Auto.h"

#include "Trigger/EquipmentTriggerScheduler.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(TriggerMode_Auto)

#define LOCTEXT_NAMESPACE "CommonEquipmentTrigger"

FEquipmentTriggerEvent FTriggerMode_Auto::OnPress(const FEquipmentTriggerContext& Context) const
{
	FTriggerModeState_Auto* ModeState = Context.GetModeState<FTriggerModeState_Auto>();
	Context.State.bTriggerHeld = true;
	Context.State.ShotsThisActivation = 0;

	if (SpoolUpDuration > KINDA_SMALL_NUMBER && ModeState)
	{
		ModeState->bSpooling = true;
		ModeState->SpoolStartTime = Context.Now;
		return FEquipmentTriggerEvent::MakeWaitUntil(Context.Now + Context.ScaleDuration(SpoolUpDuration), SpoolStartEventTag);
	}

	if (ModeState)
	{
		ModeState->bSpooling = false;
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

FEquipmentTriggerEvent FTriggerMode_Auto::OnRelease(const FEquipmentTriggerContext& Context) const
{
	Context.State.bTriggerHeld = false;
	if (FTriggerModeState_Auto* ModeState = Context.GetModeState<FTriggerModeState_Auto>())
	{
		ModeState->bSpooling = false;
	}
	return FEquipmentTriggerEvent::MakeComplete();
}

FEquipmentTriggerEvent FTriggerMode_Auto::OnWaitElapsed(const FEquipmentTriggerContext& Context) const
{
	if (!Context.State.bTriggerHeld)
	{
		return FEquipmentTriggerEvent::MakeComplete();
	}

	FTriggerModeState_Auto* ModeState = Context.GetModeState<FTriggerModeState_Auto>();
	if (ModeState && ModeState->bSpooling)
	{
		const double SpoolEndTime = ModeState->SpoolStartTime + Context.ScaleDuration(SpoolUpDuration);
		if (Context.Now + 1e-6 < SpoolEndTime)
		{
			return FEquipmentTriggerEvent::MakeWaitUntil(SpoolEndTime);
		}
		ModeState->bSpooling = false;
		FEquipmentTriggerScheduler::ResetAnchor(Context.State, FMath::Max(Context.State.NextTriggerTime, Context.Now));
	}

	const double Interval = FEquipmentTriggerScheduler::RpmToInterval(Context.ScaleRPM(RPM));
	const int32 Shots = FEquipmentTriggerScheduler::ConsumeShots(Context.State, Context.Now, Interval, MaxCatchUpShots);
	if (Shots > 0)
	{
		return FEquipmentTriggerEvent::MakeTrigger(Shots, 1.0f, false, TriggerEventTag);
	}

	return FEquipmentTriggerEvent::MakeWaitUntil(Context.State.NextTriggerTime);
}

FEquipmentTriggerEvent FTriggerMode_Auto::OnTriggerResult(
	const FEquipmentTriggerContext& Context,
	const bool bPrerequisitesPassed) const
{
	if (!bPrerequisitesPassed)
	{
		return FEquipmentTriggerEvent::MakeFailed();
	}

	++Context.State.ShotsThisActivation;
	if (!Context.State.bTriggerHeld)
	{
		return FEquipmentTriggerEvent::MakeComplete();
	}

	return FEquipmentTriggerEvent::MakeWaitUntil(Context.State.NextTriggerTime);
}

FEquipmentTriggerEvent FTriggerMode_Auto::OnCancel(const FEquipmentTriggerContext& Context) const
{
	Context.State.bTriggerHeld = false;
	if (FTriggerModeState_Auto* ModeState = Context.GetModeState<FTriggerModeState_Auto>())
	{
		ModeState->bSpooling = false;
	}
	return FEquipmentTriggerEvent::MakeComplete();
}

const UScriptStruct* FTriggerMode_Auto::GetModeStateType() const
{
	return FTriggerModeState_Auto::StaticStruct();
}

float FTriggerMode_Auto::GetNormalizedProgress(
	const FEquipmentTriggerRuntimeState& State,
	FConstStructView ModeState,
	const double Now) const
{
	const FTriggerModeState_Auto* Typed = ModeState.GetPtr<FTriggerModeState_Auto>();
	if (Typed && Typed->bSpooling && SpoolUpDuration > KINDA_SMALL_NUMBER)
	{
		return FMath::Clamp(static_cast<float>((Now - Typed->SpoolStartTime) / SpoolUpDuration), 0.0f, 1.0f);
	}
	return State.bTriggerHeld ? 1.0f : 0.0f;
}

FGameplayTag FTriggerMode_Auto::GetTelemetryTypeTag() const
{
	return TelemetryTypeTag;
}

FText FTriggerMode_Auto::GetDisplayName() const
{
	return DisplayName.IsEmpty() ? LOCTEXT("AutoDisplayName", "Auto") : DisplayName;
}

#if WITH_GAMEPLAY_DEBUGGER
FString FTriggerMode_Auto::GetGameplayDebuggerInfo(
	const FEquipmentTriggerRuntimeState& State,
	FConstStructView ModeState,
	const double Now) const
{
	const FTriggerModeState_Auto* Typed = ModeState.GetPtr<FTriggerModeState_Auto>();
	const int32 SpoolPct = FMath::RoundToInt(GetNormalizedProgress(State, ModeState, Now) * 100.0f);
	return FString::Printf(
		TEXT("{grey}RPM: {white}%.0f  {grey}Spool: {white}%d%% (%s)  {grey}Shots: {white}%d"),
		RPM,
		SpoolPct,
		(Typed && Typed->bSpooling) ? TEXT("spooling") : TEXT("ready"),
		State.ShotsThisActivation);
}
#endif

#undef LOCTEXT_NAMESPACE
