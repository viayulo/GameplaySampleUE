#pragma once

#include "GameplayTagContainer.h"
#include "StructUtils/StructView.h"
#include "Trigger/EquipmentTriggerTypes.h"

#include "EquipmentTriggerMode.generated.h"

#define UE_API GAMEPLAYMODULAREQUIPMENT_API

/**
 * Immutable strategy base struct defining trigger evaluation without mutable instance state.
 * Concrete modes store runtime state exclusively in FEquipmentTriggerRuntimeState / FEquipmentTriggerModeState.
 */
USTRUCT(BlueprintType, meta = (Hidden))
struct FEquipmentTriggerMode
{
	GENERATED_BODY()

	virtual ~FEquipmentTriggerMode() = default;

	virtual FEquipmentTriggerEvent OnPress(const FEquipmentTriggerContext& Context) const
	{
		return FEquipmentTriggerEvent::MakeNone();
	}

	virtual FEquipmentTriggerEvent OnRelease(const FEquipmentTriggerContext& Context) const
	{
		return FEquipmentTriggerEvent::MakeComplete();
	}

	virtual FEquipmentTriggerEvent OnWaitElapsed(const FEquipmentTriggerContext& Context) const
	{
		return FEquipmentTriggerEvent::MakeNone();
	}

	virtual FEquipmentTriggerEvent OnTriggerResult(const FEquipmentTriggerContext& Context, bool bPrerequisitesPassed) const
	{
		return FEquipmentTriggerEvent::MakeComplete();
	}

	virtual FEquipmentTriggerEvent OnCancel(const FEquipmentTriggerContext& Context) const
	{
		return FEquipmentTriggerEvent::MakeComplete();
	}

	[[nodiscard]] virtual const UScriptStruct* GetModeStateType() const
	{
		return nullptr;
	}

	[[nodiscard]] virtual float GetNormalizedProgress(
		const FEquipmentTriggerRuntimeState& State,
		FConstStructView ModeState,
		double Now) const
	{
		return 0.0f;
	}

	[[nodiscard]] virtual FGameplayTag GetTelemetryTypeTag() const
	{
		return FGameplayTag();
	}

	[[nodiscard]] virtual FText GetDisplayName() const
	{
		return FText::GetEmpty();
	}

#if WITH_GAMEPLAY_DEBUGGER
	[[nodiscard]] virtual FString GetGameplayDebuggerInfo(
		const FEquipmentTriggerRuntimeState& State,
		FConstStructView ModeState,
		double Now) const
	{
		return TEXT("{grey}No GetGameplayDebuggerInfo() implementation.");
	}
#endif

	/** Ensures State.ModeState matches GetModeStateType() and returns a mutable view to it. */
	UE_API FStructView EnsureModeStateInitialized(FEquipmentTriggerRuntimeState& State) const;
};

#undef UE_API
