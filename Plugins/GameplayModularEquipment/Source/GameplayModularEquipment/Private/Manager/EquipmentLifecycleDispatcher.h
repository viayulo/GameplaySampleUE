#pragma once

#include "Manager/EquipmentManagerAccess.h"
#include "EquipmentGlobalSystem.h"
#include "EquipmentGlobalContext.h"
#include "EquipmentSlotTypes.h"
#include "EquipmentTypes.h"
#include "GameplayTagContainer.h"
#include "StructUtils/StructView.h"

class UEquipmentInstance;
class UEquipmentManagerComponent;

/** Serializes reentrant state changes and delivers forward setup and reverse teardown hooks. */
struct FEquipmentLifecycleDispatcher
{
	UEquipmentManagerComponent& Manager;
	FEquipmentManagerAccess::FLifecycle Lifecycle{ Manager };

	void ApplyEffectiveSlotState(FGameplayTag SlotTag, EEquipmentTransitionFlags ExtraFlags);
	void ResumeDeferredSlots();
	void DispatchLifecycleHooks(
		UEquipmentInstance& Instance,
		FGameplayTag SlotTag,
		FGameplayTag ActivePoint,
		EEquipmentTransitionFlags Flags,
		float Elapsed,
		float Duration,
		FGameplayTag RemoveReason,
		void (UEquipmentGlobalSystem::*HookFn)(const FEquipmentGlobalContext&, FConstStructView) const,
		bool bReverseOrder, bool bCascadeChildren = true);
	void DispatchTeardownHooks(
		UEquipmentInstance& Instance,
		FGameplayTag SlotTag,
		const FEquipmentSlotStateSnapshot& FromState,
		EEquipmentTransitionFlags Flags,
		FGameplayTag RemoveReason, bool bCascadeChildren = true);

private:
	void ReconcileTree(UEquipmentInstance& Parent, FGameplayTag SlotTag, const FEquipmentSlotStateSnapshot& Applied, EEquipmentTransitionFlags Flags);
	void DrainDeferredSlots();
	void ApplyEffectiveSlotStateInternal(FGameplayTag SlotTag, EEquipmentTransitionFlags ExtraFlags);
};
