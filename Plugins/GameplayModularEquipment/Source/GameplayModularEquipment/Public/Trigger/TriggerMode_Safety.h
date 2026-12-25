#pragma once

#include "Trigger/EquipmentTriggerMode.h"

#include "TriggerMode_Safety.generated.h"

#define UE_API GAMEPLAYMODULAREQUIPMENT_API

/**
 * Safe/locked trigger mode: blocks all firing attempts on press and optionally emits BlockedEventTag.
 */
USTRUCT(BlueprintType, meta = (DisplayName = "Safety"))
struct FTriggerMode_Safety : public FEquipmentTriggerMode
{
	GENERATED_BODY()

	/** Optional event tag emitted on press when safety blocks firing. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Trigger|Safety", meta = (Categories = "Equipment.Event"))
	FGameplayTag BlockedEventTag;

	/** Telemetry tag identifying this trigger mode. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Trigger|Safety", meta = (Categories = "Equipment.Telemetry"))
	FGameplayTag TelemetryTypeTag;

	/** Optional display name override. Defaults to "Safety". */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Trigger|Safety")
	FText DisplayName;

	UE_API virtual FEquipmentTriggerEvent OnPress(const FEquipmentTriggerContext& Context) const override;
	UE_API virtual FEquipmentTriggerEvent OnRelease(const FEquipmentTriggerContext& Context) const override;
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
