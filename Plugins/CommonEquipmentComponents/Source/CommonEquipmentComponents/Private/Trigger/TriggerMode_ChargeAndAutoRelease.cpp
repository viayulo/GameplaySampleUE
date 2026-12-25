#include "Trigger/TriggerMode_ChargeAndAutoRelease.h"

#include "Trigger/EquipmentTriggerScheduler.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(TriggerMode_ChargeAndAutoRelease)

#define LOCTEXT_NAMESPACE "CommonEquipmentTrigger"

FEquipmentTriggerEvent FTriggerMode_ChargeAndAutoRelease::OnPress(const FEquipmentTriggerContext& Context) const
{
	if (!FEquipmentTriggerScheduler::CanTriggerAt(Context.State, Context.Now))
	{
		return FEquipmentTriggerEvent::MakeBlocked();
	}

	FTriggerModeState_ChargeAndAutoRelease* ModeState = Context.GetModeState<FTriggerModeState_ChargeAndAutoRelease>();
	Context.State.bTriggerHeld = true;

	if (ChargeDuration <= KINDA_SMALL_NUMBER)
	{
		if (ModeState)
		{
			ModeState->bCharging = false;
		}
		return FEquipmentTriggerEvent::MakeTrigger(1, 1.0f, false, TriggerEventTag);
	}

	if (ModeState)
	{
		ModeState->bCharging = true;
		ModeState->ChargeStartTime = Context.Now;
	}

	return FEquipmentTriggerEvent::MakeWaitUntil(Context.Now + static_cast<double>(Context.ScaleDuration(ChargeDuration)));
}

FEquipmentTriggerEvent FTriggerMode_ChargeAndAutoRelease::OnWaitElapsed(const FEquipmentTriggerContext& Context) const
{
	FTriggerModeState_ChargeAndAutoRelease* ModeState = Context.GetModeState<FTriggerModeState_ChargeAndAutoRelease>();
	if (!ModeState || !ModeState->bCharging)
	{
		return FEquipmentTriggerEvent::MakeComplete();
	}

	const double Elapsed = Context.Now - ModeState->ChargeStartTime;
	if ((Elapsed + 1e-6) >= static_cast<double>(Context.ScaleDuration(ChargeDuration)))
	{
		ModeState->bCharging = false;
		return FEquipmentTriggerEvent::MakeTrigger(1, 1.0f, false, TriggerEventTag);
	}

	return FEquipmentTriggerEvent::MakeWaitUntil(ModeState->ChargeStartTime + static_cast<double>(Context.ScaleDuration(ChargeDuration)));
}

FEquipmentTriggerEvent FTriggerMode_ChargeAndAutoRelease::OnRelease(const FEquipmentTriggerContext& Context) const
{
	Context.State.bTriggerHeld = false;
	FTriggerModeState_ChargeAndAutoRelease* ModeState = Context.GetModeState<FTriggerModeState_ChargeAndAutoRelease>();
	if (!ModeState || !ModeState->bCharging)
	{
		return FEquipmentTriggerEvent::MakeComplete();
	}

	const FConstStructView View(Context.ModeState.GetScriptStruct(), Context.ModeState.GetMemory());
	const float Ratio = GetNormalizedProgress(Context.State, View, ModeState->ChargeStartTime + (Context.Now - ModeState->ChargeStartTime) * Context.ChargeRateMultiplier);
	ModeState->bCharging = false;

	if (bAllowPartialTrigger && Ratio >= MinChargeRatio)
	{
		return FEquipmentTriggerEvent::MakeTrigger(1, Ratio, false, TriggerEventTag);
	}

	return FEquipmentTriggerEvent::MakeFailed(ChargeFailedEventTag);
}

FEquipmentTriggerEvent FTriggerMode_ChargeAndAutoRelease::OnTriggerResult(
	const FEquipmentTriggerContext& Context,
	const bool bPrerequisitesPassed) const
{
	if (!bPrerequisitesPassed)
	{
		return FEquipmentTriggerEvent::MakeFailed();
	}

	Context.State.LastTriggerTime = Context.Now;
	Context.State.NextTriggerTime = Context.Now + static_cast<double>(PostTriggerCooldown);
	++Context.State.ShotsThisActivation;
	return FEquipmentTriggerEvent::MakeComplete();
}

FEquipmentTriggerEvent FTriggerMode_ChargeAndAutoRelease::OnCancel(const FEquipmentTriggerContext& Context) const
{
	Context.State.bTriggerHeld = false;
	bool bWasCharging = false;
	if (FTriggerModeState_ChargeAndAutoRelease* ModeState = Context.GetModeState<FTriggerModeState_ChargeAndAutoRelease>())
	{
		bWasCharging = ModeState->bCharging;
		ModeState->bCharging = false;
	}
	return bWasCharging ? FEquipmentTriggerEvent::MakeFailed(ChargeFailedEventTag) : FEquipmentTriggerEvent::MakeComplete();
}

const UScriptStruct* FTriggerMode_ChargeAndAutoRelease::GetModeStateType() const
{
	return FTriggerModeState_ChargeAndAutoRelease::StaticStruct();
}

float FTriggerMode_ChargeAndAutoRelease::GetNormalizedProgress(
	const FEquipmentTriggerRuntimeState& State,
	FConstStructView ModeState,
	const double Now) const
{
	const FTriggerModeState_ChargeAndAutoRelease* Typed = ModeState.GetPtr<FTriggerModeState_ChargeAndAutoRelease>();
	if (!Typed || !Typed->bCharging)
	{
		return 0.0f;
	}
	if (ChargeDuration <= KINDA_SMALL_NUMBER)
	{
		return 1.0f;
	}
	return FMath::Clamp(static_cast<float>((Now - Typed->ChargeStartTime) / static_cast<double>(ChargeDuration)), 0.0f, 1.0f);
}

FGameplayTag FTriggerMode_ChargeAndAutoRelease::GetTelemetryTypeTag() const
{
	return TelemetryTypeTag;
}

FText FTriggerMode_ChargeAndAutoRelease::GetDisplayName() const
{
	return DisplayName.IsEmpty() ? LOCTEXT("ChargeAutoDisplayName", "Charge & Auto-Release") : DisplayName;
}

#if WITH_GAMEPLAY_DEBUGGER
FString FTriggerMode_ChargeAndAutoRelease::GetGameplayDebuggerInfo(
	const FEquipmentTriggerRuntimeState& State,
	FConstStructView ModeState,
	const double Now) const
{
	const int32 ChargePct = FMath::RoundToInt(GetNormalizedProgress(State, ModeState, Now) * 100.0f);
	return FString::Printf(
		TEXT("{grey}Charge: {white}%d%%  {grey}Duration: {white}%.2fs  {grey}Partial: {white}%s (min=%.0f%%)"),
		ChargePct,
		ChargeDuration,
		bAllowPartialTrigger ? TEXT("true") : TEXT("false"),
		MinChargeRatio * 100.0f);
}
#endif

#undef LOCTEXT_NAMESPACE
