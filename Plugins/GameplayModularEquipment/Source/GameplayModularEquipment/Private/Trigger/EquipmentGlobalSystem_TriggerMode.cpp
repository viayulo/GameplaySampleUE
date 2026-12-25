#include "Trigger/EquipmentGlobalSystem_TriggerMode.h"

#include "EquipmentComponent.h"
#include "EquipmentGlobalContext.h"
#include "EquipmentGameplayTags.h"
#include "EquipmentInstance.h"
#include "EquipmentManagerComponent.h"
#include "Trigger/EquipmentComponent_TriggerMode.h"
#include "Trigger/EquipmentTriggerMode.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(EquipmentGlobalSystem_TriggerMode)

namespace UE::Equipment::Trigger::Private
{
	static void ClearTriggerInputTransientState(const FEquipmentGlobalContext& Context)
	{
		if (FComponentLocalState_TriggerMode* LocalState = Context.GetLocalState<FComponentLocalState_TriggerMode>())
		{
			LocalState->Runtime.bTriggerHeld = false;
			LocalState->Runtime.BufferedPressTime = -1.0;
			LocalState->Runtime.bReleaseBuffered = false;
		}
	}
} // namespace UE::Equipment::Trigger::Private

const UScriptStruct* UEquipmentGlobalSystem_TriggerMode::GetTargetComponentType() const
{
	return FEquipmentComponent_TriggerMode::StaticStruct();
}

EEquipmentActionInputRole UEquipmentGlobalSystem_TriggerMode::GetActionInputRole(
	const FEquipmentGlobalContext& Context,
	const FConstStructView ComponentData,
	const FGameplayTag ActionTag, int32& OutInputPriority) const
{
	const auto* Data{ ComponentData.GetPtr<FEquipmentComponent>() };
	OutInputPriority = Data ? Data->InputPriority : 0;
	if (ActionTag == EquipmentTags::Action_CycleTriggerMode)
	{
		if (const FEquipmentComponent_TriggerMode* Comp{ ComponentData.GetPtr<FEquipmentComponent_TriggerMode>() })
		{
			if (Comp->SupportedModes.Num() > 1)
			{
				return EEquipmentActionInputRole::Consumer;
			}
		}
	}
	return EEquipmentActionInputRole::None;
}

EEquipmentInputNetPolicy UEquipmentGlobalSystem_TriggerMode::GetInputNetPolicy(
	const FConstStructView ComponentData,
	const FGameplayTag ActionTag) const
{
	// Mode switching has its own owner-predicted RPC path on UEquipmentManagerComponent (§7.4).
	return EEquipmentInputNetPolicy::LocalOnly;
}

void UEquipmentGlobalSystem_TriggerMode::OnSlotted(
	const FEquipmentGlobalContext& Context,
	const FConstStructView ComponentData) const
{
	const FEquipmentComponent_TriggerMode* Comp = ComponentData.GetPtr<FEquipmentComponent_TriggerMode>();
	if (!Comp || Comp->SupportedModes.IsEmpty())
	{
		return;
	}

	if (auto* RepState{ Context.EditReplicatedState<FComponentState_TriggerMode>() })
	{
		if (!Comp->SupportedModes.IsValidIndex(RepState->ActiveModeIndex))
		{
			RepState->ActiveModeIndex = FMath::Clamp(Comp->DefaultModeIndex, 0, Comp->SupportedModes.Num() - 1);
			Context.MarkReplicatedStateDirty();
		}
	}

	if (FComponentLocalState_TriggerMode* LocalState = Context.GetLocalState<FComponentLocalState_TriggerMode>())
	{
		const auto* RepState{ Context.GetReplicatedState<FComponentState_TriggerMode>() };
		const int32 ActiveIdx = RepState
			? FMath::Clamp(RepState->ActiveModeIndex, 0, Comp->SupportedModes.Num() - 1)
			: FMath::Clamp(Comp->DefaultModeIndex, 0, Comp->SupportedModes.Num() - 1);

		if (const FEquipmentTriggerMode* ActiveMode = Comp->GetModeAt(ActiveIdx))
		{
			(void)ActiveMode->EnsureModeStateInitialized(LocalState->Runtime);
		}
	}
}

void UEquipmentGlobalSystem_TriggerMode::OnUnequipBegin(
	const FEquipmentGlobalContext& Context,
	const FConstStructView ComponentData) const
{
	UE::Equipment::Trigger::Private::ClearTriggerInputTransientState(Context);
}

void UEquipmentGlobalSystem_TriggerMode::OnUnequipped(
	const FEquipmentGlobalContext& Context,
	const FConstStructView ComponentData) const
{
	UE::Equipment::Trigger::Private::ClearTriggerInputTransientState(Context);
}

void UEquipmentGlobalSystem_TriggerMode::OnUnslotted(
	const FEquipmentGlobalContext& Context,
	const FConstStructView ComponentData) const
{
	UE::Equipment::Trigger::Private::ClearTriggerInputTransientState(Context);
}

