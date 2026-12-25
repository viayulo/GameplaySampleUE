#include "Trigger/TriggerMode_Burst.h"

#include "Trigger/EquipmentTriggerScheduler.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(TriggerMode_Burst)

#define LOCTEXT_NAMESPACE "CommonEquipmentTrigger"

FEquipmentTriggerEvent FTriggerMode_Burst::OnPress(const FEquipmentTriggerContext& Context) const
{
	FTriggerModeState_Burst* ModeState = Context.GetModeState<FTriggerModeState_Burst>();
	Context.State.bTriggerHeld = true;
	const int32 TotalRounds = FMath::Max(1, BurstRounds);

	if (ModeState && ModeState->bInBurst)
	{
		if (bAllowBurstBuffer && (Context.State.NextTriggerTime - Context.Now) <= static_cast<double>(BurstBufferWindow))
		{
			Context.State.BufferedPressTime = Context.Now;
		}
		return FEquipmentTriggerEvent::MakeNone();
	}

	if (!FEquipmentTriggerScheduler::CanTriggerAt(Context.State, Context.Now))
	{
		if (bAllowBurstBuffer && BurstBufferWindow > 0.0f && (Context.State.NextTriggerTime - Context.Now) <= static_cast<double>(BurstBufferWindow))
		{
			Context.State.BufferedPressTime = Context.Now;
			return FEquipmentTriggerEvent::MakeWaitUntil(Context.State.NextTriggerTime);
		}
		return FEquipmentTriggerEvent::MakeBlocked();
	}

	if (ModeState)
	{
		if (CamMode == EEquipmentBurstCamMode::HKReset || ModeState->RemainingBurstRounds <= 0)
		{
			ModeState->RemainingBurstRounds = TotalRounds;
		}
		ModeState->bInBurst = true;
	}

	Context.State.BufferedPressTime = -1.0;
	FEquipmentTriggerScheduler::ResetAnchor(Context.State, Context.Now);
	return FEquipmentTriggerEvent::MakeTrigger(1, 1.0f, false, TriggerEventTag);
}

FEquipmentTriggerEvent FTriggerMode_Burst::OnRelease(const FEquipmentTriggerContext& Context) const
{
	Context.State.bTriggerHeld = false;
	FTriggerModeState_Burst* ModeState = Context.GetModeState<FTriggerModeState_Burst>();

	if (ModeState && ModeState->bInBurst)
	{
		if (bInterruptible)
		{
			ModeState->bInBurst = false;
			if (CamMode == EEquipmentBurstCamMode::HKReset)
			{
				ModeState->RemainingBurstRounds = FMath::Max(1, BurstRounds);
			}
			return FEquipmentTriggerEvent::MakeComplete();
		}
		return FEquipmentTriggerEvent::MakeNone();
	}

	if (Context.State.BufferedPressTime >= 0.0)
	{
		return FEquipmentTriggerEvent::MakeNone();
	}

	return FEquipmentTriggerEvent::MakeComplete();
}

FEquipmentTriggerEvent FTriggerMode_Burst::OnWaitElapsed(const FEquipmentTriggerContext& Context) const
{
	FTriggerModeState_Burst* ModeState = Context.GetModeState<FTriggerModeState_Burst>();
	const int32 TotalRounds = FMath::Max(1, BurstRounds);

	if (ModeState && ModeState->bInBurst)
	{
		if (bInterruptible && !Context.State.bTriggerHeld)
		{
			ModeState->bInBurst = false;
			if (CamMode == EEquipmentBurstCamMode::HKReset)
			{
				ModeState->RemainingBurstRounds = TotalRounds;
			}
			return FEquipmentTriggerEvent::MakeComplete();
		}
		return FEquipmentTriggerEvent::MakeTrigger(1, 1.0f, false, TriggerEventTag);
	}

	if (bAllowBurstBuffer
		&& Context.State.BufferedPressTime >= 0.0
		&& FEquipmentTriggerScheduler::CanTriggerAt(Context.State, Context.Now))
	{
		Context.State.BufferedPressTime = -1.0;
		if (ModeState)
		{
			if (CamMode == EEquipmentBurstCamMode::HKReset || ModeState->RemainingBurstRounds <= 0)
			{
				ModeState->RemainingBurstRounds = TotalRounds;
			}
			ModeState->bInBurst = true;
		}
		FEquipmentTriggerScheduler::ResetAnchor(Context.State, Context.Now);
		return FEquipmentTriggerEvent::MakeTrigger(1, 1.0f, false, TriggerEventTag);
	}

	Context.State.BufferedPressTime = -1.0;
	return FEquipmentTriggerEvent::MakeComplete();
}

