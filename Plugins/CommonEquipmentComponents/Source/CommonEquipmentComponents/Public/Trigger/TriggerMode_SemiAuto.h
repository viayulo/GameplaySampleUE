#pragma once

#include "Trigger/EquipmentTriggerMode.h"

#include "TriggerMode_SemiAuto.generated.h"

#define UE_API COMMONEQUIPMENTCOMPONENTS_API

USTRUCT()
struct FTriggerModeState_SemiAuto : public FEquipmentTriggerModeState
{
	GENERATED_BODY()

	bool bAwaitingTriggerResult{ false };
};

/**
 * Fires once per trigger press, gated by MaxRPM with optional pre-input buffering.
 */
USTRUCT(BlueprintType, meta = (DisplayName = "Semi-Auto"))
struct FTriggerMode_SemiAuto : public FEquipmentTriggerMode
{
	GENERATED_BODY()

	/** Maximum sustained fire rate ceiling for consecutive semi-auto trigger pulls. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Trigger|SemiAuto", meta = (ClampMin = "1.0", UIMin = "30.0", UIMax = "1200.0"))
	float MaxRPM{ 400.0f };

	/** Grace window before cooldown finishes during which a new press is buffered to fire immediately on expiry. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Trigger|SemiAuto", meta = (ClampMin = "0.0", UIMin = "0.0", UIMax = "0.5", Units = "s"))
	float PreInputBufferWindow{ 0.1f };

	/** Gameplay event tag emitted when the semi-auto shot fires. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Trigger|SemiAuto", meta = (Categories = "Equipment.Event"))
	FGameplayTag TriggerEventTag;

	/** Optional telemetry tag categorizing shots fired by this trigger mode. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Trigger|SemiAuto", meta = (Categories = "Equipment.Telemetry"))
	FGameplayTag TelemetryTypeTag;

	/** Designer-facing display name shown in UI for this trigger mode. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Trigger|SemiAuto")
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
