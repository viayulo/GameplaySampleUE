#pragma once

#include "Containers/Array.h"
#include "Containers/Map.h"
#include "EquipmentSlotTypes.h"
#include "EquipmentTypes.h"
#include "GameplayTagContainer.h"
#include "Misc/Optional.h"

/** Pure planning over a snapshot. No timers, callbacks or writes to the live slot list. */
struct FEquipmentTransitionPlanner
{
	[[nodiscard]] static TOptional<FEquipmentTransitionPlan> Resolve(
		const TArray<FEquipmentSlotConfig>& InSlotConfigs,
		const TMap<FGameplayTag, FEquipmentSlotStateSnapshot>& CurrentStates,
		const FEquipmentEquipRequest& Request,
		FGameplayTag& OutRejectReason);

	static void CollectOccupiedPointsForSnapshot(const FEquipmentSlotStateSnapshot& Snapshot, FGameplayTagContainer& OutPoints);

private:
	[[nodiscard]] static float ComputeTransitionProgress(const FEquipmentSlotStateSnapshot& Snapshot, double Now);
};
