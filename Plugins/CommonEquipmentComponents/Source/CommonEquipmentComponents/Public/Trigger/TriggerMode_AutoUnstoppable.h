#pragma once

#include "Trigger/EquipmentTriggerMode.h"

#include "TriggerMode_AutoUnstoppable.generated.h"

#define UE_API COMMONEQUIPMENTCOMPONENTS_API

USTRUCT()
struct FTriggerModeState_AutoUnstoppable : public FEquipmentTriggerModeState
{
	GENERATED_BODY()

	bool bActive{ false };
};

/**
 * Unstoppable automatic trigger mode: starts on press and ignores release until
 * prerequisites fail or an external OnCancel arrives.
 */
USTRUCT(BlueprintType, meta = (DisplayName = "Auto (Unstoppable)"))
struct FTriggerMode_AutoUnstoppable : public FEquipmentTriggerMode
{
	GENERATED_BODY()

	/** Cyclic automatic fire rate until prerequisites fail (e.g. ammo empty) or Cancel is raised. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Trigger|Auto", meta = (ClampMin = "1.0", UIMin = "60.0", UIMax = "1800.0"))
	float RPM{ 600.0f };

	/** Maximum accumulated shots fired in a single frame/hitch step during automatic firing. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Trigger|Auto", meta = (ClampMin = "1", ClampMax = "5", UIMin = "1", UIMax = "5"))
	int32 MaxCatchUpShots{ 3 };

	/** Gameplay event tag emitted on each unstoppable automatic shot fired. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Trigger|Auto", meta = (Categories = "Equipment.Event"))
	FGameplayTag TriggerEventTag;

	/** Optional telemetry tag categorizing shots fired by this trigger mode. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Trigger|Auto", meta = (Categories = "Equipment.Telemetry"))
	FGameplayTag TelemetryTypeTag;

	/** Designer-facing display name shown in UI for this trigger mode. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Trigger|Auto")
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
