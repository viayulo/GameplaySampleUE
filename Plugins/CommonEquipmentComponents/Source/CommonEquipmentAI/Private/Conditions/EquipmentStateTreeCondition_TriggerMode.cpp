#include "Conditions/EquipmentStateTreeCondition_TriggerMode.h"

#include "EquipmentInstance.h"
#include "EquipmentManagerComponent.h"
#include "EquipmentStateTreeHelpers.h"
#include "GameFramework/Pawn.h"
#include "StateTreeExecutionContext.h"
#include "StateTreeLinker.h"

bool FEquipmentStateTreeCondition_TriggerMode::Link(FStateTreeLinker& Linker)
{
	Linker.LinkExternalData(PawnHandle);
	return Linker.GetStatus() == EStateTreeLinkerStatus::Succeeded;
}

bool FEquipmentStateTreeCondition_TriggerMode::TestCondition(FStateTreeExecutionContext& Context) const
{
	const auto& Data{ Context.GetInstanceData(*this) };
	const auto Target{ UE::Equipment::AI::Resolve(Context.GetExternalData(PawnHandle), Data) };
	const int32 Index{ Target.Source ? Target.Source->ResolveTriggerIndex(Data.TriggerSelector) : INDEX_NONE };
	const bool bMatches{ Index != INDEX_NONE && Data.ExpectedModeIndex >= 0
		&& Target.Manager->GetEffectiveTriggerModeIndex(Target.Source, Index) == Data.ExpectedModeIndex };
	return bMatches != Data.bInvert;
}
