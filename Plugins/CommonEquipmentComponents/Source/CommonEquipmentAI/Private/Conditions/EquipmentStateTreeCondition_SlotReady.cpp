#include "Conditions/EquipmentStateTreeCondition_SlotReady.h"

#include "EquipmentInstance.h"
#include "EquipmentManagerComponent.h"
#include "EquipmentSlotTypes.h"
#include "EquipmentStateTreeHelpers.h"
#include "GameFramework/Pawn.h"
#include "StateTreeExecutionContext.h"
#include "StateTreeLinker.h"

bool FEquipmentStateTreeCondition_SlotReady::Link(FStateTreeLinker& Linker)
{
	Linker.LinkExternalData(PawnHandle);
	return Linker.GetStatus() == EStateTreeLinkerStatus::Succeeded;
}

bool FEquipmentStateTreeCondition_SlotReady::TestCondition(FStateTreeExecutionContext& Context) const
{
	const auto& Data{ Context.GetInstanceData(*this) };
	const auto Target{ UE::Equipment::AI::Resolve(Context.GetExternalData(PawnHandle), Data) };
	FEquipmentSlotStateSnapshot State;
	const bool bReady{ Target.Host && Target.Root->IsReadyForUse(Data.Tolerance)
		&& (!Data.RequiredWieldingPoint.IsValid() || (Target.Manager->GetEffectiveSlotState(Data.SlotTag, State)
			&& State.ActiveWieldingPoint == Data.RequiredWieldingPoint)) };
	return bReady != Data.bInvert;
}
