#pragma once

#include "Trigger/EquipmentTriggerMode.h"

#include "TriggerMode_ChargeAndWaitForRelease.generated.h"

#define UE_API COMMONEQUIPMENTCOMPONENTS_API

USTRUCT()
struct FTriggerModeState_ChargeAndWait : public FEquipmentTriggerModeState
{
	GENERATED_BODY()

	double ChargeStartTime{ -1.0 };
	bool bCharging{ false };
	bool bChargeReady{ false };
};

/**
 * Charge-and-wait trigger mode: charges while held, emits ChargeReady at full charge,
 * then fires on release. Early release or cancel returns Failed with ChargeFailedEventTag.
 */
USTRUCT(BlueprintType, meta = (DisplayName = "Charge & Wait For Release"))
struct FTriggerMode_ChargeAndWaitForRelease : public FEquipmentTriggerMode
{
	GENERATED_BODY()

	/** Hold time required to reach full charge before release can fire. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Trigger|Charge", meta = (ClampMin = "0.0", UIMin = "0.1", UIMax = "5.0", Units = "s"))
	float ChargeDuration{ 1.0f };

	/** Server-side timing grace window (50-100 ms recommended) when checking full-charge completion. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Trigger|Charge", meta = (ClampMin = "0.0", ClampMax = "0.25", UIMin = "0.0", UIMax = "0.25", Units = "s"))
	float ServerChargeGraceSeconds{ 0.075f };

	/** Recovery cooldown enforced after releasing a charged shot before charging again. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Trigger|Charge", meta = (ClampMin = "0.0", UIMin = "0.0", UIMax = "3.0", Units = "s"))
	float PostTriggerCooldown{ 0.0f };

	/** Gameplay event tag emitted once the charge reaches readiness and is waiting for release. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Trigger|Charge", meta = (Categories = "Equipment.Event"))
	FGameplayTag ChargeReadyEventTag;

	/** Gameplay event tag emitted when the trigger is released before reaching a valid charge. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Trigger|Charge", meta = (Categories = "Equipment.Event"))
	FGameplayTag ChargeFailedEventTag;

	/** Gameplay event tag emitted when the charged shot is released and fires. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Trigger|Charge", meta = (Categories = "Equipment.Event"))
	FGameplayTag TriggerEventTag;

	/** Optional telemetry tag categorizing shots fired by this trigger mode. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Trigger|Charge", meta = (Categories = "Equipment.Telemetry"))
	FGameplayTag TelemetryTypeTag;

	/** Designer-facing display name shown in UI for this trigger mode. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Trigger|Charge")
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
