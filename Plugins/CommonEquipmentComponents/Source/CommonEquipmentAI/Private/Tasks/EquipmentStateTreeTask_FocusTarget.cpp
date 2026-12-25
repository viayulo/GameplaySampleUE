#include "Tasks/EquipmentStateTreeTask_FocusTarget.h"

#include "AIController.h"
#include "AITypes.h"
#include "Containers/Map.h"
#include "EquipmentStateTreeHelpers.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Pawn.h"
#include "StateTreeExecutionContext.h"
#include "StateTreeLinker.h"
#include "UObject/ObjectKey.h"

bool FEquipmentStateTreeTask_FocusTarget::Link(FStateTreeLinker& Linker)
{
	Linker.LinkExternalData(PawnHandle);
	Linker.LinkExternalData(AIControllerHandle);
	return Linker.GetStatus() == EStateTreeLinkerStatus::Succeeded;
}

namespace UE::Equipment::AI
{
	// Only the last writer at a priority may release it, even for identical target actors.
	static TMap<FObjectKey, TMap<uint8, uint64>> FocusOwners;
	static uint64 NextFocusToken{};
}

struct FEquipmentAIFocusGuard
{
	UE::Equipment::AI::FControllerSubscription Subscription;
	TWeakObjectPtr<AAIController> Controller;
	TWeakObjectPtr<AActor> Actor;
	FVector Location{ FAISystem::InvalidLocation };
	uint64 Token{};
	uint8 Priority{};
	bool bArmed{};
	bool bActor{};

	[[nodiscard]] bool Apply(const FEquipmentAIAimInputs& Inputs)
	{
		using namespace UE::Equipment::AI;
		auto* AI{ Controller.Get() };
		FVector Point;
		if (!AI || !ResolveAim(Inputs, Point)) { return false; }
		if (!Token)
		{
			for (auto It{ FocusOwners.CreateIterator() }; It; ++It)
			{
				if (!It.Key().ResolveObjectPtr()) { It.RemoveCurrent(); }
			}
		}
		Token = ++NextFocusToken;
		FocusOwners.FindOrAdd(FObjectKey{ AI }).Add(Priority, Token);
		bActor = Inputs.TargetActor && !Inputs.bUseTargetOffsetFocalPoint;
		Actor = Inputs.TargetActor.Get();
		Location = Point;
		if (bActor) { AI->SetFocus(Actor.Get(), Priority); }
		else { AI->SetFocalPoint(Point, Priority); }
		return true;
	}

	void OnPossessionLost()
	{
		auto* AI{ Controller.Get() };
		Controller.Reset();
		if (!AI || !Token) { return; }
		auto* Owners{ UE::Equipment::AI::FocusOwners.Find(FObjectKey{ AI }) };
		if (!Owners || Owners->FindRef(Priority) != Token) { return; }
		Owners->Remove(Priority);
		if (Owners->IsEmpty()) { UE::Equipment::AI::FocusOwners.Remove(FObjectKey{ AI }); }
		auto* Current{ AI->GetFocusActorForPriority(Priority) };
		if (bArmed && (bActor ? Current && Current == Actor.Get() : !Current && AI->GetFocalPointForPriority(Priority) == Location))
		{
			AI->ClearFocus(Priority);
		}
	}

	~FEquipmentAIFocusGuard() { OnPossessionLost(); }
};

EStateTreeRunStatus FEquipmentStateTreeTask_FocusTarget::EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult&) const
{
	APawn& Pawn{ Context.GetExternalData(PawnHandle) };
	auto& Data{ Context.GetInstanceData(*this) };
	auto& AI{ Context.GetExternalData(AIControllerHandle) };
	if (AI.GetPawn() != &Pawn || !Pawn.HasAuthority()) { return EStateTreeRunStatus::Failed; }
	const auto Guard{ MakeShared<FEquipmentAIFocusGuard>() };
	Data.Guard = Guard;
	Guard->Controller = &AI;
	Guard->Priority = Data.FocusPriority;
	Guard->bArmed = Data.bClearFocusOnExit;
	Guard->Subscription.Bind(Pawn, Guard);
	return Guard->Apply(Data) ? EStateTreeRunStatus::Running : EStateTreeRunStatus::Failed;
}

EStateTreeRunStatus FEquipmentStateTreeTask_FocusTarget::Tick(FStateTreeExecutionContext& Context, float DeltaTime) const
{
	const auto& Data{ Context.GetInstanceData(*this) };
	return Data.Guard && Data.Guard->Controller.IsValid() && (!Data.bUpdateEveryTick || Data.Guard->Apply(Data))
		? EStateTreeRunStatus::Running : EStateTreeRunStatus::Failed;
}

void FEquipmentStateTreeTask_FocusTarget::ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult&) const
{
	Context.GetInstanceData(*this).Guard.Reset();
}
