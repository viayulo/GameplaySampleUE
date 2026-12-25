#pragma once

#include "Trigger/EquipmentTriggerMode.h"

#include "TriggerMode_ChargeAndAutoRelease.generated.h"

#define UE_API COMMONEQUIPMENTCOMPONENTS_API

USTRUCT()
struct FTriggerModeState_ChargeAndAutoRelease : public FEquipmentTriggerModeState
{
	GENERATED_BODY()

	double ChargeStartTime{ -1.0 };
	bool bCharging{ false };
};

/**
 * Charge-and-auto-release trigger mode: charges on press and automatically fires at 100% charge.
 * Early release either fires partially (with NormalizedPower) if bAllowPartialTrigger and Charge >= MinChargeRatio,
 * or returns Failed with ChargeFailedEventTag.
 */
USTRUCT(BlueprintType, meta = (DisplayName = "Charge & Auto-Release"))
struct FTriggerMode_ChargeAndAutoRelease : public FEquipmentTriggerMode
{
	GENERATED_BODY()

	/** Hold time required to reach 100% charge and automatically release a full-power shot. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Trigger|Charge", meta = (ClampMin = "0.0", UIMin = "0.1", UIMax = "5.0", Units = "s"))
	float ChargeDuration{ 1.0f };

	/** If true, releasing the trigger early is allowed to fire a partial-charge shot instead of failing. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Trigger|Charge")
	bool bAllowPartialTrigger{ false };

	/** Minimum normalized charge ratio [0..1] required on early release to fire a partial-power shot. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Trigger|Charge", meta = (ClampMin = "0.0", ClampMax = "1.0", UIMin = "0.0", UIMax = "1.0", EditCondition = "bAllowPartialTrigger"))
	float MinChargeRatio{ 0.25f };

	/** Recovery cooldown enforced after a shot fires before the next charge cycle can begin. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Trigger|Charge", meta = (ClampMin = "0.0", UIMin = "0.0", UIMax = "3.0", Units = "s"))
	float PostTriggerCooldown{ 0.0f };

	/** Gameplay event tag emitted when a charge attempt is released early and fails to fire. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Trigger|Charge", meta = (Categories = "Equipment.Event"))
	FGameplayTag ChargeFailedEventTag;

	/** Gameplay event tag emitted when the charged shot fires. */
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
