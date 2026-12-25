#pragma once

#include "Manager/EquipmentManagerAccess.h"
#include "Containers/Array.h"
#include "UObject/SoftObjectPath.h"
#include "Containers/Map.h"
#include "EquipmentLoadoutTypes.h"
#include "UObject/NameTypes.h"
#include "UObject/PrimaryAssetId.h"

class UEquipmentDefinition;
class UEquipmentManagerComponent;

/** Authority-only resolution. No asynchronous callback retains this short-lived helper. */
struct FEquipmentLoadoutResolver
{
	UEquipmentManagerComponent& Manager;
	FEquipmentManagerAccess::FLoadout Loadout{ Manager };

	friend struct FEquipmentTreeRestorer;
	void BeginLoadoutResolution();
	void CancelPendingLoadoutWork();
	void HandleProviderTimeout(uint64 Generation, int32 ProviderIndex, FName ProviderSource);
	void ApplyLoadoutSnapshot(const FEquipmentLoadoutSnapshot& Snapshot);

private:
	void QueryNextLoadoutProvider(uint64 Generation, int32 ProviderIndex);
	void HandleProviderResult(
		uint64 Generation,
		int32 ProviderIndex,
		FName ProviderSource,
		EEquipmentLoadoutResult Result,
		const FEquipmentLoadoutSnapshot& Snapshot);
	void BeginDefaultLoadoutLoad(uint64 Generation, FName SourceName);
	void ApplyDefaults(uint64 Generation, FName SourceName);
	void BeginSnapshotDefinitionLoad(uint64 Generation, FName SourceName, const FEquipmentLoadoutSnapshot& Snapshot);
	void PreloadChildren(uint64 Generation, FName Source, const FEquipmentLoadoutSnapshot& Snapshot,
		TMap<FPrimaryAssetId, const UEquipmentDefinition*> Resolved, TArray<FSoftObjectPath> Requested = {}, int32 Pass = 0);
	void FinishSnapshotApply(
		uint64 Generation,
		FName SourceName,
		const FEquipmentLoadoutSnapshot& Snapshot,
		const TMap<FPrimaryAssetId, const UEquipmentDefinition*>& PreResolvedDefinitions,
		bool bCompleteCycle = true);
	void ApplyLoadoutSnapshotInternal(
		uint64 Generation, FEquipmentLoadoutSnapshot Snapshot,
		const TMap<FPrimaryAssetId, const UEquipmentDefinition*>* PreResolvedDefinitions,
		FEquipmentLoadoutApplyReport& Report);
	[[nodiscard]] const UEquipmentDefinition* ResolveDefinitionByAssetId(
		const FPrimaryAssetId& AssetId,
		const TMap<FPrimaryAssetId, const UEquipmentDefinition*>* PreResolvedDefinitions) const;
};
