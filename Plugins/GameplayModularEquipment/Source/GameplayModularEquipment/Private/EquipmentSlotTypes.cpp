#include "EquipmentSlotTypes.h"

#include "EquipmentInstance.h"
#include "EquipmentManagerComponent.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(EquipmentSlotTypes)

void FEquipmentSlotEntry::PreReplicatedRemove(const FEquipmentSlotList& InArraySerializer)
{
	if (UEquipmentManagerComponent* Manager = InArraySerializer.OwnerManager.Get())
	{
		Manager->MarkSlotDirtyFromReplication(SlotTag);
	}
}

void FEquipmentSlotEntry::PostReplicatedAdd(const FEquipmentSlotList& InArraySerializer)
{
	if (UEquipmentManagerComponent* Manager = InArraySerializer.OwnerManager.Get())
	{
		Manager->MarkSlotDirtyFromReplication(SlotTag);
	}
}

void FEquipmentSlotEntry::PostReplicatedChange(const FEquipmentSlotList& InArraySerializer)
{
	if (UEquipmentManagerComponent* Manager = InArraySerializer.OwnerManager.Get())
	{
		Manager->MarkSlotDirtyFromReplication(SlotTag);
	}
}

const FEquipmentSlotEntry* FEquipmentSlotList::FindEntry(const FGameplayTag SlotTag) const
{
	if (!SlotTag.IsValid())
	{
		return nullptr;
	}

	return Items.FindByPredicate([SlotTag](const FEquipmentSlotEntry& Entry)
	{
		return Entry.SlotTag == SlotTag;
	});
}

FEquipmentSlotEntry* FEquipmentSlotList::FindEntryMutable(const FGameplayTag SlotTag)
{
	if (!SlotTag.IsValid())
	{
		return nullptr;
	}

	return Items.FindByPredicate([SlotTag](const FEquipmentSlotEntry& Entry)
	{
		return Entry.SlotTag == SlotTag;
	});
}

const FEquipmentSlotEntry* FEquipmentSlotList::FindEntryByInstance(const UEquipmentInstance* Instance) const
{
	if (!Instance)
	{
		return nullptr;
	}

	return Items.FindByPredicate([Instance](const FEquipmentSlotEntry& Entry)
	{
		return Entry.Instance == Instance;
	});
}

FEquipmentSlotEntry* FEquipmentSlotList::FindEntryByInstanceMutable(const UEquipmentInstance* Instance)
{
	if (!Instance)
	{
		return nullptr;
	}

	return Items.FindByPredicate([Instance](const FEquipmentSlotEntry& Entry)
	{
		return Entry.Instance == Instance;
	});
}

void FEquipmentSlotList::MarkEntryDirty(FEquipmentSlotEntry& Entry)
{
	MarkItemDirty(Entry);
}

void FEquipmentSlotList::PostReplicatedReceive(const FFastArraySerializer::FPostReplicatedReceiveParameters& Parameters)
{
	if (OwnerManager.Get())
	{
		OwnerManager->FlushReplicatedDirtySlots();
	}
}

FEquipmentSlotStateSnapshot FEquipmentSlotStateSnapshot::FromEntry(const FEquipmentSlotEntry& Entry)
{
	FEquipmentSlotStateSnapshot Snapshot;
	Snapshot.Instance = Entry.Instance;
	Snapshot.ActivationState = Entry.ActivationState;
	Snapshot.ActiveWieldingPoint = Entry.ActiveWieldingPoint;
	Snapshot.TransitionDuration = Entry.TransitionDuration;
	Snapshot.TransitionStartTime = Entry.TransitionStartServerTime;
	Snapshot.EquipSequenceNumber = Entry.EquipSequenceNumber;
	return Snapshot;
}
