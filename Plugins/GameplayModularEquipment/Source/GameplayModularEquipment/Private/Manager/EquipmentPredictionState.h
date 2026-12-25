#pragma once

#include "Manager/EquipmentManagerAccess.h"
#include "EquipmentSlotTypes.h"
#include "GameplayTagContainer.h"
#include "Misc/Optional.h"

class UEquipmentInstance;
class UEquipmentManagerComponent;

/** Operates on the owning client's overlays. Request IDs are shared with trigger-mode predictions. */
struct FEquipmentPredictionState
{
	UEquipmentManagerComponent& Manager;
	FEquipmentManagerAccess::FPrediction Predictions{ Manager };

	[[nodiscard]] uint16 AllocateRequestId();
	void ExecutePredictedRequest(EEquipmentRequestKind Kind, FGameplayTag SlotTag, FGameplayTag PreferredPoint);
	void InvalidateStalePredictions(FGameplayTag SlotTag);
	/** An unset acknowledgement rolls back all predictions on ownership change. */
	void ReconcilePredictions(TOptional<uint16> AckedId, bool bRejected = false);
	void ClearPredictedTriggerModesForInstance(const UEquipmentInstance* Instance);
};
