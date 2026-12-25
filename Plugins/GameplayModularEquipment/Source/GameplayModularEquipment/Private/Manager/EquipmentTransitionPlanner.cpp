#include "Manager/EquipmentTransitionPlanner.h"

#include "EquipmentDefinition.h"
#include "EquipmentGameplayTags.h"
#include "EquipmentInstance.h"
#include "Math/UnrealMathUtility.h"
#include "Templates/UnrealTemplate.h"

void FEquipmentTransitionPlanner::CollectOccupiedPointsForSnapshot(
	const FEquipmentSlotStateSnapshot& Snapshot,
	FGameplayTagContainer& OutPoints)
{
	const bool bOccupying = Snapshot.ActivationState == EEquipmentSlotActivation::Equipping
		|| Snapshot.ActivationState == EEquipmentSlotActivation::Equipped
		|| Snapshot.ActivationState == EEquipmentSlotActivation::Unequipping;
	if (!bOccupying)
	{
		return;
	}

	if (Snapshot.ActiveWieldingPoint.IsValid())
	{
		OutPoints.AddTag(Snapshot.ActiveWieldingPoint);
	}

	if (const UEquipmentInstance* Inst = Snapshot.Instance.Get())
	{
		if (const UEquipmentDefinition* Def = Inst->GetDefinition())
		{
			OutPoints.AppendTags(Def->WieldingRule.AdditionalOccupiedPoints);
		}
	}
}

float FEquipmentTransitionPlanner::ComputeTransitionProgress(const FEquipmentSlotStateSnapshot& Snapshot, const double Now)
{
	const float PrevDur = FMath::Max(0.0f, Snapshot.TransitionDuration);
	if (PrevDur <= KINDA_SMALL_NUMBER)
	{
		return 1.0f;
	}
	const double Elapsed = FMath::Max(0.0, Now - Snapshot.TransitionStartTime);
	return FMath::Clamp(static_cast<float>(Elapsed / static_cast<double>(PrevDur)), 0.0f, 1.0f);
}

