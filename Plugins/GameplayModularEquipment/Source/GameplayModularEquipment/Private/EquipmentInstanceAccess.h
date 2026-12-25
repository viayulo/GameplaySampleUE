#pragma once

#include "Containers/Array.h"
#include "EquipmentGlobalContext.h"
#include "EquipmentInstance.h"
#include "EquipmentDefinition.h"
#include "EquipmentLocalSystem.h"
#include "GameplayTagContainer.h"
#include "StructUtils/StructView.h"
#include "Templates/UnrealTemplate.h"
#include "UObject/ObjectPtr.h"

/** Core-only integration points. No mutable component state crosses this interface. */
struct FEquipmentInstanceAccess final
{
	static void CancelDefinitionLoad(UEquipmentInstance& Item) { Item.CancelPendingDefinitionLoad(); }
	[[nodiscard]] static bool IsCommittingTopology(const UEquipmentInstance& Item) { return Item.bCommittingTopology; }
	[[nodiscard]] static bool IsPinned(const UEquipmentInstance& Item) { return Item.bGlobalSystemsPinned; }
	[[nodiscard]] static bool IsLocalBound(const UEquipmentInstance& Item) { return Item.bLocalSystemsBound; }
	[[nodiscard]] static uint32 ScheduleRevision(const UEquipmentInstance& Item) { return Item.ScheduleRevision; }
	[[nodiscard]] static bool AcceptFeedback(UEquipmentInstance& Item, int32 ComponentIndex, FGameplayTag StageTag,
		FGameplayTag SignalTag, const FEquipmentPresentationEventId& EventId);

	static void BeginSlot(UEquipmentInstance& Item, const UEquipmentDefinition& Definition);
	static void ResetScratch(UEquipmentInstance& Item) { Item.UnbindLocalSystems(); Item.BindLocalSystems(); }
	static void ReleaseSchedule(UEquipmentInstance& Item) { Item.UnbindLocalSystems(); }
	static void EndSlot(UEquipmentInstance& Item)
	{
		Item.LastAppliedTreeChildren.Reset();
		Item.LastAppliedTreeNodes.Reset();
		Item.bGlobalSystemsPinned = false;
		if (Item.bInTeardown) { Item.FinalizeRemoval(); }
		Item.PartitionCache.Reset();
	}
	[[nodiscard]] static auto SnapshotChildren(const UEquipmentInstance& Item) { return Item.LastAppliedTreeChildren; }
	static auto& AppliedNodes(UEquipmentInstance& Item) { return Item.LastAppliedTreeNodes; }
	static void UpdateChildren(UEquipmentInstance& Item)
	{
		Item.LastAppliedTreeChildren.Reset();
		for (const auto& Slot : Item.GetDefinition()->AttachmentSlots)
		{
			if (auto* Child{ Item.FindAttachedPart(Slot.SlotTag) }) { Item.LastAppliedTreeChildren.Add(Child); }
		}
	}
	static void FlushPending(UEquipmentInstance& Item) { Item.FlushPendingState(); }
	static void ResetModuleRequest(UEquipmentInstance& Root);
	static void BeginTree(UEquipmentInstance& Item) { Item.bBuildingTree = true; }
	[[nodiscard]] static const auto& Attachments(const UEquipmentInstance& Item) { return Item.Attachments.Items; }
	static void SetChild(UEquipmentInstance& Item, FGameplayTag Slot, UEquipmentInstance* Child) { Item.SetChild(Slot, Child); }
	static void FinishTopology(UEquipmentInstance& Item) { Item.FinishTopology(); }
	[[nodiscard]] static TArray<FGameplayTag> ModulePath(const UEquipmentInstance& Root);
	static void SelectModule(UEquipmentInstance& Root, const TArray<FGameplayTag>& Path, uint16 RequestId = 0) { Root.SetActiveModulePath(Path, RequestId); }
	static UEquipmentInstance* RememberModule(UEquipmentInstance& Root, UEquipmentInstance* Current)
	{
		auto* Previous{ Root.LastActiveModule.Get() };
		Root.LastActiveModule = Current;
		return Previous;
	}

	[[nodiscard]] static bool CommitTriggerMode(UEquipmentInstance& Item, int32 ComponentIndex, int32 ModeIndex);
	static void ResetTriggerRuntime(UEquipmentInstance& Item, int32 ComponentIndex, int32 ModeIndex);

private:
	// Only the global context may bind rows. It checks authority and binding identity before any replicated edit.
	friend struct FEquipmentGlobalContext;

	[[nodiscard]] static FStructView BindLocal(const FEquipmentGlobalContext& Context)
	{
		return Context.Instance.GetMutableLocalStateView(Context.ComponentIndex);
	}
	[[nodiscard]] static FStructView BindReplicated(const FEquipmentGlobalContext& Context)
	{
		return Context.Instance.GetMutableReplicatedStateView(Context.ComponentIndex);
	}
	static void MarkDirty(const FEquipmentGlobalContext& Context)
	{
		Context.Instance.MarkReplicatedStateDirty(Context.ComponentIndex);
	}
};
