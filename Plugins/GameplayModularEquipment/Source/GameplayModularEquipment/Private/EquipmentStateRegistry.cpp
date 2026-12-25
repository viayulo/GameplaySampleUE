#include "EquipmentStateRegistry.h"

#include "EquipmentDefinition.h"
#include "EquipmentInstance.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(EquipmentStateRegistry)

void FEquipmentReplicatedStateItem::PreReplicatedRemove(const FEquipmentReplicatedStateList& InArraySerializer)
{
	InArraySerializer.MarkLookupDirty();

	if (UEquipmentInstance* Owner = InArraySerializer.OwnerInstance.Get())
	{
		Owner->ReceiveState(*this, true);
	}
}

void FEquipmentReplicatedStateItem::PostReplicatedAdd(const FEquipmentReplicatedStateList& InArraySerializer)
{
	InArraySerializer.MarkLookupDirty();

	if (UEquipmentInstance* Owner = InArraySerializer.OwnerInstance.Get())
	{
		Owner->ReceiveState(*this, false);
	}
}

void FEquipmentReplicatedStateItem::PostReplicatedChange(const FEquipmentReplicatedStateList& InArraySerializer)
{
	if (UEquipmentInstance* Owner = InArraySerializer.OwnerInstance.Get())
	{
		Owner->ReceiveState(*this, false);
	}
}

void FEquipmentReplicatedStateList::InitializeFromDefinition(const UEquipmentDefinition& Definition, UEquipmentInstance* InOwner)
{
	OwnerInstance = InOwner;
	Items.Reset();
	ComponentIndexToItemIndex.Reset();
	bLookupDirty = false;

	const int32 NumComponents = Definition.GetNumComponents();
	for (int32 Index = 0; Index < NumComponents; ++Index)
	{
		const TConstStructView<FEquipmentComponent> CompView = Definition.GetComponentAt(Index);
		const FEquipmentComponent* Comp = CompView.GetPtr();
		if (!Comp)
		{
			continue;
		}

		if (const UScriptStruct* RepStateType = Comp->GetReplicatedStateType())
		{
			if (ensureMsgf(RepStateType->IsChildOf(FEquipmentComponentState::StaticStruct()),
				TEXT("Replicated state type %s must derive from FEquipmentComponentState."), *RepStateType->GetName()))
			{
				FEquipmentReplicatedStateItem& NewItem = Items.AddDefaulted_GetRef();
				NewItem.NodeSerialId = InOwner->GetInstanceSerialId();
				NewItem.ComponentIndex = Index;
				NewItem.State.InitializeAsScriptStruct(RepStateType);
				MarkItemDirty(NewItem);
			}
		}
	}

	MarkArrayDirty();
	RebuildLookup();
}

void FEquipmentReplicatedStateList::RebuildLookup() const
{
	ComponentIndexToItemIndex.Reset();
	ComponentIndexToItemIndex.Reserve(Items.Num());

	for (int32 ItemIdx = 0; ItemIdx < Items.Num(); ++ItemIdx)
	{
		const int32 CompIdx = Items[ItemIdx].ComponentIndex;
		if (CompIdx != INDEX_NONE)
		{
			ComponentIndexToItemIndex.Add({ Items[ItemIdx].NodeSerialId, CompIdx }, ItemIdx);
		}
	}

	bLookupDirty = false;
}

void FEquipmentReplicatedStateList::EnsureLookupFresh() const
{
	if (bLookupDirty)
	{
		RebuildLookup();
	}
}

FStructView FEquipmentReplicatedStateList::GetMutableStateView(const int32 NodeSerialId, const int32 ComponentIndex)
{
	EnsureLookupFresh();

	if (const int32* ItemIdxPtr = ComponentIndexToItemIndex.Find({ NodeSerialId, ComponentIndex }))
	{
		if (Items.IsValidIndex(*ItemIdxPtr) && Items[*ItemIdxPtr].State.IsValid())
		{
			return FStructView(Items[*ItemIdxPtr].State.GetScriptStruct(), Items[*ItemIdxPtr].State.GetMutableMemory());
		}
	}

	return FStructView();
}