TOptional<FEquipmentTransitionPlan> FEquipmentTransitionPlanner::Resolve(
	const TArray<FEquipmentSlotConfig>& InSlotConfigs,
	const TMap<FGameplayTag, FEquipmentSlotStateSnapshot>& CurrentStates,
	const FEquipmentEquipRequest& Request,
	FGameplayTag& OutRejectReason)
{
	OutRejectReason = FGameplayTag();

	auto FindSlotOrderIndex = [&InSlotConfigs](const FGameplayTag Tag) -> int32
	{
		for (int32 Idx = 0; Idx < InSlotConfigs.Num(); ++Idx)
		{
			if (InSlotConfigs[Idx].SlotTag == Tag)
			{
				return Idx;
			}
		}
		return INDEX_NONE;
	};

	const int32 TargetSlotIdx = FindSlotOrderIndex(Request.SlotTag);
	if (TargetSlotIdx == INDEX_NONE)
	{
		OutRejectReason = EquipmentTags::RejectReason_InvalidSlot;
		return TOptional<FEquipmentTransitionPlan>();
	}

	const FEquipmentSlotStateSnapshot* TargetSnap = CurrentStates.Find(Request.SlotTag);
	const UEquipmentInstance* TargetInst = TargetSnap ? TargetSnap->Instance.Get() : nullptr;
	const UEquipmentDefinition* TargetDef = TargetInst ? TargetInst->GetDefinition() : nullptr;
	if (!TargetSnap || !TargetInst || !TargetDef)
	{
		OutRejectReason = EquipmentTags::RejectReason_EmptySlot;
		return TOptional<FEquipmentTransitionPlan>();
	}

	if (Request.Kind == EEquipmentRequestKind::Unequip)
	{
		if (TargetSnap->ActivationState != EEquipmentSlotActivation::Equipping
			&& TargetSnap->ActivationState != EEquipmentSlotActivation::Equipped)
		{
			OutRejectReason = EquipmentTags::RejectReason_Blocked;
			return TOptional<FEquipmentTransitionPlan>();
		}

		float UnequipDuration = FMath::Max(0.0f, TargetInst->EvaluateStat(EquipmentTags::Stat_UnequipDuration, TargetDef->WieldingRule.UnequipDuration));
		bool bInterrupted = false;
		if (TargetSnap->ActivationState == EEquipmentSlotActivation::Equipping)
		{
			UnequipDuration *= ComputeTransitionProgress(*TargetSnap, Request.NowTime);
			bInterrupted = true;
		}

		FEquipmentTransitionPlan Plan;
		Plan.TargetSlotTag = Request.SlotTag;
		FEquipmentTransitionStep Step;
		Step.SlotTag = Request.SlotTag;
		Step.ExpectedInstance = TargetSnap->Instance;
		Step.TargetState = EEquipmentSlotActivation::Unequipping;
		Step.ActiveWieldingPoint = TargetSnap->ActiveWieldingPoint;
		Step.Duration = UnequipDuration;
		Step.bInterrupted = bInterrupted;
		Step.PhaseIndex = 0;
		Plan.Steps.Add(MoveTemp(Step));
		return Plan;
	}

	// Equip or Swap
	const FEquipmentWieldingRule& Rule = TargetDef->WieldingRule;
	if (!Rule.bWieldable)
	{
		OutRejectReason = EquipmentTags::RejectReason_NotWieldable;
		return TOptional<FEquipmentTransitionPlan>();
	}

	TArray<FGameplayTag> CandidatePoints;
	if (Request.PreferredPoint.IsValid())
	{
		if (!Rule.IsAllowedWieldingPoint(Request.PreferredPoint))
		{
			OutRejectReason = EquipmentTags::RejectReason_InvalidPoint;
			return TOptional<FEquipmentTransitionPlan>();
		}
		CandidatePoints.Add(Request.PreferredPoint);
	}
	else
	{
		if (Rule.PreferredWieldingPoint.IsValid())
		{
			CandidatePoints.Add(Rule.PreferredWieldingPoint);
		}
		for (const FGameplayTag& AltPoint : Rule.AlternateWieldingPoints)
		{
			if (AltPoint.IsValid())
			{
				CandidatePoints.AddUnique(AltPoint);
			}
		}
	}

	if (CandidatePoints.IsEmpty())
	{
		OutRejectReason = EquipmentTags::RejectReason_NoAvailablePoint;
		return TOptional<FEquipmentTransitionPlan>();
	}

	// Precompute occupied points per slot.
	TMap<FGameplayTag, FGameplayTagContainer> OccupiedBySlot;
	for (const TPair<FGameplayTag, FEquipmentSlotStateSnapshot>& Pair : CurrentStates)
	{
		if (Pair.Key == Request.SlotTag)
		{
			continue;
		}

		FGameplayTagContainer SlotPoints;
		CollectOccupiedPointsForSnapshot(Pair.Value, SlotPoints);
		if (!SlotPoints.IsEmpty())
		{
			OccupiedBySlot.Add(Pair.Key, MoveTemp(SlotPoints));
		}
	}

	auto CollectConflictsForCandidate = [&OccupiedBySlot, &Rule](const FGameplayTag CandidatePoint) -> TArray<FGameplayTag>
	{
		FGameplayTagContainer RequiredPoints;
		RequiredPoints.AddTag(CandidatePoint);
		RequiredPoints.AppendTags(Rule.AdditionalOccupiedPoints);

		TArray<FGameplayTag> Conflicts;
		for (const TPair<FGameplayTag, FGameplayTagContainer>& Pair : OccupiedBySlot)
		{
			if (Pair.Value.HasAnyExact(RequiredPoints))
			{
				Conflicts.Add(Pair.Key);
			}
		}
		return Conflicts;
	};

	FGameplayTag ChosenPoint = CandidatePoints[0];
	TArray<FGameplayTag> ChosenConflicts = CollectConflictsForCandidate(ChosenPoint);

	if (!ChosenConflicts.IsEmpty() && CandidatePoints.Num() > 1)
	{
		for (int32 CandIdx = 1; CandIdx < CandidatePoints.Num(); ++CandIdx)
		{
			const TArray<FGameplayTag> AltConflicts = CollectConflictsForCandidate(CandidatePoints[CandIdx]);
			if (AltConflicts.IsEmpty())
			{
				ChosenPoint = CandidatePoints[CandIdx];
				ChosenConflicts.Reset();
				break;
			}
		}
	}

	// Reject no-op equip if already Equipping/Equipped on the exact chosen point with no conflicts.
	if ((TargetSnap->ActivationState == EEquipmentSlotActivation::Equipped || TargetSnap->ActivationState == EEquipmentSlotActivation::Equipping)
		&& TargetSnap->ActiveWieldingPoint == ChosenPoint
		&& ChosenConflicts.IsEmpty())
	{
		OutRejectReason = EquipmentTags::RejectReason_Blocked;
		return TOptional<FEquipmentTransitionPlan>();
	}

	struct FConflictSortItem
	{
		FGameplayTag SlotTag;
		uint64 EquipSequenceNumber = 0;
		int32 SlotOrderIndex = INDEX_NONE;
		FEquipmentSlotStateSnapshot Snapshot;
	};

	TArray<FConflictSortItem> UnequipConflicts;
	bool bHasBlockingUnequippingSlot = false;

	for (const FGameplayTag& ConflictSlot : ChosenConflicts)
	{
		const FEquipmentSlotStateSnapshot* ConflictSnap = CurrentStates.Find(ConflictSlot);
		if (!ConflictSnap)
		{
			continue;
		}

		if (ConflictSnap->ActivationState == EEquipmentSlotActivation::Unequipping)
		{
			bHasBlockingUnequippingSlot = true;
			continue;
		}

		if (ConflictSnap->ActivationState == EEquipmentSlotActivation::Equipping
			|| ConflictSnap->ActivationState == EEquipmentSlotActivation::Equipped)
		{
			FConflictSortItem Item;
			Item.SlotTag = ConflictSlot;
			Item.EquipSequenceNumber = ConflictSnap->EquipSequenceNumber;
			Item.SlotOrderIndex = FindSlotOrderIndex(ConflictSlot);
			Item.Snapshot = *ConflictSnap;
			UnequipConflicts.Add(MoveTemp(Item));
		}
	}

	// Most recently equipped is unequipped first; ties broken by SlotConfigs order.
	UnequipConflicts.Sort([](const FConflictSortItem& A, const FConflictSortItem& B)
	{
		if (A.EquipSequenceNumber != B.EquipSequenceNumber)
		{
			return A.EquipSequenceNumber > B.EquipSequenceNumber;
		}
		return A.SlotOrderIndex < B.SlotOrderIndex;
	});

	FEquipmentTransitionPlan Plan;
	Plan.TargetSlotTag = Request.SlotTag;
	Plan.ResolvedWieldingPoint = ChosenPoint;
	Plan.AdditionalOccupiedPoints = Rule.AdditionalOccupiedPoints;

	for (const FConflictSortItem& Item : UnequipConflicts)
	{
		const UEquipmentInstance* ConflictInst = Item.Snapshot.Instance.Get();
		const UEquipmentDefinition* ConflictDef = ConflictInst ? ConflictInst->GetDefinition() : nullptr;
		float ConflictUnequipDuration = ConflictDef ? FMath::Max(0.0f, ConflictInst->EvaluateStat(EquipmentTags::Stat_UnequipDuration, ConflictDef->WieldingRule.UnequipDuration)) : 0.0f;
		bool bConflictInterrupted = false;
		if (Item.Snapshot.ActivationState == EEquipmentSlotActivation::Equipping)
		{
			ConflictUnequipDuration *= ComputeTransitionProgress(Item.Snapshot, Request.NowTime);
			bConflictInterrupted = true;
		}

		FEquipmentTransitionStep ConflictStep;
		ConflictStep.SlotTag = Item.SlotTag;
		ConflictStep.ExpectedInstance = Item.Snapshot.Instance;
		ConflictStep.TargetState = EEquipmentSlotActivation::Unequipping;
		ConflictStep.ActiveWieldingPoint = Item.Snapshot.ActiveWieldingPoint;
		ConflictStep.Duration = ConflictUnequipDuration;
		ConflictStep.bInterrupted = bConflictInterrupted;
		ConflictStep.PhaseIndex = 0;
		Plan.Steps.Add(MoveTemp(ConflictStep));
	}

	float IncomingEquipDuration = FMath::Max(0.0f, TargetInst->EvaluateStat(EquipmentTags::Stat_EquipDuration, Rule.EquipDuration));
	bool bIncomingInterrupted = false;
	if (TargetSnap->ActivationState == EEquipmentSlotActivation::Unequipping)
	{
		IncomingEquipDuration *= ComputeTransitionProgress(*TargetSnap, Request.NowTime);
		bIncomingInterrupted = true;
	}

	const bool bNeedWaitForPhase0 = (Request.SwapPolicy == EEquipmentSwapPolicy::Sequential)
		&& (!UnequipConflicts.IsEmpty() || bHasBlockingUnequippingSlot);

	FEquipmentTransitionStep IncomingStep;
	IncomingStep.SlotTag = Request.SlotTag;
	IncomingStep.ExpectedInstance = TargetSnap->Instance;
	IncomingStep.TargetState = EEquipmentSlotActivation::Equipping;
	IncomingStep.ActiveWieldingPoint = ChosenPoint;
	IncomingStep.Duration = IncomingEquipDuration;
	IncomingStep.bInterrupted = bIncomingInterrupted;
	IncomingStep.PhaseIndex = bNeedWaitForPhase0 ? 1 : 0;
	Plan.Steps.Add(MoveTemp(IncomingStep));

	return Plan;
}
