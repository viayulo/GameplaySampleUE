#include "Tasks/EquipmentStateTreeTask_SetActiveModule.h"

#include "EquipmentManagerComponent.h"
#include "EquipmentStateTreeHelpers.h"
#include "GameFramework/Pawn.h"
#include "StateTreeExecutionContext.h"
#include "StateTreeLinker.h"

bool FEquipmentStateTreeTask_SetActiveModule::Link(FStateTreeLinker& Linker)
{
	Linker.LinkExternalData(PawnHandle);
	return Linker.GetStatus() == EStateTreeLinkerStatus::Succeeded;
}

EStateTreeRunStatus FEquipmentStateTreeTask_SetActiveModule::EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult&) const
{
	APawn& Pawn{ Context.GetExternalData(PawnHandle) };
	const auto& Data{ Context.GetInstanceData(*this) };
	auto* Manager{ Pawn.FindComponentByClass<UEquipmentManagerComponent>() };
	return Pawn.HasAuthority() && Manager && Manager->RequestSetActiveModule(Manager->GetSlotInstance(Data.SlotTag), Data.ModuleSlotPath)
		? EStateTreeRunStatus::Succeeded : EStateTreeRunStatus::Failed;
}
