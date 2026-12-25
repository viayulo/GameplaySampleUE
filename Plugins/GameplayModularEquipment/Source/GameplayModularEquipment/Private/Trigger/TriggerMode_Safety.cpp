#include "Trigger/TriggerMode_Safety.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(TriggerMode_Safety)

#define LOCTEXT_NAMESPACE "EquipmentTriggerMode"

FEquipmentTriggerEvent FTriggerMode_Safety::OnPress(const FEquipmentTriggerContext& Context) const
{
	Context.State.bTriggerHeld = true;
	return FEquipmentTriggerEvent::MakeBlocked(BlockedEventTag);
}

FEquipmentTriggerEvent FTriggerMode_Safety::OnRelease(const FEquipmentTriggerContext& Context) const
{
	Context.State.bTriggerHeld = false;
	return FEquipmentTriggerEvent::MakeComplete();
}

FEquipmentTriggerEvent FTriggerMode_Safety::OnCancel(const FEquipmentTriggerContext& Context) const
{
	Context.State.bTriggerHeld = false;
	return FEquipmentTriggerEvent::MakeComplete();
}

FGameplayTag FTriggerMode_Safety::GetTelemetryTypeTag() const
{
	return TelemetryTypeTag;
}

FText FTriggerMode_Safety::GetDisplayName() const
{
	return DisplayName.IsEmpty() ? LOCTEXT("SafetyDisplayName", "Safety") : DisplayName;
}

#if WITH_GAMEPLAY_DEBUGGER
FString FTriggerMode_Safety::GetGameplayDebuggerInfo(
	const FEquipmentTriggerRuntimeState& State,
	FConstStructView ModeState,
	double Now) const
{
	return FString::Printf(
		TEXT("{red}SAFETY LOCKED {grey}(BlockedTag=%s)"),
		BlockedEventTag.IsValid() ? *BlockedEventTag.ToString() : TEXT("None"));
}
#endif

#undef LOCTEXT_NAMESPACE
