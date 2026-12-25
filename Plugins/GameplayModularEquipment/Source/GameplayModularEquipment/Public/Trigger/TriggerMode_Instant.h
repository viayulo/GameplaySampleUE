#pragma once

#include "Trigger/EquipmentTriggerMode.h"

#include "TriggerMode_Instant.generated.h"

#define UE_API GAMEPLAYMODULAREQUIPMENT_API

/**
 * Requests one shot on press without waiting for cadence. The action controls payment.
 */
USTRUCT(BlueprintType, meta = (DisplayName = "Instant"))
struct FTriggerMode_Instant : public FEquipmentTriggerMode
{
	GENERATED_BODY()

	/** Optional event tag attached to the emitted Fire event. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Trigger|Instant", meta = (Categories = "Equipment.Event"))
	FGameplayTag TriggerEventTag;

	/** Telemetry tag identifying this trigger mode. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Trigger|Instant", meta = (Categories = "Equipment.Telemetry"))
	FGameplayTag TelemetryTypeTag;

	/** Optional display name override. Defaults to "Instant". */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Trigger|Instant")
	FText DisplayName;

	UE_API virtual FEquipmentTriggerEvent OnPress(const FEquipmentTriggerContext& Context) const override;
	UE_API virtual FEquipmentTriggerEvent OnRelease(const FEquipmentTriggerContext& Context) const override;
	UE_API virtual FEquipmentTriggerEvent OnTriggerResult(const FEquipmentTriggerContext& Context, bool bPrerequisitesPassed) const override;
	UE_API virtual FEquipmentTriggerEvent OnCancel(const FEquipmentTriggerContext& Context) const override;
	[[nodiscard]] UE_API virtual FGameplayTag GetTelemetryTypeTag() const override;
	[[nodiscard]] UE_API virtual FText GetDisplayName() const override;

#if WITH_GAMEPLAY_DEBUGGER
	[[nodiscard]] UE_API virtual FString GetGameplayDebuggerInfo(
		const FEquipmentTriggerRuntimeState& State,
		FConstStructView ModeState,
		double Now) const override;
#endif
};

#undef UE_API
