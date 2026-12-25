#include "Manager/EquipmentTransitionExecutor.h"

#include "Containers/Array.h"
#include "Engine/World.h"
#include "EquipmentInstance.h"
#include "EquipmentManagerComponent.h"
#include "Manager/EquipmentTransitionPlanner.h"
#include "Math/UnrealMathUtility.h"
#include "Templates/Tuple.h"

bool FEquipmentTransitionExecutor::MatchesOccupant(const FEquipmentSlotEntry* Entry, const TWeakObjectPtr<UEquipmentInstance>& Expected)
{
	const UEquipmentInstance* Instance{ Expected.Get() };
	return Instance && Entry && Entry->Instance.Get() == Instance;
}

FEquipmentSlotStateSnapshot FEquipmentTransitionExecutor::ReadState(const FEquipmentSlotEntry& Entry, const bool bPredicted) const
{
	if (bPredicted)
	{
		if (const auto* Overlay{ Transitions.Overlays().Find(Entry.SlotTag) })
		{
			return Overlay->PredictedState;
		}
	}
	return FEquipmentSlotStateSnapshot::FromEntry(Entry);
}

void FEquipmentTransitionExecutor::ExecutePlan(const FEquipmentTransitionPlan& Plan, const double Now,
	const TOptional<uint16> PredictionId, const TOptional<uint64> LoadoutGeneration)
{
	const bool bPredicted{ PredictionId.IsSet() };
	auto& Queue{ Transitions.Phases(bPredicted) };
	const FEquipmentTransitionStep& Target{ Plan.Steps.Last() };
	if (!MatchesOccupant(Manager.GetSlotList().FindEntry(Target.SlotTag), Target.ExpectedInstance))
	{
		return;
	}

	FGameplayTagContainer RequiredPoints{ Plan.AdditionalOccupiedPoints };
	if (Plan.ResolvedWieldingPoint.IsValid())
	{
		RequiredPoints.AddTag(Plan.ResolvedWieldingPoint);
	}
	Queue.RemoveAll([&](const auto& Pending)
	{
		return Pending.RequiredPoints.HasAnyExact(RequiredPoints)
			|| Plan.Steps.ContainsByPredicate([&](const FEquipmentTransitionStep& Step)
			{
				return Pending.Step.SlotTag == Step.SlotTag;
			});
	});

	const auto ApplyStow{ [&](const FEquipmentTransitionStep& Step)
	{
		if (bPredicted)
		{
			ApplyPredictedStep(*PredictionId, Step, Now);
		}
		else
		{
			ApplyAuthorityStep(Step, Now, LoadoutGeneration.IsSet());
		}
	} };
	if (Target.TargetState == EEquipmentSlotActivation::Unequipping)
	{
		ApplyStow(Target);
		return;
	}

	// A nested request can supersede this plan while any earlier stow is dispatching hooks.
	// Never retain an array reference across those hooks, even for an instant swap.
	const uint64 PlanId{ Transitions.NextPlanId() };
	const auto IsThisPlan{ [PlanId](const auto& Pending) { return Pending.PlanId == PlanId; } };
	{
		auto& Pending{ Queue.AddDefaulted_GetRef() };
		Pending.PlanId = PlanId;
		Pending.RequestId = PredictionId.Get(0);
		Pending.Step = Target;
		Pending.RequiredPoints = RequiredPoints;
		Pending.LoadoutGeneration = LoadoutGeneration;
		Pending.bSequential = !LoadoutGeneration.IsSet() && Manager.GetSwapPolicy() == EEquipmentSwapPolicy::Sequential;
	}

	for (int32 Index{}; Index + 1 < Plan.Steps.Num(); ++Index)
	{
		const FEquipmentTransitionStep& Step{ Plan.Steps[Index] };
		const auto* Entry{ Manager.GetSlotList().FindEntry(Step.SlotTag) };
		if (!MatchesOccupant(Entry, Step.ExpectedInstance))
		{
			continue;
		}
		const auto Live{ ReadState(*Entry, bPredicted) };
		if (Live.Instance == Step.ExpectedInstance && Live.ActiveWieldingPoint == Step.ActiveWieldingPoint
			&& (Live.ActivationState == EEquipmentSlotActivation::Equipped || Live.ActivationState == EEquipmentSlotActivation::Equipping))
		{
			ApplyStow(Step);
		}
		if (LoadoutGeneration.IsSet() && *LoadoutGeneration != Transitions.LoadoutGeneration())
		{
			Queue.RemoveAll(IsThisPlan);
			return;
		}
		if (!Queue.ContainsByPredicate(IsThisPlan))
		{
			return;
		}
	}

	if (auto* Pending{ Queue.FindByPredicate(IsThisPlan) })
	{
		Pending->bPreparing = false;
		TryAdvancePendingPhase(bPredicted);
	}
}