void UEquipmentGlobalSystem_TriggerMode::OnOwnerControllerChanged(
	const FEquipmentGlobalContext& Context, const FConstStructView ComponentData) const
{
	if (FComponentLocalState_TriggerMode* LocalState{ Context.GetLocalState<FComponentLocalState_TriggerMode>() })
	{
		// Preserve weapon cadence, but do not transfer held, buffered or charged input.
		LocalState->Runtime.ResetForModeSwitch();
	}
}

void UEquipmentGlobalSystem_TriggerMode::OnActionInput(
	const FEquipmentGlobalContext& Context,
	const FConstStructView ComponentData,
	const FGameplayTag ActionTag,
	const EEquipmentInputEvent InputEvent) const
{
	if (ActionTag == EquipmentTags::Action_CycleTriggerMode
		&& InputEvent == EEquipmentInputEvent::Pressed
		&& Context.Manager)
	{
		(void)Context.Manager->RequestCycleTriggerMode(&Context.Instance, Context.ComponentIndex);
	}
}

#if WITH_GAMEPLAY_DEBUGGER
FString UEquipmentGlobalSystem_TriggerMode::DescribeIntegration(const FEquipmentGlobalDebugContext& Context, FConstStructView Config) const
{
	const auto& Settings{ Config.Get<FEquipmentComponent_TriggerMode>() };
	const FComponentState_TriggerMode* RepState = Context.GetReplicatedState<FComponentState_TriggerMode>();
	const FComponentLocalState_TriggerMode* LocalState = Context.GetLocalState<FComponentLocalState_TriggerMode>();

	int32 ActiveIndex = RepState ? RepState->ActiveModeIndex : Settings.DefaultModeIndex;
	bool bPredicted = false;
	uint16 PredictedReqId = 0;

	if (!Context.bIsServerView && Context.Manager)
	{
		ActiveIndex = Context.Manager->GetEffectiveTriggerModeIndex(&Context.Instance, Context.ComponentIndex);
		bPredicted = Context.Manager->HasPredictedTriggerMode(&Context.Instance, Context.ComponentIndex, &PredictedReqId);
	}

	const FEquipmentTriggerMode* Mode = Settings.GetModeAt(ActiveIndex);
	if (!Mode)
	{
		return FString::Printf(
			TEXT("{red}Invalid ModeIdx=%d {grey}(Supported=%d%s)"),
			ActiveIndex,
			Settings.SupportedModes.Num(),
			RepState ? TEXT("") : TEXT(", RepState=null"));
	}

	const FEquipmentTriggerRuntimeState EmptyRuntime;
	const FEquipmentTriggerRuntimeState& Runtime = LocalState ? LocalState->Runtime : EmptyRuntime;
	const FConstStructView ModeStateView = Runtime.ModeState.IsValid()
		? FConstStructView(Runtime.ModeState.GetScriptStruct(), Runtime.ModeState.GetMemory())
		: FConstStructView();

	const float Progress = Mode->GetNormalizedProgress(Runtime, ModeStateView, Context.ServerWorldTime);
	const int32 ProgressPct = FMath::Clamp(FMath::RoundToInt(Progress * 100.0f), 0, 100);
	const double NextFireDelta = Runtime.NextTriggerTime - Context.ServerWorldTime;
	const FGameplayTag TelemetryTag = Mode->GetTelemetryTypeTag();

	FString Output = FString::Printf(
		TEXT("{grey}Mode: {white}[%d] %s%s  {grey}Telemetry: {white}%s  {grey}Progress: {white}%d%%\n"
			"{grey}NextFireDelta: {white}%.3fs  {grey}Held: {white}%s  {grey}BufPress: {white}%s  {grey}BufRel: {white}%s"),
		ActiveIndex,
		*Mode->GetDisplayName().ToString(),
		bPredicted ? *FString::Printf(TEXT(" {yellow}<PREDICTED req %u>"), PredictedReqId) : TEXT(""),
		TelemetryTag.IsValid() ? *TelemetryTag.ToString() : TEXT("None"),
		ProgressPct,
		NextFireDelta,
		Runtime.bTriggerHeld ? TEXT("true") : TEXT("false"),
		(Runtime.BufferedPressTime >= 0.0) ? TEXT("true") : TEXT("false"),
		Runtime.bReleaseBuffered ? TEXT("true") : TEXT("false"));

	const FString ModeDetails = Mode->GetGameplayDebuggerInfo(Runtime, ModeStateView, Context.ServerWorldTime);
	if (!ModeDetails.IsEmpty())
	{
		TArray<FString> ModeLines;
		ModeDetails.ParseIntoArrayLines(ModeLines, /*CullEmpty=*/false);
		for (const FString& Line : ModeLines)
		{
			Output += TEXT("\n  ") + Line;
		}
	}

	return Output;
}
#endif
