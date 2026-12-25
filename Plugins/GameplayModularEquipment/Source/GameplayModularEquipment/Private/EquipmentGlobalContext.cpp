#include "EquipmentGlobalContext.h"

#include "EquipmentInstanceAccess.h"
#include "EquipmentInstance.h"
#include "GameFramework/Pawn.h"

bool FEquipmentGlobalContext::HasAuthority() const
{
	return Instance.HasAuthority();
}

bool FEquipmentGlobalContext::IsLocallyControlled() const
{
	return Instance.IsLocallyControlled();
}

APawn* FEquipmentGlobalContext::GetOwnerPawn() const
{
	return Instance.GetOwnerPawn();
}

void FEquipmentGlobalContext::MarkReplicatedStateDirty() const
{
	if (WritableReplicatedState().IsValid())
	{
		FEquipmentInstanceAccess::MarkDirty(*this);
	}
}

void FEquipmentGlobalContext::BindState()
{
	ReplicatedState = Instance.GetReplicatedStateView(ComponentIndex);
	LocalState = FEquipmentInstanceAccess::BindLocal(*this);
}

FStructView FEquipmentGlobalContext::WritableReplicatedState() const
{
	if (!HasAuthority() || !ReplicatedState.IsValid()) { return {}; }
	const auto Current{ FEquipmentInstanceAccess::BindReplicated(*this) };
	return Current.GetMemory() == ReplicatedState.GetMemory() && Current.GetScriptStruct() == ReplicatedState.GetScriptStruct()
		? Current : FStructView{};
}
