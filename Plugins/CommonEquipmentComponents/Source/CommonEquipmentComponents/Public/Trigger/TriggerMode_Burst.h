#pragma once

#include "Trigger/EquipmentTriggerMode.h"

#include "TriggerMode_Burst.generated.h"

#define UE_API COMMONEQUIPMENTCOMPONENTS_API

/** Controls burst counter behavior when a burst is interrupted early. */
UENUM(BlueprintType)
enum class EEquipmentBurstCamMode : uint8
{
	/** Interrupted burst resets RemainingBurstRounds back to full BurstRounds (HK style). */
	HKReset,
	/** Interrupted burst retains RemainingBurstRounds until completed (M16 cam style). */
	M16CamRetention
};

USTRUCT()
struct FTriggerModeState_Burst : public FEquipmentTriggerModeState
{
	GENERATED_BODY()

	int32 RemainingBurstRounds{ 0 };
	bool bInBurst{ false };
};

/**
 * Fires BurstRounds at BurstRPM followed by BurstCooldown.
 * Supports interruptibility, HKReset vs M16CamRetention, optional pre-burst buffering,
 * and never decrements RemainingBurstRounds on prerequisite failure.
 */
USTRUCT(BlueprintType, meta = (DisplayName = "Burst"))
struct FTriggerMode_Burst : public FEquipmentTriggerMode
{
	GENERATED_BODY()

	/** Total number of shots fired per trigger burst. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Trigger|Burst", meta = (ClampMin = "1", UIMin = "2", UIMax = "10"))
	int32 BurstRounds{ 3 };

	/** Cyclic intra-burst fire rate between rounds inside a single burst. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Trigger|Burst", meta = (ClampMin = "1.0", UIMin = "60.0", UIMax = "2400.0"))
	float BurstRPM{ 900.0f };

	/** Recovery delay after a burst finishes or is interrupted before another burst can start. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Trigger|Burst", meta = (ClampMin = "0.0", UIMin = "0.0", UIMax = "2.0", Units = "s"))
	float BurstCooldown{ 0.25f };

	/** If true, releasing the trigger interrupts the remaining burst rounds. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Trigger|Burst")
	bool bInterruptible{ true };

	/** Controls how the burst counter behaves across partial or interrupted bursts. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Trigger|Burst")
	EEquipmentBurstCamMode CamMode{ EEquipmentBurstCamMode::HKReset };

	/** If true, pressing the trigger near the end of BurstCooldown queues the next burst automatically. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Trigger|Burst")
	bool bAllowBurstBuffer{ true };

	/** Grace window before BurstCooldown expires during which a press queues the next burst. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Trigger|Burst", meta = (ClampMin = "0.0", UIMin = "0.0", UIMax = "0.5", Units = "s", EditCondition = "bAllowBurstBuffer"))
	float BurstBufferWindow{ 0.1f };

	/** Gameplay event tag emitted on each round fired during the burst. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Trigger|Burst", meta = (Categories = "Equipment.Event"))
	FGameplayTag TriggerEventTag;

	/** Optional telemetry tag categorizing shots fired by this trigger mode. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Trigger|Burst", meta = (Categories = "Equipment.Telemetry"))
	FGameplayTag TelemetryTypeTag;

	/** Designer-facing display name shown in UI for this trigger mode. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Trigger|Burst")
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
