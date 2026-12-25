#include "Trigger/TriggerMode_ChargeAndWaitForRelease.h"

#include "Trigger/EquipmentTriggerScheduler.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(TriggerMode_ChargeAndWaitForRelease)

#define LOCTEXT_NAMESPACE "CommonEquipmentTrigger"

FEquipmentTriggerEvent FTriggerMode_ChargeAndWaitForRelease::OnPress(const FEquipmentTriggerContext& Context) const
{
	if (!FEquipmentTriggerScheduler::CanTriggerAt(Context.State, Context.Now))
	{
		return FEquipmentTriggerEvent::MakeBlocked();
	}

	FTriggerModeState_ChargeAndWait* ModeState = Context.GetModeState<FTriggerModeState_ChargeAndWait>();
	Context.State.bTriggerHeld = true;

	if (ModeState)
	{
		ModeState->bCharging = true;
		ModeState->ChargeStartTime = Context.Now;
		ModeState->bChargeReady = (ChargeDuration <= KINDA_SMALL_NUMBER);
	}

	if (ChargeDuration <= KINDA_SMALL_NUMBER)
	{
		return FEquipmentTriggerEvent::MakeChargeReady(ChargeReadyEventTag, 1.0f);
	}

	return FEquipmentTriggerEvent::MakeWaitUntil(Context.Now + static_cast<double>(Context.ScaleDuration(ChargeDuration)));
}

FEquipmentTriggerEvent FTriggerMode_ChargeAndWaitForRelease::OnWaitElapsed(const FEquipmentTriggerContext& Context) const
{
	FTriggerModeState_ChargeAndWait* ModeState = Context.GetModeState<FTriggerModeState_ChargeAndWait>();
	if (!ModeState || !ModeState->bCharging)
	{
		return FEquipmentTriggerEvent::MakeComplete();
	}

	const double Elapsed = Context.Now - ModeState->ChargeStartTime;
	if ((Elapsed + static_cast<double>(ServerChargeGraceSeconds)) >= static_cast<double>(Context.ScaleDuration(ChargeDuration)))
	{
		ModeState->bChargeReady = true;
		return FEquipmentTriggerEvent::MakeChargeReady(ChargeReadyEventTag, 1.0f);
	}

	return FEquipmentTriggerEvent::MakeWaitUntil(ModeState->ChargeStartTime + static_cast<double>(Context.ScaleDuration(ChargeDuration)));
}

FEquipmentTriggerEvent FTriggerMode_ChargeAndWaitForRelease::OnRelease(const FEquipmentTriggerContext& Context) const
{
	Context.State.bTriggerHeld = false;
	FTriggerModeState_ChargeAndWait* ModeState = Context.GetModeState<FTriggerModeState_ChargeAndWait>();
	if (!ModeState || (!ModeState->bCharging && !ModeState->bChargeReady))
	{
		return FEquipmentTriggerEvent::MakeComplete();
	}

	const double Elapsed = Context.Now - ModeState->ChargeStartTime;
	const bool bReadyWithGrace = ModeState->bChargeReady
		|| ((Elapsed + static_cast<double>(ServerChargeGraceSeconds)) >= static_cast<double>(Context.ScaleDuration(ChargeDuration)));

	ModeState->bCharging = false;
	ModeState->bChargeReady = false;

	if (bReadyWithGrace)
	{
		return FEquipmentTriggerEvent::MakeTrigger(1, 1.0f, false, TriggerEventTag);
	}

	return FEquipmentTriggerEvent::MakeFailed(ChargeFailedEventTag);
}

FEquipmentTriggerEvent FTriggerMode_ChargeAndWaitForRelease::OnTriggerResult(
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

FEquipmentTriggerEvent FTriggerMode_ChargeAndWaitForRelease::OnCancel(const FEquipmentTriggerContext& Context) const
{
	Context.State.bTriggerHeld = false;
	bool bWasCharging = false;
	if (FTriggerModeState_ChargeAndWait* ModeState = Context.GetModeState<FTriggerModeState_ChargeAndWait>())
	{
		bWasCharging = ModeState->bCharging || ModeState->bChargeReady;
		ModeState->bCharging = false;
		ModeState->bChargeReady = false;
	}
	return bWasCharging ? FEquipmentTriggerEvent::MakeFailed(ChargeFailedEventTag) : FEquipmentTriggerEvent::MakeComplete();
}

const UScriptStruct* FTriggerMode_ChargeAndWaitForRelease::GetModeStateType() const
{
	return FTriggerModeState_ChargeAndWait::StaticStruct();
}

float FTriggerMode_ChargeAndWaitForRelease::GetNormalizedProgress(
	const FEquipmentTriggerRuntimeState& State,
	FConstStructView ModeState,
	const double Now) const
{
	const FTriggerModeState_ChargeAndWait* Typed = ModeState.GetPtr<FTriggerModeState_ChargeAndWait>();
	if (!Typed)
	{
		return 0.0f;
	}
	if (Typed->bChargeReady)
	{
		return 1.0f;
	}
	if (!Typed->bCharging)
	{
		return 0.0f;
	}
	if (ChargeDuration <= KINDA_SMALL_NUMBER)
	{
		return 1.0f;
	}
	return FMath::Clamp(static_cast<float>((Now - Typed->ChargeStartTime) / static_cast<double>(ChargeDuration)), 0.0f, 1.0f);
}

FGameplayTag FTriggerMode_ChargeAndWaitForRelease::GetTelemetryTypeTag() const
{
	return TelemetryTypeTag;
}

FText FTriggerMode_ChargeAndWaitForRelease::GetDisplayName() const
{
	return DisplayName.IsEmpty() ? LOCTEXT("ChargeWaitDisplayName", "Charge & Wait") : DisplayName;
}

#if WITH_GAMEPLAY_DEBUGGER
FString FTriggerMode_ChargeAndWaitForRelease::GetGameplayDebuggerInfo(
	const FEquipmentTriggerRuntimeState& State,
	FConstStructView ModeState,
	const double Now) const
{
	const FTriggerModeState_ChargeAndWait* Typed = ModeState.GetPtr<FTriggerModeState_ChargeAndWait>();
	const int32 ChargePct = FMath::RoundToInt(GetNormalizedProgress(State, ModeState, Now) * 100.0f);
	return FString::Printf(
		TEXT("{grey}Charge: {white}%d%%  {grey}Duration: {white}%.2fs  {grey}Ready: {white}%s  {grey}Grace: {white}%.0fms"),
		ChargePct,
		ChargeDuration,
		(Typed && Typed->bChargeReady) ? TEXT("true") : TEXT("false"),
		ServerChargeGraceSeconds * 1000.0f);
}
#endif

#undef LOCTEXT_NAMESPACE