void FEquipmentTransitionExecutor::TryAdvancePendingPhase(const bool bPredicted)
{
	auto& Queue{ Transitions.Phases(bPredicted) };
	for (int32 Index{}; Index < Queue.Num();)
	{
		const auto& Pending{ Queue[Index] };
		if (Pending.bPreparing)
		{
			++Index;
			continue;
		}
		if (!MatchesOccupant(Manager.GetSlotList().FindEntry(Pending.Step.SlotTag), Pending.Step.ExpectedInstance)
			|| (Pending.LoadoutGeneration.IsSet() && *Pending.LoadoutGeneration != Transitions.LoadoutGeneration()))
		{
			Queue.RemoveAt(Index);
			continue;
		}

		// Check every current occupant. A completed blocker can have been replaced, moved or re-equipped.
		bool bStowing{};
		bool bOccupied{};
		for (const FEquipmentSlotEntry& Entry : Manager.GetSlotList().Items)
		{
			if (Entry.SlotTag == Pending.Step.SlotTag)
			{
				continue;
			}
			const auto State{ ReadState(Entry, bPredicted) };
			FGameplayTagContainer Occupied;
			FEquipmentTransitionPlanner::CollectOccupiedPointsForSnapshot(State, Occupied);
			if (Occupied.HasAnyExact(Pending.RequiredPoints))
			{
				if (State.ActivationState != EEquipmentSlotActivation::Unequipping)
				{
					bOccupied = true;
					break;
				}
				bStowing = true;
			}
		}
		if (bOccupied)
		{
			Queue.RemoveAt(Index);
			continue;
		}
		if (bStowing && Pending.bSequential)
		{
			++Index;
			continue;
		}

		const FEquipmentTransitionStep Step{ Pending.Step };
		const uint16 RequestId{ Pending.RequestId };
		const bool bDirect{ Pending.LoadoutGeneration.IsSet() };
		Queue.RemoveAt(Index);
		const double Now{ Manager.GetServerWorldTimeSeconds() };
		if (bPredicted)
		{
			ApplyPredictedStep(RequestId, Step, Now);
		}
		else
		{
			ApplyAuthorityStep(Step, Now, bDirect);
		}
		// Hooks may have changed both queue order and occupancy.
		Index = 0;
	}
}

