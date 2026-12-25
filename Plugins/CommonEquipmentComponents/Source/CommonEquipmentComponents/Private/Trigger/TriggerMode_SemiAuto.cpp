#include "Trigger/TriggerMode_SemiAuto.h"

#include "Trigger/EquipmentTriggerScheduler.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(TriggerMode_SemiAuto)

#define LOCTEXT_NAMESPACE "CommonEquipmentTrigger"

FEquipmentTriggerEvent FTriggerMode_SemiAuto::OnPress(const FEquipmentTriggerContext& Context) const
{
	FTriggerModeState_SemiAuto* ModeState = Context.GetModeState<FTriggerModeState_SemiAuto>();
	Context.State.bTriggerHeld = true;

	if (FEquipmentTriggerScheduler::CanTriggerAt(Context.State, Context.Now))
	{
		Context.State.BufferedPressTime = -1.0;
		if (ModeState)
		{
			ModeState->bAwaitingTriggerResult = true;
		}
		return FEquipmentTriggerEvent::MakeTrigger(1, 1.0f, false, TriggerEventTag);
	}

	if (PreInputBufferWindow > 0.0f && (Context.State.NextTriggerTime - Context.Now) <= static_cast<double>(PreInputBufferWindow))
	{
		Context.State.BufferedPressTime = Context.Now;
		return FEquipmentTriggerEvent::MakeWaitUntil(Context.State.NextTriggerTime);
	}

	return FEquipmentTriggerEvent::MakeBlocked();
}

FEquipmentTriggerEvent FTriggerMode_SemiAuto::OnRelease(const FEquipmentTriggerContext& Context) const
{
	Context.State.bTriggerHeld = false;
	if (Context.State.BufferedPressTime >= 0.0)
	{
		return FEquipmentTriggerEvent::MakeNone();
	}
	return FEquipmentTriggerEvent::MakeComplete();
}

FEquipmentTriggerEvent FTriggerMode_SemiAuto::OnWaitElapsed(const FEquipmentTriggerContext& Context) const
{
	FTriggerModeState_SemiAuto* ModeState = Context.GetModeState<FTriggerModeState_SemiAuto>();
	if (Context.State.BufferedPressTime >= 0.0
		&& PreInputBufferWindow > 0.0f
		&& (Context.Now - Context.State.BufferedPressTime) <= static_cast<double>(PreInputBufferWindow) + 0.05
		&& FEquipmentTriggerScheduler::CanTriggerAt(Context.State, Context.Now))
	{
		Context.State.BufferedPressTime = -1.0;
		if (ModeState)
		{
			ModeState->bAwaitingTriggerResult = true;
		}
		return FEquipmentTriggerEvent::MakeTrigger(1, 1.0f, false, TriggerEventTag);
	}

	Context.State.BufferedPressTime = -1.0;
	return FEquipmentTriggerEvent::MakeComplete();
}

FEquipmentTriggerEvent FTriggerMode_SemiAuto::OnTriggerResult(
	const FEquipmentTriggerContext& Context,
	const bool bPrerequisitesPassed) const
{
	if (FTriggerModeState_SemiAuto* ModeState = Context.GetModeState<FTriggerModeState_SemiAuto>())
	{
		ModeState->bAwaitingTriggerResult = false;
	}

	if (!bPrerequisitesPassed)
	{
		return FEquipmentTriggerEvent::MakeFailed();
	}

	Context.State.LastTriggerTime = Context.Now;
	Context.State.NextTriggerTime = Context.Now + FEquipmentTriggerScheduler::RpmToInterval(Context.ScaleRPM(MaxRPM));
	++Context.State.ShotsThisActivation;
	return FEquipmentTriggerEvent::MakeComplete();
}

FEquipmentTriggerEvent FTriggerMode_SemiAuto::OnCancel(const FEquipmentTriggerContext& Context) const
{
	Context.State.bTriggerHeld = false;
	Context.State.BufferedPressTime = -1.0;
	if (FTriggerModeState_SemiAuto* ModeState = Context.GetModeState<FTriggerModeState_SemiAuto>())
	{
		ModeState->bAwaitingTriggerResult = false;
	}
	return FEquipmentTriggerEvent::MakeComplete();
}

const UScriptStruct* FTriggerMode_SemiAuto::GetModeStateType() const
{
	return FTriggerModeState_SemiAuto::StaticStruct();
}

float FTriggerMode_SemiAuto::GetNormalizedProgress(
	const FEquipmentTriggerRuntimeState& State,
	FConstStructView ModeState,
	const double Now) const
{
	const double Interval = FEquipmentTriggerScheduler::RpmToInterval(MaxRPM);
	if (Interval <= KINDA_SMALL_NUMBER)
	{
		return 1.0f;
	}
	const double Remaining = FMath::Max(0.0, State.NextTriggerTime - Now);
	return FMath::Clamp(static_cast<float>(1.0 - (Remaining / Interval)), 0.0f, 1.0f);
}

FGameplayTag FTriggerMode_SemiAuto::GetTelemetryTypeTag() const
{
	return TelemetryTypeTag;
}

FText FTriggerMode_SemiAuto::GetDisplayName() const
{
	return DisplayName.IsEmpty() ? LOCTEXT("SemiAutoDisplayName", "Semi-Auto") : DisplayName;
}

#if WITH_GAMEPLAY_DEBUGGER
FString FTriggerMode_SemiAuto::GetGameplayDebuggerInfo(
	const FEquipmentTriggerRuntimeState& State,
	FConstStructView ModeState,
	const double Now) const
{
	const FTriggerModeState_SemiAuto* Typed = ModeState.GetPtr<FTriggerModeState_SemiAuto>();
	return FString::Printf(
		TEXT("{grey}MaxRPM: {white}%.0f  {grey}BufWin: {white}%.2fs  {grey}AwaitingResult: {white}%s"),
		MaxRPM,
		PreInputBufferWindow,
		(Typed && Typed->bAwaitingTriggerResult) ? TEXT("true") : TEXT("false"));
}
#endif

#undef LOCTEXT_NAMESPACE
