#include "Trigger/TriggerMode_Instant.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(TriggerMode_Instant)

#define LOCTEXT_NAMESPACE "EquipmentTriggerMode"

FEquipmentTriggerEvent FTriggerMode_Instant::OnPress(const FEquipmentTriggerContext& Context) const
{
	Context.State.bTriggerHeld = true;
	Context.State.LastTriggerTime = Context.Now;
	++Context.State.ShotsThisActivation;
	return FEquipmentTriggerEvent::MakeTrigger(
		/*InShotCount=*/1,
		/*InNormalizedPower=*/1.0f,
		/*bInBypassCadence=*/true,
		TriggerEventTag);
}

FEquipmentTriggerEvent FTriggerMode_Instant::OnRelease(const FEquipmentTriggerContext& Context) const
{
	Context.State.bTriggerHeld = false;
	return FEquipmentTriggerEvent::MakeComplete();
}

FEquipmentTriggerEvent FTriggerMode_Instant::OnTriggerResult(
	const FEquipmentTriggerContext& Context,
	const bool bPrerequisitesPassed) const
{
	return FEquipmentTriggerEvent::MakeComplete();
}

FEquipmentTriggerEvent FTriggerMode_Instant::OnCancel(const FEquipmentTriggerContext& Context) const
{
	Context.State.bTriggerHeld = false;
	return FEquipmentTriggerEvent::MakeComplete();
}

FGameplayTag FTriggerMode_Instant::GetTelemetryTypeTag() const
{
	return TelemetryTypeTag;
}

FText FTriggerMode_Instant::GetDisplayName() const
{
	return DisplayName.IsEmpty() ? LOCTEXT("InstantDisplayName", "Instant") : DisplayName;
}

#if WITH_GAMEPLAY_DEBUGGER
FString FTriggerMode_Instant::GetGameplayDebuggerInfo(
	const FEquipmentTriggerRuntimeState& State,
	FConstStructView ModeState,
	double Now) const
{
	return FString::Printf(
		TEXT("{green}Instant {grey}(BypassCadence=true, LastFireAgo=%.2fs)"),
		(State.LastTriggerTime >= 0.0) ? FMath::Max(0.0, Now - State.LastTriggerTime) : -1.0);
}
#endif

#undef LOCTEXT_NAMESPACE
