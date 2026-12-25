#include "Conditions/EquipmentStateTreeCondition_ResourceCheck.h"

#include "EquipmentResourceTypes.h"
#include "EquipmentStateTreeHelpers.h"
#include "GameFramework/Pawn.h"
#include "StateTreeExecutionContext.h"
#include "StateTreeLinker.h"

bool FEquipmentStateTreeCondition_ResourceCheck::Link(FStateTreeLinker& Linker)
{
	Linker.LinkExternalData(PawnHandle);
	return Linker.GetStatus() == EStateTreeLinkerStatus::Succeeded;
}

bool FEquipmentStateTreeCondition_ResourceCheck::TestCondition(FStateTreeExecutionContext& Context) const
{
	const auto& Data{ Context.GetInstanceData(*this) };
	const auto Target{ UE::Equipment::AI::Resolve(Context.GetExternalData(PawnHandle), Data) };
	FEquipmentResourceQuery Info;
	if (!UE::Equipment::AI::QueryResource(Target, Data.ResourceIdTag, Info)) { return Data.bInvert; }
	const float Ratio{ Info.MaxCapacity > 0.f ? Info.CurrentAmount / Info.MaxCapacity : 0.f };
	const bool bInfinite{ Info.bInfiniteBalance };
	bool bPass{};
	using EMode = EEquipmentAIResourceCheck;
	switch (Data.Mode)
	{
	case EMode::HasAtLeastAmount: bPass = bInfinite || Info.CurrentAmount >= Data.Threshold; break;
	case EMode::BelowOrEqualAmount: bPass = !bInfinite && Info.CurrentAmount <= Data.Threshold; break;
	case EMode::HasAtLeastRatio: bPass = bInfinite || Ratio >= Data.Threshold; break;
	case EMode::BelowOrEqualRatio: bPass = !bInfinite && Ratio <= Data.Threshold; break;
	case EMode::IsEmpty: bPass = !bInfinite && Info.CurrentAmount <= UE_KINDA_SMALL_NUMBER; break;
	case EMode::CanReload: bPass = Info.bCanReload; break;
	case EMode::IsReloading: bPass = Info.bIsReloading; break;
	case EMode::ReloadBlocksTrigger: bPass = Info.bReloadBlocksTrigger; break;
	case EMode::IsOverheated: bPass = Info.bIsOverheated; break;
	}
	return bPass != Data.bInvert;
}