void FEquipmentTransitionExecutor::ApplyAuthorityStep(const FEquipmentTransitionStep& Step, const double Now, const bool bDirect)
{
	FEquipmentSlotEntry* Entry{ Transitions.EditSlot(Step.SlotTag) };
	if (!MatchesOccupant(Entry, Step.ExpectedInstance))
	{
		return;
	}

	ClearTransitionTimer(Transitions.AuthorityTimers(), Step.SlotTag);

	Entry->ActivationState = Step.TargetState;
	Entry->ActiveWieldingPoint = Step.ActiveWieldingPoint;
	Entry->TransitionDuration = Step.Duration;
	Entry->TransitionStartServerTime = Now;
	if (Step.TargetState == EEquipmentSlotActivation::Equipping)
	{
		Entry->EquipSequenceNumber = Transitions.NextSequence();
	}
	if (bDirect)
	{
		// Loadout restoration synthesizes lifecycle steps without playing timed transitions.
		Entry->ActivationState = Step.TargetState == EEquipmentSlotActivation::Equipping
			? EEquipmentSlotActivation::Equipped : EEquipmentSlotActivation::Slotted;
		Entry->TransitionDuration = 0.0f;
		if (Entry->ActivationState == EEquipmentSlotActivation::Slotted)
		{
			Entry->ActiveWieldingPoint = {};
			Entry->TransitionStartServerTime = 0.0;
		}
		Transitions.MarkDirty(*Entry);
		Manager.ApplyEffectiveSlotState(Step.SlotTag, EEquipmentTransitionFlags::SkipTransition | EEquipmentTransitionFlags::Synthesized);
		return;
	}
	Transitions.MarkDirty(*Entry);

	// Register before hooks so a reentrant removal or interruption can cancel this timer.
	if (UWorld* World{ Manager.GetWorld() }; World && Step.Duration > KINDA_SMALL_NUMBER)
	{
		World->GetTimerManager().SetTimer(
			Transitions.AuthorityTimers().FindOrAdd(Step.SlotTag),
			Transitions.AuthorityTimer(Step),
			Step.Duration,
			/*bInLoop=*/false);
	}
	Manager.ApplyEffectiveSlotState(Step.SlotTag, Step.bInterrupted ? EEquipmentTransitionFlags::Interrupted : EEquipmentTransitionFlags::None);
	if (Step.Duration <= KINDA_SMALL_NUMBER && !Transitions.AuthorityTimers().Contains(Step.SlotTag))
	{
		OnAuthorityTransitionTimerExpired(Step.SlotTag, Step.ExpectedInstance);
	}
	Manager.UpdateComponentTickEnabled();
}

void FEquipmentTransitionExecutor::OnAuthorityTransitionTimerExpired(
	const FGameplayTag SlotTag, const TWeakObjectPtr<UEquipmentInstance> ExpectedInstance)
{
	FEquipmentSlotEntry* Entry{ Transitions.EditSlot(SlotTag) };
	if (!MatchesOccupant(Entry, ExpectedInstance))
	{
		return;
	}
	Transitions.AuthorityTimers().Remove(SlotTag);
	Manager.UpdateComponentTickEnabled();

	if (Entry->ActivationState == EEquipmentSlotActivation::Equipping)
	{
		Entry->ActivationState = EEquipmentSlotActivation::Equipped;
		Entry->TransitionDuration = 0.0f;
		Transitions.MarkDirty(*Entry);
		Manager.ApplyEffectiveSlotState(SlotTag);
	}
	else if (Entry->ActivationState == EEquipmentSlotActivation::Unequipping)
	{
		Entry->ActivationState = EEquipmentSlotActivation::Slotted;
		Entry->ActiveWieldingPoint = FGameplayTag();
		Entry->TransitionDuration = 0.0f;
		Transitions.MarkDirty(*Entry);
		Manager.ApplyEffectiveSlotState(SlotTag);
		TryAdvancePendingPhase(/*bPredicted=*/false);
	}
}

