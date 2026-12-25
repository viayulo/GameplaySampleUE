#include "Tasks/EquipmentStateTreeTask_PullTrigger.h"

#include "EquipmentInstance.h"
#include "EquipmentManagerComponent.h"
#include "EquipmentResourceTypes.h"
#include "EquipmentStateTreeHelpers.h"
#include "EquipmentTypes.h"
#include "GameFramework/Pawn.h"
#include "Math/UnrealMathUtility.h"
#include "StateTreeExecutionContext.h"
#include "StateTreeLinker.h"

bool FEquipmentStateTreeTask_PullTrigger::Link(FStateTreeLinker& Linker)
{
	Linker.LinkExternalData(PawnHandle);
	return Linker.GetStatus() == EStateTreeLinkerStatus::Succeeded;
}

struct FEquipmentAITriggerPress
{
	TWeakObjectPtr<UEquipmentManagerComponent> Manager;
	TWeakObjectPtr<UEquipmentInstance> Root;
	TWeakObjectPtr<UEquipmentInstance> Source;
	TWeakObjectPtr<UEquipmentInstance> Host;
	FEquipmentAITarget Target;
	FGameplayTag Input;
	FGameplayTag Pool;
	uint64 Id{};
	float Duration{};
	float Elapsed{};
	float SinceTap{};
	bool bLostPossession{};
	UE::Equipment::AI::FControllerSubscription Subscription;

	[[nodiscard]] bool Acquire(const FEquipmentStateTreeTask_PullTriggerInstanceData& Options)
	{
		if (!Manager.IsValid() || bLostPossession) { return false; }
		FEquipmentInputPressFilter Filter;
		Filter.bFailIfRouteActive = Options.ConflictPolicy == EEquipmentAIInputConflictPolicy::FailIfActive;
		if (Target.SlotTag.IsValid() && Options.bRequireRouteMatchesTarget)
		{
			if (!Root.IsValid() || !Source.IsValid()) { return false; }
			Filter.RequiredRoot = Root;
			Filter.RequiredConsumer = Source;
			Filter.bRequireSingleTarget = !Options.bAllowMultiTargetRoute;
		}
		Id = Manager->TryBeginInputPress(Input, Filter);
		if (bLostPossession) { Finish(EEquipmentInputEvent::Canceled); }
		return Id != 0;
	}

	void Finish(EEquipmentInputEvent Event)
	{
		UE::Equipment::AI::FinishPress(Manager.Get(), Input, Id, Event);
	}

	void OnPossessionLost()
	{
		bLostPossession = true;
		Finish(EEquipmentInputEvent::Canceled);
	}
};

EStateTreeRunStatus FEquipmentStateTreeTask_PullTrigger::EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult&) const
{
	APawn& Pawn{ Context.GetExternalData(PawnHandle) };
	auto& Data{ Context.GetInstanceData(*this) };
	if (!Pawn.HasAuthority() || !Data.InputTag.IsValid()) { return EStateTreeRunStatus::Failed; }
	const auto Target{ UE::Equipment::AI::Resolve(Pawn, Data) };
	if (!Target.Manager || (Data.SlotTag.IsValid() && (!Target.Host || !Target.Root->IsReadyForUse(0.f))))
	{
		return EStateTreeRunStatus::Failed;
	}

	const auto Press{ MakeShared<FEquipmentAITriggerPress>() };
	Data.Press = Press;
	Press->Manager = Target.Manager;
	Press->Target = Data;
	Press->Root = Target.Root;
	Press->Source = Target.Source;
	Press->Host = Target.Host;
	Press->Pool = Data.ResourceIdTag;
	Press->Input = Data.InputTag;
	Press->Duration = FMath::FRandRange(Data.MinBurstDuration, FMath::Max(Data.MinBurstDuration, Data.MaxBurstDuration));
	Press->Subscription.Bind(Pawn, Press);
	if (!Press->Acquire(Data)) { return EStateTreeRunStatus::Failed; }
	if (!UE::Equipment::AI::OwnsPress(Target.Manager, Press->Input, Press->Id))
	{
		return Data.bFailIfRouteReplaced ? EStateTreeRunStatus::Failed : EStateTreeRunStatus::Succeeded;
	}
	if (Data.Pattern == EEquipmentAITriggerPattern::TapOnce)
	{
		Press->Finish(EEquipmentInputEvent::Released);
		return EStateTreeRunStatus::Succeeded;
	}
	return EStateTreeRunStatus::Running;
}

EStateTreeRunStatus FEquipmentStateTreeTask_PullTrigger::Tick(FStateTreeExecutionContext& Context, float DeltaTime) const
{
	APawn& Pawn{ Context.GetExternalData(PawnHandle) };
	const auto& Data{ Context.GetInstanceData(*this) };
	const auto Press{ Data.Press };
	if (!Press || Press->bLostPossession || !Pawn.HasAuthority() || !Press->Manager.IsValid()) { return EStateTreeRunStatus::Failed; }
	const auto Current{ UE::Equipment::AI::Resolve(Pawn, Press->Target) };
	if (Current.Manager != Press->Manager.Get() || (Press->Target.SlotTag.IsValid() &&
		(!Current.Host || Current.Host != Press->Host.Get() || Current.Source != Press->Source.Get() || Current.Root != Press->Root.Get())))
	{
		return EStateTreeRunStatus::Failed;
	}
	if (!UE::Equipment::AI::OwnsPress(Current.Manager, Press->Input, Press->Id))
	{
		return Data.bFailIfRouteReplaced ? EStateTreeRunStatus::Failed : EStateTreeRunStatus::Succeeded;
	}
	FEquipmentResourceQuery Info;
	const bool bStop{ Data.bStopWhenEmpty && Current.Host && Current.Host->QueryResourceInfo(Press->Pool, Info)
		&& ((!Info.bInfiniteBalance && Info.CurrentAmount <= UE_KINDA_SMALL_NUMBER) || Info.bReloadBlocksTrigger) };
	Press->Elapsed += DeltaTime;
	Press->SinceTap += DeltaTime;
	if (bStop || Press->Elapsed >= Press->Duration)
	{
		Press->Finish(EEquipmentInputEvent::Released);
		return EStateTreeRunStatus::Succeeded;
	}
	if (Data.Pattern == EEquipmentAITriggerPattern::TapRepeat && Press->SinceTap >= Data.TapIntervalSeconds)
	{
		Press->SinceTap = 0.f;
		Press->Finish(EEquipmentInputEvent::Released);
		if (!Press->Acquire(Data)) { return EStateTreeRunStatus::Failed; }
	}
	return EStateTreeRunStatus::Running;
}

void FEquipmentStateTreeTask_PullTrigger::ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult&) const
{
	auto& Data{ Context.GetInstanceData(*this) };
	if (auto Press{ MoveTemp(Data.Press) })
	{
		Press->Finish(Data.bCancelOnAbort ? EEquipmentInputEvent::Canceled : EEquipmentInputEvent::Released);
	}
}
