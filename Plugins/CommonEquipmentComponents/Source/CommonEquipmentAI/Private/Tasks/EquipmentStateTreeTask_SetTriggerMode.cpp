#include "Tasks/EquipmentStateTreeTask_SetTriggerMode.h"

#include "EquipmentInstance.h"
#include "EquipmentManagerComponent.h"
#include "EquipmentStateTreeHelpers.h"
#include "GameFramework/Pawn.h"
#include "StateTreeExecutionContext.h"
#include "StateTreeLinker.h"

bool FEquipmentStateTreeTask_SetTriggerMode::Link(FStateTreeLinker& Linker)
{
	Linker.LinkExternalData(PawnHandle);
	return Linker.GetStatus() == EStateTreeLinkerStatus::Succeeded;
}

EStateTreeRunStatus FEquipmentStateTreeTask_SetTriggerMode::EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult&) const
{
	APawn& Pawn{ Context.GetExternalData(PawnHandle) };
	const auto& Data{ Context.GetInstanceData(*this) };
	if (!Pawn.HasAuthority()) { return EStateTreeRunStatus::Failed; }
	const auto Target{ UE::Equipment::AI::Resolve(Pawn, Data) };
	const int32 Index{ Target.Source ? Target.Source->ResolveTriggerIndex(Data.TriggerSelector) : INDEX_NONE };
	if (Index == INDEX_NONE) { return EStateTreeRunStatus::Failed; }
	const bool bChanged{ Data.bCycle ? Target.Manager->RequestCycleTriggerMode(Target.Source, Index)
		: Target.Manager->RequestSetTriggerMode(Target.Source, Index, Data.TargetModeIndex) };
	return bChanged ? EStateTreeRunStatus::Succeeded : EStateTreeRunStatus::Failed;
}
