#include "Trigger/EquipmentTriggerMode.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(EquipmentTriggerMode)

FStructView FEquipmentTriggerMode::EnsureModeStateInitialized(FEquipmentTriggerRuntimeState& State) const
{
	const UScriptStruct* DesiredType = GetModeStateType();
	if (!DesiredType)
	{
		if (State.ModeState.IsValid())
		{
			State.ModeState.Reset();
		}
		return FStructView();
	}

	if (!ensureMsgf(DesiredType->IsChildOf(FEquipmentTriggerModeState::StaticStruct()),
		TEXT("Trigger mode state type '%s' must derive from FEquipmentTriggerModeState."),
		*DesiredType->GetName()))
	{
		return FStructView();
	}

	if (!State.ModeState.IsValid() || State.ModeState.GetScriptStruct() != DesiredType)
	{
		State.ModeState.InitializeAsScriptStruct(DesiredType);
	}

	return FStructView(State.ModeState.GetScriptStruct(), State.ModeState.GetMutableMemory());
}
