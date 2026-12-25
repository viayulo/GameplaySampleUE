#pragma once

#include "Trigger/EquipmentTriggerMode.h"

#include "TriggerMode_Auto.generated.h"

#define UE_API COMMONEQUIPMENTCOMPONENTS_API

USTRUCT()
struct FTriggerModeState_Auto : public FEquipmentTriggerModeState
{
	GENERATED_BODY()

	double SpoolStartTime{ -1.0 };
	bool bSpooling{ false };
};

/**
 * Full-auto trigger mode firing continuously while held at drift-compensated RPM,
 * with optional spool-up delay and catch-up capping.
 */
USTRUCT(BlueprintType, meta = (DisplayName = "Full Auto"))
struct FTriggerMode_Auto : public FEquipmentTriggerMode
{
	GENERATED_BODY()

	/** Cyclic automatic fire rate while the trigger remains held. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Trigger|Auto", meta = (ClampMin = "1.0", UIMin = "60.0", UIMax = "1800.0"))
	float RPM{ 600.0f };

	/** Wind-up delay after pressing the trigger before the first automatic shot fires (0 = instant). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Trigger|Auto", meta = (ClampMin = "0.0", UIMin = "0.0", UIMax = "3.0", Units = "s"))
	float SpoolUpDuration{ 0.0f };

	/** Gameplay event tag emitted when the automatic trigger begins spooling up before firing. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Trigger|Auto", meta = (Categories = "Equipment.Event"))
	FGameplayTag SpoolStartEventTag;

	/** Maximum accumulated shots fired in a single frame/hitch step to preserve cadence without bursting excessively. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Trigger|Auto", meta = (ClampMin = "1", ClampMax = "5", UIMin = "1", UIMax = "5"))
	int32 MaxCatchUpShots{ 3 };

	/** Gameplay event tag emitted on each automatic shot fired. */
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