FEquipmentTriggerEvent FTriggerMode_Burst::OnTriggerResult(
	const FEquipmentTriggerContext& Context,
	const bool bPrerequisitesPassed) const
{
	FTriggerModeState_Burst* ModeState = Context.GetModeState<FTriggerModeState_Burst>();
	if (!bPrerequisitesPassed)
	{
		// Do NOT decrement RemainingBurstRounds on prerequisite failure (§7.3).
		if (ModeState)
		{
			ModeState->bInBurst = false;
		}
		return FEquipmentTriggerEvent::MakeFailed();
	}

	Context.State.LastTriggerTime = Context.Now;
	++Context.State.ShotsThisActivation;

	const double BurstInterval = FEquipmentTriggerScheduler::RpmToInterval(Context.ScaleRPM(BurstRPM));
	if (ModeState)
	{
		ModeState->RemainingBurstRounds = FMath::Max(0, ModeState->RemainingBurstRounds - 1);
		if (ModeState->RemainingBurstRounds <= 0)
		{
			ModeState->bInBurst = false;
			Context.State.NextTriggerTime = Context.Now + static_cast<double>(BurstCooldown) / Context.TriggerRateMultiplier;
			if (bAllowBurstBuffer && Context.State.BufferedPressTime >= 0.0)
			{
				return FEquipmentTriggerEvent::MakeWaitUntil(Context.State.NextTriggerTime);
			}
			return FEquipmentTriggerEvent::MakeComplete();
		}

		if (bInterruptible && !Context.State.bTriggerHeld)
		{
			ModeState->bInBurst = false;
			Context.State.NextTriggerTime = Context.Now + BurstInterval;
			if (CamMode == EEquipmentBurstCamMode::HKReset)
			{
				ModeState->RemainingBurstRounds = FMath::Max(1, BurstRounds);
			}
			return FEquipmentTriggerEvent::MakeComplete();
		}

		Context.State.NextTriggerTime = (Context.State.NextTriggerTime > Context.Now - BurstInterval)
			? (Context.State.NextTriggerTime + BurstInterval)
			: (Context.Now + BurstInterval);
		return FEquipmentTriggerEvent::MakeWaitUntil(Context.State.NextTriggerTime);
	}

	Context.State.NextTriggerTime = Context.Now + static_cast<double>(BurstCooldown) / Context.TriggerRateMultiplier;
	return FEquipmentTriggerEvent::MakeComplete();
}

FEquipmentTriggerEvent FTriggerMode_Burst::OnCancel(const FEquipmentTriggerContext& Context) const
{
	Context.State.bTriggerHeld = false;
	Context.State.BufferedPressTime = -1.0;
	if (FTriggerModeState_Burst* ModeState = Context.GetModeState<FTriggerModeState_Burst>())
	{
		ModeState->bInBurst = false;
		if (CamMode == EEquipmentBurstCamMode::HKReset)
		{
			ModeState->RemainingBurstRounds = FMath::Max(1, BurstRounds);
		}
	}
	return FEquipmentTriggerEvent::MakeComplete();
}

const UScriptStruct* FTriggerMode_Burst::GetModeStateType() const
{
	return FTriggerModeState_Burst::StaticStruct();
}

float FTriggerMode_Burst::GetNormalizedProgress(
	const FEquipmentTriggerRuntimeState& State,
	FConstStructView ModeState,
	double Now) const
{
	const FTriggerModeState_Burst* Typed = ModeState.GetPtr<FTriggerModeState_Burst>();
	const int32 Total = FMath::Max(1, BurstRounds);
	if (Typed && Typed->bInBurst)
	{
		const int32 FiredInBurst = Total - FMath::Clamp(Typed->RemainingBurstRounds, 0, Total);
		return FMath::Clamp(static_cast<float>(FiredInBurst) / static_cast<float>(Total), 0.0f, 1.0f);
	}
	return 0.0f;
}

FGameplayTag FTriggerMode_Burst::GetTelemetryTypeTag() const
{
	return TelemetryTypeTag;
}

FText FTriggerMode_Burst::GetDisplayName() const
{
	return DisplayName.IsEmpty() ? LOCTEXT("BurstDisplayName", "Burst") : DisplayName;
}

#if WITH_GAMEPLAY_DEBUGGER
FString FTriggerMode_Burst::GetGameplayDebuggerInfo(
	const FEquipmentTriggerRuntimeState& State,
	FConstStructView ModeState,
	double Now) const
{
	const FTriggerModeState_Burst* Typed = ModeState.GetPtr<FTriggerModeState_Burst>();
	return FString::Printf(
		TEXT("{grey}Remaining: {white}%d/%d  {grey}InBurst: {white}%s  {grey}Cam: {white}%s  {grey}Interruptible: {white}%s"),
		Typed ? Typed->RemainingBurstRounds : BurstRounds,
		BurstRounds,
		(Typed && Typed->bInBurst) ? TEXT("true") : TEXT("false"),
		(CamMode == EEquipmentBurstCamMode::HKReset) ? TEXT("HKReset") : TEXT("M16Cam"),
		bInterruptible ? TEXT("true") : TEXT("false"));
}
#endif

#undef LOCTEXT_NAMESPACE
