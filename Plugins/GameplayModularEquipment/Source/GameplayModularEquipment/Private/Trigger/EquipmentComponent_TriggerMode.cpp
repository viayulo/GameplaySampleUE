#include "Trigger/EquipmentComponent_TriggerMode.h"

#if WITH_EDITOR
#include "Misc/DataValidation.h"
#endif

#include UE_INLINE_GENERATED_CPP_BY_NAME(EquipmentComponent_TriggerMode)

FEquipmentTriggerOutput FEquipmentComponent_TriggerMode::Evaluate(const FEquipmentTriggerMode& Mode,
	FEquipmentTriggerRuntimeState& State, const FEquipmentTriggerInput& Input)
{
	using EStep = EEquipmentTriggerStep;
	if (Input.Step != EStep::Cancel && Input.Step != EStep::Result && Input.Step != EStep::ClearHeld
		&& State.NextTriggerTime > Input.Now && State.NextTriggerTime - Input.Now <= Input.Tolerance)
	{
		State.NextTriggerTime = Input.Now;
	}
	FEquipmentTriggerOutput Out;
	Out.PreviousDeadline = State.NextTriggerTime;
	const FEquipmentTriggerContext Context{ State, Mode.EnsureModeStateInitialized(State), Input.Now,
		Input.TriggerRate, Input.ChargeRate, Input.Tags };
	switch (Input.Step)
	{
	case EStep::Press: Out.Event = Mode.OnPress(Context); break;
	case EStep::Release: Out.Event = Mode.OnRelease(Context); break;
	case EStep::Elapsed: Out.Event = Mode.OnWaitElapsed(Context); break;
	case EStep::Result: Out.Event = Mode.OnTriggerResult(Context, Input.bSucceeded); break;
	case EStep::Cancel: Out.Event = Mode.OnCancel(Context); break;
	case EStep::ClearHeld: State.bTriggerHeld = false; break;
	}
	Out.NextDeadline = State.NextTriggerTime;
	return Out;
}

const FEquipmentTriggerMode* FEquipmentComponent_TriggerMode::GetModeAt(const int32 Index) const
{
	if (!SupportedModes.IsValidIndex(Index) || !SupportedModes[Index].IsValid())
	{
		return nullptr;
	}
	return SupportedModes[Index].GetPtr<FEquipmentTriggerMode>();
}

#if WITH_EDITOR
void FEquipmentComponent_TriggerMode::ValidateComponent(
	const int32 ComponentIndex,
	FDataValidationContext& Context) const
{
	if (SupportedModes.IsEmpty())
	{
		Context.AddError(FText::Format(
			NSLOCTEXT("EquipmentTrigger", "EmptySupportedModes", "Component[{0}] (TriggerMode): SupportedModes must contain at least one mode."),
			FText::AsNumber(ComponentIndex)));
		return;
	}

	if (!SupportedModes.IsValidIndex(DefaultModeIndex))
	{
		Context.AddError(FText::Format(
			NSLOCTEXT("EquipmentTrigger", "InvalidDefaultMode", "Component[{0}] (TriggerMode): DefaultModeIndex ({1}) is out of range [0, {2})."),
			FText::AsNumber(ComponentIndex),
			FText::AsNumber(DefaultModeIndex),
			FText::AsNumber(SupportedModes.Num())));
	}

	for (int32 ModeIdx = 0; ModeIdx < SupportedModes.Num(); ++ModeIdx)
	{
		if (!SupportedModes[ModeIdx].IsValid())
		{
			Context.AddError(FText::Format(
				NSLOCTEXT("EquipmentTrigger", "NullModeEntry", "Component[{0}] (TriggerMode): SupportedModes[{1}] is empty/unset."),
				FText::AsNumber(ComponentIndex),
				FText::AsNumber(ModeIdx)));
		}
	}
}
#endif