void FEquipmentTransitionExecutor::ApplyPredictedStep(const uint16 RequestId, const FEquipmentTransitionStep& Step, const double Now)
{
	FEquipmentSlotStateSnapshot BaseSnapshot;
	const FEquipmentSlotEntry* Entry{ Manager.GetSlotList().FindEntry(Step.SlotTag) };
	if (!MatchesOccupant(Entry, Step.ExpectedInstance)
		|| !Manager.GetEffectiveSlotState(Step.SlotTag, BaseSnapshot) || BaseSnapshot.Instance != Step.ExpectedInstance)
	{
		return;
	}

	ClearTransitionTimer(Transitions.PredictedTimers(), Step.SlotTag);

	FEquipmentPredictedSlotEntry& Overlay = Transitions.Overlays().FindOrAdd(Step.SlotTag);
	Overlay.RequestId = RequestId;
	Overlay.SlotTag = Step.SlotTag;
	Overlay.bQueuedPhase = false;
	Overlay.PredictedState = BaseSnapshot;
	Overlay.PredictedState.ActivationState = Step.TargetState;
	Overlay.PredictedState.ActiveWieldingPoint = Step.ActiveWieldingPoint;
	Overlay.PredictedState.TransitionDuration = Step.Duration;
	Overlay.PredictedState.TransitionStartTime = Now;
	if (Step.TargetState == EEquipmentSlotActivation::Equipping)
	{
		Overlay.PredictedState.EquipSequenceNumber = Transitions.NextSequence();
	}

	EEquipmentTransitionFlags Flags = EEquipmentTransitionFlags::Predicted;
	if (Step.bInterrupted)
	{
		Flags |= EEquipmentTransitionFlags::Interrupted;
	}
	if (UWorld* World{ Manager.GetWorld() }; World && Step.Duration > KINDA_SMALL_NUMBER)
	{
		World->GetTimerManager().SetTimer(
			Transitions.PredictedTimers().FindOrAdd(Step.SlotTag),
			Transitions.PredictedTimer(Step, RequestId),
			Step.Duration,
			/*bInLoop=*/false);
	}
	Manager.ApplyEffectiveSlotState(Step.SlotTag, Flags);
	if (Step.Duration <= KINDA_SMALL_NUMBER)
	{
		OnPredictedTransitionTimerExpired(Step.SlotTag, Step.ExpectedInstance, RequestId);
	}
	Manager.UpdateComponentTickEnabled();
}

void FEquipmentTransitionExecutor::OnPredictedTransitionTimerExpired(
	const FGameplayTag SlotTag, const TWeakObjectPtr<UEquipmentInstance> ExpectedInstance, const uint16 RequestId)
{
	const FEquipmentSlotEntry* Entry{ Manager.GetSlotList().FindEntry(SlotTag) };
	FEquipmentPredictedSlotEntry* Overlay{ Transitions.Overlays().Find(SlotTag) };
	if (!MatchesOccupant(Entry, ExpectedInstance)
		|| !Overlay || Overlay->RequestId != RequestId || Overlay->PredictedState.Instance != ExpectedInstance)
	{
		return;
	}
	Transitions.PredictedTimers().Remove(SlotTag);
	Manager.UpdateComponentTickEnabled();

	if (Overlay->PredictedState.ActivationState == EEquipmentSlotActivation::Equipping)
	{
		Overlay->PredictedState.ActivationState = EEquipmentSlotActivation::Equipped;
		Overlay->PredictedState.TransitionDuration = 0.0f;
		Manager.ApplyEffectiveSlotState(SlotTag, EEquipmentTransitionFlags::Predicted);
	}
	else if (Overlay->PredictedState.ActivationState == EEquipmentSlotActivation::Unequipping)
	{
		Overlay->PredictedState.ActivationState = EEquipmentSlotActivation::Slotted;
		Overlay->PredictedState.ActiveWieldingPoint = FGameplayTag();
		Overlay->PredictedState.TransitionDuration = 0.0f;
		Manager.ApplyEffectiveSlotState(SlotTag, EEquipmentTransitionFlags::Predicted);
		TryAdvancePendingPhase(/*bPredicted=*/true);
	}
}

void FEquipmentTransitionExecutor::ClearTransitionTimer(TMap<FGameplayTag, FTimerHandle>& Timers, const FGameplayTag SlotTag)
{
	FTimerHandle Handle;
	if (Timers.RemoveAndCopyValue(SlotTag, Handle))
	{
		if (UWorld* World{ Manager.GetWorld() })
		{
			World->GetTimerManager().ClearTimer(Handle);
		}
	}
}

void FEquipmentTransitionExecutor::ClearAllTransitionTimers()
{
	if (UWorld* World = Manager.GetWorld())
	{
		FTimerManager& TimerManager = World->GetTimerManager();
		for (TPair<FGameplayTag, FTimerHandle>& Pair : Transitions.AuthorityTimers())
		{
			TimerManager.ClearTimer(Pair.Value);
		}
		for (TPair<FGameplayTag, FTimerHandle>& Pair : Transitions.PredictedTimers())
		{
			TimerManager.ClearTimer(Pair.Value);
		}
	}
	Transitions.AuthorityTimers().Reset();
	Transitions.PredictedTimers().Reset();
}
