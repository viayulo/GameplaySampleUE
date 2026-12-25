#include "EquipmentStateTreeHelpers.h"

#include "AITypes.h"
#include "EquipmentInstance.h"
#include "EquipmentManagerComponent.h"
#include "EquipmentReloadCoordinatorComponent.h"
#include "EquipmentResourceTypes.h"
#include "GameFramework/Actor.h"

namespace UE::Equipment::AI
{
	FResolvedTarget Resolve(APawn& Pawn, const FEquipmentAITarget& Target)
	{
		FResolvedTarget Out;
		Out.Manager = Pawn.FindComponentByClass<UEquipmentManagerComponent>();
		if (!Out.Manager || !Target.SlotTag.IsValid()) { return Out; }
		Out.Root = Out.Manager->GetSlotInstance(Target.SlotTag);
		if (!IsValid(Out.Root)) { Out.Root = nullptr; return Out; }

		switch (Target.TargetScope)
		{
		case EEquipmentAITargetScope::ActiveModule:
			Out.Source = Out.Root->GetEffectiveActiveModuleInstance();
			break;
		case EEquipmentAITargetScope::ExplicitModulePath:
			Out.Source = Out.Root->ResolveModulePath(Target.ModuleSlotPath);
			break;
		case EEquipmentAITargetScope::SlotRoot:
			Out.Source = Out.Root;
			break;
		}
		if (IsValid(Out.Source))
		{
			Out.Host = Target.bUseRootWeaponHost ? Out.Root : Out.Source->GetExecutionHostInstance();
		}
		return Out;
	}

	bool QueryResource(const FResolvedTarget& Target, FGameplayTag Pool, FEquipmentResourceQuery& Info)
	{
		if (!Target.Host || !Target.Host->QueryResourceInfo(Pool, Info)) { return false; }
		Info.bCanReload &= UEquipmentReloadCoordinatorComponent::Find(Target.Manager) != nullptr;
		return true;
	}

	bool ResolveAim(const FEquipmentAIAimInputs& Inputs, FVector& Point)
	{
		if (Inputs.TargetActor)
		{
			if (!IsValid(Inputs.TargetActor)) { return false; }
			Point = Inputs.TargetActor->GetActorLocation();
			if (Inputs.bUseTargetOffsetFocalPoint) { Point += Inputs.TargetOffset; }
		}
		else
		{
			Point = Inputs.FocalPoint;
		}
		return FAISystem::IsValidLocation(Point);
	}

	bool OwnsPress(const UEquipmentManagerComponent* Manager, FGameplayTag Tag, uint64 Id)
	{
		const auto* Route{ Id && IsValid(Manager) ? Manager->GetActiveInputRoutes().Find(Tag) : nullptr };
		return Route && Route->PressId == Id;
	}

	void FinishPress(UEquipmentManagerComponent* Manager, FGameplayTag Tag, uint64& Id, EEquipmentInputEvent Event)
	{
		const bool bOwned{ OwnsPress(Manager, Tag, Id) };
		Id = 0;
		if (bOwned) { Manager->HandleRawInput(Tag, Event); }
	}
}
