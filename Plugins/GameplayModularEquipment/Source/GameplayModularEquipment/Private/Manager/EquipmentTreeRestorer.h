#pragma once

#include "Containers/Map.h"
#include "EquipmentAttachmentTypes.h"
#include "EquipmentLoadoutTypes.h"
#include "Templates/Function.h"

class UEquipmentManagerComponent;

struct FEquipmentTreeRestorer
{
	UEquipmentManagerComponent& Manager;
	bool bAllowSyncLoad{ false };
	const TMap<FPrimaryAssetId, const UEquipmentDefinition*>* Resident{ nullptr };

	[[nodiscard]] UEquipmentInstance* BuildAndRestoreTree(const UEquipmentDefinition& Definition, const FEquipmentSnapshotEntry& Entry,
		UObject* Source, TFunctionRef<void(int32, EEquipmentLoadoutIssue)> Diagnose = [](int32, EEquipmentLoadoutIssue) {});
	bool bStageOnly{};
	static void Capture(const UEquipmentInstance& Root, FEquipmentSnapshotEntry& Out, int32 ParentIndex = INDEX_NONE);
	[[nodiscard]] static bool Compatible(const UEquipmentDefinition& Parent, const FEquipmentAttachmentSlotConfig& Slot,
		const UEquipmentDefinition& Child);
};
