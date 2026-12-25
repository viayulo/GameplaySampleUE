#pragma once

#include "Trigger/EquipmentTriggerMode.h"

#include "TriggerMode_Binary.generated.h"

#define UE_API COMMONEQUIPMENTCOMPONENTS_API

USTRUCT()
struct FTriggerModeState_Binary : public FEquipmentTriggerModeState
{
	GENERATED_BODY()

	bool bAwaitingPressResult{ false };
	bool bAwaitingReleaseResult{ false };
};

/**
 * Binary trigger mode: fires once on Press edge and once on Release edge, gated by MaxRPM.
 * Always buffers the Release edge during cooldown and clears buffered release on Cancel.
 */
USTRUCT(BlueprintType, meta = (DisplayName = "Binary"))
struct FTriggerMode_Binary : public FEquipmentTriggerMode
{
	GENERATED_BODY()

	/** Maximum sustained fire rate ceiling across Press and Release shot edges. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Trigger|Binary", meta = (ClampMin = "1.0", UIMin = "30.0", UIMax = "1200.0"))
	float MaxRPM{ 480.0f };

	/** Gameplay event tag emitted on each binary shot (both trigger press and release). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Trigger|Binary", meta = (Categories = "Equipment.Event"))
	FGameplayTag TriggerEventTag;

	/** Optional telemetry tag categorizing shots fired by this trigger mode. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Trigger|Binary", meta = (Categories = "Equipment.Telemetry"))
	FGameplayTag TelemetryTypeTag;

	/** Designer-facing display name shown in UI for this trigger mode. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Trigger|Binary")
	FText DisplayName;

	UE_API virtual FEquipmentTriggerEvent OnPress(const FEquipmentTriggerContext& Context) const override;
	UE_API virtual FEquipmentTriggerEvent OnRelease(const FEquipmentTriggerContext& Context) const override;
	UE_API virtual FEquipmentTriggerEvent OnWaitElapsed(const FEquipmentTriggerContext& Context) const override;
	UE_API virtual FEquipmentTriggerEvent OnTriggerResult(const FEquipmentTriggerContext& Context, bool bPrerequisitesPassed) const override;
	UE_API virtual FEquipmentTriggerEvent OnCancel(const FEquipmentTriggerContext& Context) const override;
	[[nodiscard]] UE_API virtual const UScriptStruct* GetModeStateType() const override;
	[[nodiscard]] UE_API virtual float GetNormalizedProgress(const FEquipmentTriggerRuntimeState& State, FConstStructView ModeState, double Now) const override;
	[[nodiscard]] UE_API virtual FGameplayTag GetTelemetryTypeTag() const override;
	[[nodiscard]] UE_API virtual FText GetDisplayName() const override;

#if WITH_GAMEPLAY_DEBUGGER
	[[nodiscard]] UE_API virtual FString GetGameplayDebuggerInfo(const FEquipmentTriggerRuntimeState& State, FConstStructView ModeState, double Now) const override;
#endif
};

#undef UE_API
