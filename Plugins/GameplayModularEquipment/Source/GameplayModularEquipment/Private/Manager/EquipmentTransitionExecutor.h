#pragma once

#include "Manager/EquipmentManagerAccess.h"
#include "Containers/Map.h"
#include "EquipmentSlotTypes.h"
#include "EquipmentTypes.h"
#include "GameplayTagContainer.h"
#include "Misc/Optional.h"
#include "TimerManager.h"
#include "UObject/WeakObjectPtrTemplates.h"

class UEquipmentInstance;
class UEquipmentManagerComponent;

/** A short-lived view of the manager's phase queues. Timer delegates always target the component. */
struct FEquipmentTransitionExecutor
{
	UEquipmentManagerComponent& Manager;
	FEquipmentManagerAccess::FTransitions Transitions{ Manager };

	[[nodiscard]] static bool MatchesOccupant(const FEquipmentSlotEntry* Entry, const TWeakObjectPtr<UEquipmentInstance>& Expected);
	void ExecutePlan(const FEquipmentTransitionPlan& Plan, double Now,
		TOptional<uint16> PredictionId = {}, TOptional<uint64> LoadoutGeneration = {});
	void TryAdvancePendingPhase(bool bPredicted);
	void OnAuthorityTransitionTimerExpired(FGameplayTag SlotTag, TWeakObjectPtr<UEquipmentInstance> ExpectedInstance);
	void OnPredictedTransitionTimerExpired(FGameplayTag SlotTag, TWeakObjectPtr<UEquipmentInstance> ExpectedInstance, uint16 RequestId);
	void ClearTransitionTimer(TMap<FGameplayTag, FTimerHandle>& Timers, FGameplayTag SlotTag);
	void ClearAllTransitionTimers();

private:
	FEquipmentSlotStateSnapshot ReadState(const FEquipmentSlotEntry& Entry, bool bPredicted) const;
	void ApplyAuthorityStep(const FEquipmentTransitionStep& Step, double Now, bool bDirect = false);
	void ApplyPredictedStep(uint16 RequestId, const FEquipmentTransitionStep& Step, double Now);
};
