#include "Tasks/EquipmentStateTreeTask_EquipSlot.h"

#include "EquipmentInstance.h"
#include "EquipmentManagerComponent.h"
#include "EquipmentSlotTypes.h"
#include "EquipmentStateTreeHelpers.h"
#include "EquipmentTypes.h"
#include "GameFramework/Pawn.h"
#include "StateTreeExecutionContext.h"
#include "StateTreeLinker.h"

bool FEquipmentStateTreeTask_EquipSlot::Link(FStateTreeLinker& Linker)
{
	Linker.LinkExternalData(PawnHandle);
	return Linker.GetStatus() == EStateTreeLinkerStatus::Succeeded;
}

EStateTreeRunStatus FEquipmentStateTreeTask_EquipSlot::EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult&) const
{
	APawn& Pawn{ Context.GetExternalData(PawnHandle) };
	auto& Data{ Context.GetInstanceData(*this) };
	auto* Manager{ Pawn.FindComponentByClass<UEquipmentManagerComponent>() };
	if (!Pawn.HasAuthority() || !Manager) { return EStateTreeRunStatus::Failed; }
	Data.BoundManager = Manager;
	Data.BoundSlotTag = Data.SlotTag;
	Data.BoundPreferredPoint = Data.PreferredPoint;
	Data.BoundAction = Data.Action;
	Data.Elapsed = 0.f;
	Data.ExpectedInstance = Manager->GetSlotInstance(Data.BoundSlotTag);
	FEquipmentSlotStateSnapshot State;
	if (!Data.ExpectedInstance.IsValid() || !Manager->GetEffectiveSlotState(Data.BoundSlotTag, State)) { return EStateTreeRunStatus::Failed; }
	const bool bStow{ Data.BoundAction == EEquipmentAIEquipAction::Unequip };
	if (bStow ? State.ActivationState == EEquipmentSlotActivation::Slotted
		: State.ActivationState == EEquipmentSlotActivation::Equipped
			&& (!Data.BoundPreferredPoint.IsValid() || State.ActiveWieldingPoint == Data.BoundPreferredPoint))
	{
		return EStateTreeRunStatus::Succeeded;
	}

	FEquipmentEquipRequest Request;
	Request.Kind = bStow ? EEquipmentRequestKind::Unequip :
		Data.BoundAction == EEquipmentAIEquipAction::Swap ? EEquipmentRequestKind::Swap : EEquipmentRequestKind::Equip;
	Request.SlotTag = Data.BoundSlotTag;
	Request.PreferredPoint = Data.BoundPreferredPoint;
	Request.SwapPolicy = Manager->GetSwapPolicy();
	Request.NowTime = Manager->GetServerWorldTimeSeconds();
	FGameplayTag Rejection;
	if (!UEquipmentManagerComponent::ResolveEquipPlan(Manager->GetSlotConfigs(), Manager->GetSlotList(), Request, Rejection).IsSet())
	{
		return EStateTreeRunStatus::Failed;
	}
	switch (Data.BoundAction)
	{
	case EEquipmentAIEquipAction::Equip: Manager->RequestEquipSlot(Data.BoundSlotTag, Data.BoundPreferredPoint); break;
	case EEquipmentAIEquipAction::Swap: Manager->RequestSwapToSlot(Data.BoundSlotTag, Data.BoundPreferredPoint); break;
	case EEquipmentAIEquipAction::Unequip: Manager->RequestUnequipSlot(Data.BoundSlotTag); break;
	}
	return Data.bWaitUntilReady ? EStateTreeRunStatus::Running : EStateTreeRunStatus::Succeeded;
}

EStateTreeRunStatus FEquipmentStateTreeTask_EquipSlot::Tick(FStateTreeExecutionContext& Context, float DeltaTime) const
{
	auto& Data{ Context.GetInstanceData(*this) };
	auto* Manager{ Data.BoundManager.Get() };
	auto* Instance{ Data.ExpectedInstance.Get() };
	FEquipmentSlotStateSnapshot State;
	Data.Elapsed += DeltaTime;
	if (!Manager || !Instance || Manager->GetSlotInstance(Data.BoundSlotTag) != Instance
		|| !Manager->GetEffectiveSlotState(Data.BoundSlotTag, State)
		|| (Data.TimeoutSeconds > 0.f && Data.Elapsed > Data.TimeoutSeconds)) { return EStateTreeRunStatus::Failed; }
	const bool bReady{ Data.BoundAction == EEquipmentAIEquipAction::Unequip
		? State.ActivationState == EEquipmentSlotActivation::Slotted
		: Instance->IsReadyForUse(0.f) && (!Data.BoundPreferredPoint.IsValid() || State.ActiveWieldingPoint == Data.BoundPreferredPoint) };
	return bReady ? EStateTreeRunStatus::Succeeded : EStateTreeRunStatus::Running;
}

void FEquipmentStateTreeTask_EquipSlot::ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult&) const
{
	auto& Data{ Context.GetInstanceData(*this) };
	Data.ExpectedInstance.Reset();
	Data.BoundManager.Reset();
}
