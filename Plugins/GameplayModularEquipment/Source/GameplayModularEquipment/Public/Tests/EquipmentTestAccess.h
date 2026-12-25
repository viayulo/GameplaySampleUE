#pragma once

#if WITH_DEV_AUTOMATION_TESTS
#include "EquipmentGlobalContext.h"
#include "EquipmentInstance.h"

/** For fixtures that inject replication, persistence or prediction snapshots. */
struct FEquipmentTestAccess
{
	static uint32 TreeWalks(const UEquipmentInstance& Item) { return Item.TreeWalksForTest; }
	static bool HasPartitionCache(const UEquipmentInstance& Item) { return Item.PartitionCache.IsValid(); }

	static void SetLocal(FEquipmentGlobalContext& Context, FStructView State)
	{
		Context.LocalState = State;
	}

	static void Bind(FEquipmentGlobalContext& Context, int32 Index)
	{
		Context.ComponentIndex = Index;
		Context.BindState();
	}

	static FStructView Replicated(UEquipmentInstance& Item, int32 Index)
	{
		return Item.GetMutableReplicatedStateView(Index);
	}

	static FStructView Local(UEquipmentInstance& Item, int32 Index)
	{
		return Item.GetMutableLocalStateView(Index);
	}
};
#endif
