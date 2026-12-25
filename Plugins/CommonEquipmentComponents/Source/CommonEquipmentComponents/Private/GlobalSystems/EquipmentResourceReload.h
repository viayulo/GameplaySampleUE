#pragma once

#include "Components/EquipmentComponent_Resource.h"
#include "EquipmentGlobalContext.h"

namespace UE::CommonEquipment::Reload
{
	void Describe(const FEquipmentGlobalContext& Context, const FEquipmentComponent_Resource& Comp,
		const FEquipmentReloadState& State, const FEquipmentChamberState& Chambers, double Now, FEquipmentResourceQuery& Info);
	[[nodiscard]] FEquipmentReloadState Snapshot(const FEquipmentComponent_Resource& Comp, FEquipmentReloadState State,
		const FEquipmentChamberState& Chambers, double Now, bool bRestore);
	void Drained(const FEquipmentComponent_Resource& Comp, FEquipmentReloadState& State);
	void EmitLifecycleTags(UEquipmentInstance& Instance, UObject* Instigator, const FEquipmentComponent_Resource& Comp,
		float OldAmount, float NewAmount, float MaxCapacity, bool bWasOverheated, bool bNewOverheated);
}