FConstStructView FEquipmentReplicatedStateList::GetStateView(const int32 NodeSerialId, const int32 ComponentIndex) const
{
	EnsureLookupFresh();

	if (const int32* ItemIdxPtr = ComponentIndexToItemIndex.Find({ NodeSerialId, ComponentIndex }))
	{
		if (Items.IsValidIndex(*ItemIdxPtr) && Items[*ItemIdxPtr].State.IsValid())
		{
			return FConstStructView(Items[*ItemIdxPtr].State.GetScriptStruct(), Items[*ItemIdxPtr].State.GetMemory());
		}
	}

	return FConstStructView();
}

bool FEquipmentReplicatedStateList::MarkStateDirty(const int32 NodeSerialId, const int32 ComponentIndex)
{
	EnsureLookupFresh();

	if (const int32* ItemIdxPtr = ComponentIndexToItemIndex.Find({ NodeSerialId, ComponentIndex }))
	{
		if (Items.IsValidIndex(*ItemIdxPtr))
		{
			MarkItemDirty(Items[*ItemIdxPtr]);
			return true;
		}
	}

	return false;
}

void FEquipmentReplicatedStateList::Reset()
{
	Items.Reset();
	ComponentIndexToItemIndex.Reset();
	bLookupDirty = false;
	MarkArrayDirty();
}

void FEquipmentReplicatedStateList::PostReplicatedReceive(const FFastArraySerializer::FPostReplicatedReceiveParameters& Parameters)
{
	RebuildLookup();

	if (UEquipmentInstance* Owner = OwnerInstance.Get())
	{
		Owner->FinishReceivingState();
	}
}

void FEquipmentLocalStateArray::InitializeFromDefinition(const UEquipmentDefinition& Definition)
{
	const int32 NumComponents = Definition.GetNumComponents();
	States.Reset(NumComponents);
	States.SetNum(NumComponents);

	for (int32 Index = 0; Index < NumComponents; ++Index)
	{
		const TConstStructView<FEquipmentComponent> CompView = Definition.GetComponentAt(Index);
		const FEquipmentComponent* Comp = CompView.GetPtr();
		if (!Comp)
		{
			continue;
		}

		if (const UScriptStruct* LocalStateType = Comp->GetLocalStateType())
		{
			if (ensureMsgf(LocalStateType->IsChildOf(FEquipmentComponentState::StaticStruct()),
				TEXT("Local state type %s must derive from FEquipmentComponentState."), *LocalStateType->GetName()))
			{
				States[Index].InitializeAsScriptStruct(LocalStateType);
			}
		}
	}
}

FStructView FEquipmentLocalStateArray::GetMutableStateView(const int32 ComponentIndex)
{
	if (States.IsValidIndex(ComponentIndex) && States[ComponentIndex].IsValid())
	{
		return FStructView(States[ComponentIndex].GetScriptStruct(), States[ComponentIndex].GetMutableMemory());
	}

	return FStructView();
}

FConstStructView FEquipmentLocalStateArray::GetStateView(const int32 ComponentIndex) const
{
	if (States.IsValidIndex(ComponentIndex) && States[ComponentIndex].IsValid())
	{
		return FConstStructView(States[ComponentIndex].GetScriptStruct(), States[ComponentIndex].GetMemory());
	}

	return FConstStructView();
}

void FEquipmentLocalStateArray::Reset()
{
	States.Reset();
}

void FEquipmentPartitionShotStateItem::PreReplicatedRemove(const FEquipmentPartitionShotStateList& List)
{
	if (List.Owner) { List.Owner->ReceiveShot(*this, true); }
}

void FEquipmentPartitionShotStateItem::PostReplicatedAdd(const FEquipmentPartitionShotStateList& List)
{
	if (List.Owner) { List.Owner->ReceiveShot(*this, false); }
}

void FEquipmentPartitionShotStateItem::PostReplicatedChange(const FEquipmentPartitionShotStateList& List)
{
	PostReplicatedAdd(List);
}

void FEquipmentPartitionShotStateList::PostReplicatedReceive(const FFastArraySerializer::FPostReplicatedReceiveParameters&)
{
	if (Owner) { Owner->FinishReceivingState(); }
}
