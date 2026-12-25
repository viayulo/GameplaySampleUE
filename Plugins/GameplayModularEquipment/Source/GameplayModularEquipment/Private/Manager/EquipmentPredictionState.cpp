#include "Manager/EquipmentPredictionState.h"
#include "Net/EquipmentSequence.h"

#include "Containers/Array.h"
#include "Containers/Map.h"
#include "EquipmentInstance.h"
#include "EquipmentLog.h"
#include "EquipmentManagerComponent.h"
#include "EquipmentSlotTypes.h"
#include "Manager/EquipmentTransitionExecutor.h"
#include "Templates/Tuple.h"

uint16 FEquipmentPredictionState::AllocateRequestId()
{
	Predictions.LastRequestId() = UE::Equipment::NextRequestId(Predictions.LastRequestId());
	return Predictions.LastRequestId();
}

void FEquipmentPredictionState::ExecutePredictedRequest(
	const EEquipmentRequestKind Kind,
	const FGameplayTag SlotTag,
	const FGameplayTag PreferredPoint)
{
	if (Predictions.Overlays().Num() + Predictions.Modules().Num() + Predictions.Modes().Num() >= Predictions.Limit())
	{
		UE_LOG(LogEquipment, Warning,
			TEXT("UEquipmentManagerComponent: MaxPendingEquipRequests (%d) reached; dropping local prediction for %s."),
			Predictions.Limit(),
			*SlotTag.ToString());
		return;
	}

	FEquipmentEquipRequest Request;
	Request.Kind = Kind;
	Request.SlotTag = SlotTag;
	Request.PreferredPoint = PreferredPoint;
	Request.SwapPolicy = Manager.GetSwapPolicy();
	Request.NowTime = Manager.GetServerWorldTimeSeconds();

	FGameplayTag RejectReason;
	const TMap<FGameplayTag, FEquipmentSlotStateSnapshot> EffectiveMap = Predictions.EffectiveSlots();
	const TOptional<FEquipmentTransitionPlan> Plan = Manager.ResolveEquipPlan(Manager.GetSlotConfigs(), EffectiveMap, Request, RejectReason);
	if (!Plan.IsSet())
	{
		return;
	}

	const uint16 RequestId{ AllocateRequestId() };

	// Send before lifecycle callbacks can issue the next reliable request or replace the item.
	UEquipmentInstance* ExpectedInstance{ Plan->Steps.Last().ExpectedInstance.Get() };
	Predictions.Send(RequestId, Request, ExpectedInstance);
	FEquipmentTransitionExecutor{ Manager }.ExecutePlan(*Plan, Request.NowTime, RequestId);
}

void FEquipmentPredictionState::ReconcilePredictions(const TOptional<uint16> AckedId, bool bRejected)
{
	if (AckedId.IsSet() && *AckedId == 0)
	{
		return;
	}

	const auto ShouldRemove{ [AckedId](const uint16 RequestId)
	{
		return !AckedId.IsSet() || UE::Equipment::IsRequestIdNewerOrEqual(*AckedId, RequestId);
	} };

	TArray<TWeakObjectPtr<UEquipmentInstance>> ModuleRoots;
	for (auto It{ Predictions.Modules().CreateIterator() }; It; ++It)
	{
		if (!It.Key().IsValid() || !AckedId.IsSet() || (bRejected && ShouldRemove(It.Value().RequestId)))
		{
			ModuleRoots.Add(It.Key());
			It.RemoveCurrent();
		}
	}
	for (auto Weak : ModuleRoots)
	{
		if (auto* Root{ Weak.Get() })
		{
			FEquipmentManagerAccess::ModuleChanged(Manager, *Root);
		}
	}

	TArray<FGameplayTag> ReconciledSlots;
	for (auto It = Predictions.Overlays().CreateIterator(); It; ++It)
	{
		if (ShouldRemove(It.Value().RequestId))
		{
			ReconciledSlots.Add(It.Key());
			FEquipmentTransitionExecutor{ Manager }.ClearTransitionTimer(Predictions.Timers(), It.Key());
			It.RemoveCurrent();
		}
	}

	for (int32 Idx = Predictions.Phases().Num() - 1; Idx >= 0; --Idx)
	{
		if (ShouldRemove(Predictions.Phases()[Idx].RequestId))
		{
			ReconciledSlots.AddUnique(Predictions.Phases()[Idx].Step.SlotTag);
			Predictions.Phases().RemoveAtSwap(Idx);
		}
	}

	// Detach predictions before invoking lifecycle hooks or delegates that may issue new requests.
	TArray<TPair<FEquipmentManagerAccess::FPrediction::FModeKey, int32>> ReconciledModes;
	for (auto It = Predictions.Modes().CreateIterator(); It; ++It)
	{
		if (ShouldRemove(It.Value().RequestId))
		{
			ReconciledModes.Emplace(It.Key(), It.Value().ModeIndex);
			It.RemoveCurrent();
		}
	}

	for (const FGameplayTag& DirtySlot : ReconciledSlots)
	{
		Manager.ApplyEffectiveSlotState(DirtySlot, EEquipmentTransitionFlags::Rollback);
	}
	// Replication may already have freed a point hidden by a now-acknowledged stow.
	// Its canceled timer will never wake a later request.
	if (!ReconciledSlots.IsEmpty())
	{
		FEquipmentTransitionExecutor{ Manager }.TryAdvancePendingPhase(/*bPredicted=*/true);
	}

	for (const auto& Mode : ReconciledModes)
	{
		UEquipmentInstance* Inst{ Mode.Key.Instance.Get() };
		if (!Inst || Predictions.Modes().Contains(Mode.Key) || !Manager.FindRootSlotEntryForInstance(Inst))
		{
			continue;
		}
		const int32 CompIdx{ Mode.Key.ComponentIndex };
		const int32 AuthoritativeModeIdx{ Manager.GetEffectiveTriggerModeIndex(Inst, CompIdx) };
		if (AuthoritativeModeIdx != INDEX_NONE && AuthoritativeModeIdx != Mode.Value)
		{
			Predictions.ApplyMode(*Inst, CompIdx, AuthoritativeModeIdx);
		}
	}
	Manager.UpdateComponentTickEnabled();
}

void FEquipmentPredictionState::InvalidateStalePredictions(const FGameplayTag SlotTag)
{
	const FEquipmentSlotEntry* Entry{ Manager.GetSlotList().FindEntry(SlotTag) };
	Predictions.Phases().RemoveAll([SlotTag, Entry](const auto& Queued)
	{
		return Queued.Step.SlotTag == SlotTag && !FEquipmentTransitionExecutor::MatchesOccupant(Entry, Queued.Step.ExpectedInstance);
	});

	const FEquipmentPredictedSlotEntry* Pending{ Predictions.Overlays().Find(SlotTag) };
	if (Pending && !FEquipmentTransitionExecutor::MatchesOccupant(Entry, Pending->PredictedState.Instance))
	{
		FEquipmentTransitionExecutor{ Manager }.ClearTransitionTimer(Predictions.Timers(), SlotTag);
		Predictions.Overlays().Remove(SlotTag);
	}
}

void FEquipmentPredictionState::ClearPredictedTriggerModesForInstance(const UEquipmentInstance* Instance)
{
	if (!Instance)
	{
		return;
	}

	for (auto It = Predictions.Modes().CreateIterator(); It; ++It)
	{
		if (It.Key().Instance.Get() == Instance)
		{
			It.RemoveCurrent();
		}
	}
}
