#include "Trigger/TriggerMode_Binary.h"

#include "Trigger/EquipmentTriggerScheduler.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(TriggerMode_Binary)

#define LOCTEXT_NAMESPACE "CommonEquipmentTrigger"

FEquipmentTriggerEvent FTriggerMode_Binary::OnPress(const FEquipmentTriggerContext& Context) const
{
	FTriggerModeState_Binary* ModeState = Context.GetModeState<FTriggerModeState_Binary>();
	Context.State.bTriggerHeld = true;
	Context.State.bReleaseBuffered = false;

	if (FEquipmentTriggerScheduler::CanTriggerAt(Context.State, Context.Now))
	{
		if (ModeState)
		{
			ModeState->bAwaitingPressResult = true;
			ModeState->bAwaitingReleaseResult = false;
		}
		return FEquipmentTriggerEvent::MakeTrigger(1, 1.0f, false, TriggerEventTag);
	}

	return FEquipmentTriggerEvent::MakeWaitForRelease();
}

FEquipmentTriggerEvent FTriggerMode_Binary::OnRelease(const FEquipmentTriggerContext& Context) const
{
	FTriggerModeState_Binary* ModeState = Context.GetModeState<FTriggerModeState_Binary>();
	Context.State.bTriggerHeld = false;

	if (FEquipmentTriggerScheduler::CanTriggerAt(Context.State, Context.Now))
	{
		Context.State.bReleaseBuffered = false;
		if (ModeState)
		{
			ModeState->bAwaitingPressResult = false;
			ModeState->bAwaitingReleaseResult = true;
		}
		return FEquipmentTriggerEvent::MakeTrigger(1, 1.0f, false, TriggerEventTag);
	}

	// Binary trigger always buffers release during cooldown (§7.3).
	Context.State.bReleaseBuffered = true;
	return FEquipmentTriggerEvent::MakeWaitUntil(Context.State.NextTriggerTime);
}

FEquipmentTriggerEvent FTriggerMode_Binary::OnWaitElapsed(const FEquipmentTriggerContext& Context) const
{
	FTriggerModeState_Binary* ModeState = Context.GetModeState<FTriggerModeState_Binary>();
	if (Context.State.bReleaseBuffered && FEquipmentTriggerScheduler::CanTriggerAt(Context.State, Context.Now))
	{
		Context.State.bReleaseBuffered = false;
		if (ModeState)
		{
			ModeState->bAwaitingPressResult = false;
			ModeState->bAwaitingReleaseResult = true;
		}
		return FEquipmentTriggerEvent::MakeTrigger(1, 1.0f, false, TriggerEventTag);
	}

	return FEquipmentTriggerEvent::MakeComplete();
}

FEquipmentTriggerEvent FTriggerMode_Binary::OnTriggerResult(
	const FEquipmentTriggerContext& Context,
	const bool bPrerequisitesPassed) const
{
	FTriggerModeState_Binary* ModeState = Context.GetModeState<FTriggerModeState_Binary>();
	const bool bWasPressEdge = ModeState && ModeState->bAwaitingPressResult;
	if (ModeState)
	{
		ModeState->bAwaitingPressResult = false;
		ModeState->bAwaitingReleaseResult = false;
	}

	if (!bPrerequisitesPassed)
	{
		return FEquipmentTriggerEvent::MakeFailed();
	}

	Context.State.LastTriggerTime = Context.Now;
	Context.State.NextTriggerTime = Context.Now + FEquipmentTriggerScheduler::RpmToInterval(Context.ScaleRPM(MaxRPM));
	++Context.State.ShotsThisActivation;

	if (bWasPressEdge && Context.State.bTriggerHeld)
	{
		return FEquipmentTriggerEvent::MakeWaitForRelease();
	}

	return FEquipmentTriggerEvent::MakeComplete();
}

FEquipmentTriggerEvent FTriggerMode_Binary::OnCancel(const FEquipmentTriggerContext& Context) const
{
	Context.State.bTriggerHeld = false;
	Context.State.bReleaseBuffered = false;
	if (FTriggerModeState_Binary* ModeState = Context.GetModeState<FTriggerModeState_Binary>())
	{
		ModeState->bAwaitingPressResult = false;
		ModeState->bAwaitingReleaseResult = false;
	}
	return FEquipmentTriggerEvent::MakeComplete();
}

const UScriptStruct* FTriggerMode_Binary::GetModeStateType() const
{
	return FTriggerModeState_Binary::StaticStruct();
}

float FTriggerMode_Binary::GetNormalizedProgress(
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

FGameplayTag FTriggerMode_Binary::GetTelemetryTypeTag() const
{
	return TelemetryTypeTag;
}

FText FTriggerMode_Binary::GetDisplayName() const
{
	return DisplayName.IsEmpty() ? LOCTEXT("BinaryDisplayName", "Binary") : DisplayName;
}

#if WITH_GAMEPLAY_DEBUGGER
FString FTriggerMode_Binary::GetGameplayDebuggerInfo(
	const FEquipmentTriggerRuntimeState& State,
	FConstStructView ModeState,
	double Now) const
{
	return FString::Printf(
		TEXT("{grey}MaxRPM: {white}%.0f  {grey}BufferedRelease: {white}%s  {grey}Held: {white}%s"),
		MaxRPM,
		State.bReleaseBuffered ? TEXT("true") : TEXT("false"),
		State.bTriggerHeld ? TEXT("true") : TEXT("false"));
}
#endif

#undef LOCTEXT_NAMESPACE
