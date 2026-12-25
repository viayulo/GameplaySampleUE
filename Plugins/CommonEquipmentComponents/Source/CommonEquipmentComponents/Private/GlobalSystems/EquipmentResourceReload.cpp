#include "GlobalSystems/EquipmentResourceReload.h"
#include "Components/EquipmentChambers.h"
#include "Components/EquipmentReloadRules.h"
#include "UObject/ObjectKey.h"

#include "Containers/AllowShrinking.h"
#include "CommonEquipmentLog.h"
#include "Engine/World.h"
#include "Logging/StructuredLog.h"
#include "EquipmentActorInterface.h"
#include "EquipmentGameplayTags.h"
#include "EquipmentInstance.h"
#include "EquipmentManagerComponent.h"
#include "EquipmentReloadCoordinatorComponent.h"
#include "EquipmentReloadBlueprintLibrary.h"
#include "EquipmentReloadHistory.h"
#include "EquipmentReloadEvents.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Pawn.h"
#include "Math/UnrealMathUtility.h"
#include "Misc/Crc.h"
#include "GlobalSystems/EquipmentActorPresentation.h"
#include "GlobalSystems/EquipmentGlobalSystem_Resource.h"
#include "Hands/EquipmentHandInteractionComponent.h"
#include "StructUtils/InstancedStruct.h"

namespace UE::CommonEquipment::Reload
{
	using FPool = FEquipmentComponent_Resource;
	using FState = FEquipmentReloadState;
	using FRecord = FEquipmentReloadTransitionRecord;
	using FStage = FEquipmentReloadStageDefinition;
	using EEvent = EEquipmentReloadEventType;
	using EMode = EEquipmentReloadStageCommitMode;
	using EPolicy = EEquipmentReloadInterruptPolicy;
	using EGate = EEquipmentReloadStageCompletionMode;
	using EDisposition = EEquipmentReloadDisposition;
	using ESignal = EEquipmentReloadSignalType;
	using ECause = EEquipmentReloadCause;
	using EStatus = EEquipmentReloadStatus;

	[[nodiscard]] static uint32 Semantics(const FStage& Stage)
	{
		uint32 Hash{ FCrc::StrCrc32(*Stage.InteractionTag.ToString(), static_cast<uint32>(Stage.CompletionMode)) };
		Hash = FCrc::StrCrc32(*Stage.FinishLoopTag.ToString(), Hash);
		return HashCombineFast(Hash, GetTypeHash(Stage.EarliestInteractionFraction));
	}

	[[nodiscard]] static uint32 Signature(const FPool& Comp)
	{
		uint32 Hash{};
		for (const auto& Stage : Comp.ReloadStages)
		{
			Hash = FCrc::StrCrc32(*Stage.StageTag.ToString(), Hash);
			Hash = HashCombineFast(Hash, static_cast<uint32>(Stage.Condition) | (static_cast<uint32>(Stage.CommitMode) << 4)
				| (Stage.bLoopUntilFull << 8) | (Stage.bBlocksTriggerAfterCompletion << 9));
			Hash = HashCombineFast(Hash, Semantics(Stage));
		}
		return Hash;
	}

	[[nodiscard]] static float Progress(const FState& R, double Now)
	{
		if (!R.bIsReloading)
		{
			return R.bSavedTimeSatisfied ? 1.0f : R.SavedStageProgress;
		}
		if (R.bTimeSatisfied) { return 1.0f; }
		return R.ActiveStageDuration > 0.0f
			? static_cast<float>(FMath::Clamp((Now - R.ActiveStageStartServerTime) / R.ActiveStageDuration, 0.0, 1.0)) : 0.0f;
	}

	[[nodiscard]] static float Scale(const FPool& Comp, const UEquipmentInstance& Item, FReloadPath Path)
	{
		float Base{};
		for (const auto& Stage : Comp.ReloadStages)
		{
			if (Applies(Stage, Path))
			{
				Base += Stage.Duration;
			}
		}
		const float Total{ Item.EvaluateStat(EquipmentTags::Stat_ReloadDuration, Base) };
		return Base > KINDA_SMALL_NUMBER && FMath::IsFinite(Total) ? FMath::Max(0.0f, Total / Base) : 1.0f;
	}

	[[nodiscard]] static bool CanFill(const FEquipmentResourceQuery& Info)
	{
		return (Info.bIsOverheated || Info.CurrentAmount + KINDA_SMALL_NUMBER < Info.MaxCapacity)
			&& (Info.bHasInfiniteReserve || Info.ReserveAmount > KINDA_SMALL_NUMBER);
	}

	struct [[nodiscard]] FReloadTransfer
	{
		float Base{};
		float Desired{};
	};

	// Reload requests can be partially filled. Do not discard a loaded magazine on a refused transfer.
	static FReloadTransfer PlanTransfer(const FPool& Comp, const FStage& Stage, const FEquipmentResourceQuery& Info)
	{
		if (!CanFill(Info) || Stage.CommitMode == EMode::None)
		{
			return {};
		}
		// The reload limit includes only positions retained outside the replacement magazine.
		const float Retained{ Comp.MaxCapacity > 0 ? Info.MaxCapacity - Comp.MaxCapacity : 0.0f };
		const float Base{ Stage.CommitMode == EMode::FullMagazine && Comp.bDiscardRemainingOnReload ? Retained : Info.CurrentAmount };
		const float Missing{ FMath::Max(0.0f, Info.MaxCapacity - Base) };
		return { Base, Stage.CommitMode == EMode::SingleUnit ? FMath::Min(1.0f, Missing) : Missing };
	}

	[[nodiscard]] static bool HasCursor(const FState& R)
	{
		return R.bHasSavedProgress || R.MandatoryStageTag.IsValid();
	}

	[[nodiscard]] static int32 Cursor(const FPool& Comp, const FState& R, FReloadPath Path, bool bCanFill)
	{
		if (R.bIsReloading)
		{
			return IndexOf(Comp, R.ActiveStageTag);
		}
		if (!HasCursor(R))
		{
			return Next(Comp, INDEX_NONE, Path);
		}
		const int32 Index{ IndexOf(Comp, R.bHasSavedProgress ? R.ResumeStageTag : R.MandatoryStageTag) };
		if (Index != INDEX_NONE && !bCanFill && Comp.ReloadStages[Index].CommitMode == EMode::SingleUnit)
		{
			const int32 Recovery{ Next(Comp, Index, Path, true) };
			if (Recovery != INDEX_NONE || !R.bTriggerBlockedByReload)
			{
				return Recovery;
			}
		}
		return Index;
	}

	[[nodiscard]] static FEquipmentReloadStepResult Step(const FEquipmentGlobalContext& Context, const FPool& Comp, const FState& R, double Now);

	void Describe(const FEquipmentGlobalContext& Context, const FPool& Comp, const FState& R,
		const FEquipmentChamberState& Chambers, double Now, FEquipmentResourceQuery& Info)
	{
		const FReloadPath Path{ R.bIsReloading || HasCursor(R) ? R.bReloadStartedEmpty : Info.CurrentAmount <= KINDA_SMALL_NUMBER,
			Chambers.LoadedMask == 0 };
		if (Chamber::Enabled(Comp))
		{
			Info.ReserveAmount = FMath::FloorToFloat(Info.ReserveAmount);
			if (Comp.MaxCapacity > 0)
			{
				const bool bReplaceChambers{ !Comp.bRetainChamberedRoundsOnReload && Comp.ReloadStages.ContainsByPredicate(
					[Path](const FStage& Stage) { return Stage.CommitMode == EMode::FullMagazine && Applies(Stage, Path); }) };
				Info.MaxCapacity = Comp.MaxCapacity + (bReplaceChambers ? 0 : Chamber::Count(Chambers));
			}
		}
		const bool bFill{ CanFill(Info) };
		const int32 Start{ Cursor(Comp, R, Path, bFill) };
		Info.bIsReloading = R.bIsReloading;
		Info.bReloadBlocksTrigger = R.bTriggerBlockedByReload;
		Info.bHasSavedReloadProgress = !R.bIsReloading && HasCursor(R);
		Info.ActiveReloadStageTag = R.ActiveStageTag;
		Info.ActiveReloadStageIndex = R.bIsReloading ? Start : INDEX_NONE;
		Info.ActiveStageDuration = R.ActiveStageDuration;
		Info.ActiveStageStartServerTime = R.ActiveStageStartServerTime;
		Info.SavedReloadStageProgress = R.bSavedTimeSatisfied ? 1.0f : R.SavedStageProgress;
		Info.ReloadStageProgress = Progress(R, Now);
		Info.MandatoryReloadStageTag = R.MandatoryStageTag;
		Info.LastCompletedReloadStageTag = R.LastCompletedStageTag;
		Info.CompletedLoopIterations = R.CompletedLoopIterations;
		if (R.bIsReloading)
		{
			const auto Live{ Step(Context, Comp, R, Now) };
			Info.ReloadEntry = Live.Key;
			Info.CompletionMode = Live.CompletionMode;
			Info.InteractionTag = Live.InteractionTag;
			Info.FinishLoopTag = Live.FinishLoopTag;
			Info.bTimeSatisfied = Live.bTimeSatisfied;
			Info.bInteractionSatisfied = Live.bInteractionSatisfied;
			Info.bEntryConfirmed = Live.bConfirmed;
			Info.GateRevision = Live.GateRevision;
			Info.bHasReloadTimer = R.ActiveStageDuration > 0.0f && !Live.bTimeSatisfied;
			Info.bWaitingForReloadInteraction = Live.bWaitingForInteraction;
			if (Live.bTimeSatisfied) { Info.ReloadStageProgress = 1.0f; }
			Info.bRequiresContinuousRefresh |= Info.bHasReloadTimer;
			if (auto* Reload{ UEquipmentReloadCoordinatorComponent::Find(Context.Manager) }) { Reload->DescribeReloadInput(Context.Instance, Info, Live.bWindowOpen); }
		}
		Info.bCanReload = !R.bIsReloading && Start != INDEX_NONE && !Validate(Comp, false) && (bFill || R.bTriggerBlockedByReload
			|| (HasCursor(R) && Comp.ReloadStages[Start].CommitMode == EMode::None));
		FEquipmentHoldingState Holding;
		if (Info.bCanReload && UEquipmentHandInteractionComponent::GetHoldingState(&Context.Instance, Holding))
		{
			Info.bCanReload = Holding.Capabilities.bCanReload;
		}
		const float Factor{ R.bIsReloading ? R.DurationScale : Scale(Comp, Context.Instance, Path) };
		const float Missing{ FMath::Max(0.0f, Info.MaxCapacity - Info.CurrentAmount) };
		const float Available{ Info.bHasInfiniteReserve ? Missing : FMath::Min(Missing, Info.ReserveAmount) };
		for (int32 I{}; I < Comp.ReloadStages.Num(); ++I)
		{
			const auto& Stage{ Comp.ReloadStages[I] };
			if (!Applies(Stage, Path))
			{
				continue;
			}
			++Info.TotalReloadStages;
			const bool bDone{ I < Start };
			Info.CompletedReloadStageCount += bDone ? 1 : 0;
			const float Duration{ Factor * Stage.Duration };
			const int32 Remaining{ Stage.bLoopUntilFull ? FMath::Max(1, FMath::CeilToInt(Available)) : 1 };
			const int32 Inserted{ Stage.bLoopUntilFull && (I == Start || R.LastCompletedStageTag == Stage.StageTag) ? R.CompletedLoopIterations : 0 };
			Info.TotalReloadDuration += Duration * (bDone ? FMath::Max(1, Inserted) : Remaining + Inserted);
			if (!bDone && (R.bIsReloading || Info.bCanReload))
			{
				Info.bReloadDurationIsIndeterminate |= (Stage.CompletionMode == EGate::Interaction || Stage.CompletionMode == EGate::TimedAndInteraction)
					&& (I != Start || !R.bInteractionSatisfied || Remaining > 1);
				const float Fraction{ I == Start && (R.bIsReloading || R.ResumeStageTag == Stage.StageTag) ? Info.ReloadStageProgress : 0.0f };
				Info.RemainingReloadDuration += Duration * (Remaining - Fraction);
			}
		}
	}

	static void Pause(const FPool& Comp, FState& R, double Now)
	{
		const int32 Index{ IndexOf(Comp, R.ActiveStageTag) };
		const bool bInteractive{ Index != INDEX_NONE && Comp.ReloadStages[Index].CompletionMode != EGate::Timed };
		R.bSavedTimeSatisfied = Comp.ReloadInterruptPolicy == EPolicy::PreservePartialStageTime && bInteractive
			&& Comp.ReloadStages[Index].CompletionMode == EGate::TimedAndInteraction
			&& (R.bTimeSatisfied || Now >= R.ActiveStageStartServerTime + R.ActiveStageDuration);
		R.SavedStageProgress = !R.bSavedTimeSatisfied && Comp.ReloadInterruptPolicy == EPolicy::PreservePartialStageTime
			? FMath::Min(Progress(R, Now), 1.0f - SMALL_NUMBER * 10.0f) : 0.0f;
		R.bHasSavedProgress = Comp.ReloadInterruptPolicy != EPolicy::ResetAllStages
			&& (bInteractive || R.LastCompletedStageTag.IsValid() || R.SavedStageProgress > 0);
		R.bTimeSatisfied = R.bInteractionSatisfied = false;
		R.GateRevision = 0;
		R.ResumeStageTag = R.bHasSavedProgress ? R.ActiveStageTag : R.MandatoryStageTag;
		if (!R.bHasSavedProgress)
		{
			R.CompletedLoopIterations = 0;
		}
		R.bIsReloading = false;
		R.ActiveStageTag = {};
		R.ActiveStageDuration = 0;
		R.ActiveStageStartServerTime = 0;
	}

	// Persist the operation separately from its timing. A tag that changed from chamber
	// to a transfer cannot safely inherit a half-finished chamber or charge reserve.
	[[nodiscard]] static uint8 Role(const FStage& Stage)
	{
		return 1 + static_cast<uint8>(Stage.CommitMode) + (Stage.bLoopUntilFull ? 4 : 0);
	}

	FState Snapshot(const FPool& Comp, FState R, const FEquipmentChamberState& Chambers, double Now, bool bRestore)
	{
		if (R.bIsReloading)
		{
			Pause(Comp, R, Now);
		}
		FState Saved{};
		if (!HasCursor(R))
		{
			return Saved;
		}
		Saved.PathSignature = Signature(Comp);
		Saved.bReloadStartedEmpty = R.bReloadStartedEmpty;
		const FReloadPath Path{ R.bReloadStartedEmpty, Chambers.LoadedMask == 0 };
		const bool bCompatible{ !bRestore || R.PathSignature == Saved.PathSignature };
		const int32 Last{ IndexOf(Comp, R.LastCompletedStageTag) };
		if (Last != INDEX_NONE)
		{
			Saved.LastCompletedStageTag = R.LastCompletedStageTag;
		}
		const auto MatchesRole{ [&](int32 Index, uint8 SavedRole)
		{
			return Index != INDEX_NONE && Applies(Comp.ReloadStages[Index], Path)
				&& (bCompatible || SavedRole == Role(Comp.ReloadStages[Index]));
		} };
		int32 Required{ IndexOf(Comp, R.MandatoryStageTag) };
		if (R.bTriggerBlockedByReload)
		{
			if (!MatchesRole(Required, R.MandatoryRole) || Required <= Last)
			{
				Required = INDEX_NONE;
				// Only map a renamed operation after a known predecessor. Do not replay
				// a withdrawal whose relative order can no longer be established.
				for (int32 I{ Last + 1 }; Last != INDEX_NONE && I < Comp.ReloadStages.Num(); ++I)
				{
					if (Applies(Comp.ReloadStages[I], Path) && Role(Comp.ReloadStages[I]) == R.MandatoryRole)
					{
						Required = I;
						break;
					}
				}
			}
			if (Required == INDEX_NONE)
			{
				UE_LOGFMT(LogCommonEquipment, Warning, "Reload recovery stage {Stage} no longer exists for {Pool}. Clearing the lock and preserving ammunition.",
					R.MandatoryStageTag.ToString(), Comp.ResourceIdTag.ToString());
				return Saved;
			}
			Saved.MandatoryStageTag = Comp.ReloadStages[Required].StageTag;
			Saved.MandatoryRole = Role(Comp.ReloadStages[Required]);
			Saved.bTriggerBlockedByReload = true;
		}
		const int32 CursorIndex{ IndexOf(Comp, R.ResumeStageTag) };
		if (Comp.bPersistReloadProgress && R.bHasSavedProgress && MatchesRole(CursorIndex, R.ResumeRole)
			&& R.CompletedLoopIterations >= 0 && R.CompletedLoopIterations < MAX_int32
			&& FMath::IsFinite(R.SavedStageProgress) && R.SavedStageProgress >= 0 && R.SavedStageProgress < 1)
		{
			const auto& Stage{ Comp.ReloadStages[CursorIndex] };
			const bool bRepeat{ CursorIndex == Last && Stage.bLoopUntilFull && R.CompletedLoopIterations > 0 };
			const bool bSameInput{ bCompatible || R.ResumeSemantics == Semantics(Stage) };
			if (bSameInput && (CursorIndex > Last || bRepeat) && (!Saved.bTriggerBlockedByReload || CursorIndex == Required
				|| (bRepeat && Next(Comp, CursorIndex, Path) == Required)))
			{
				Saved.bHasSavedProgress = true;
				Saved.ResumeStageTag = R.ResumeStageTag;
				Saved.ResumeRole = Role(Stage);
				Saved.ResumeSemantics = Semantics(Stage);
				Saved.bSavedTimeSatisfied = R.bSavedTimeSatisfied && Stage.CompletionMode == EGate::TimedAndInteraction;
				Saved.SavedStageProgress = R.SavedStageProgress;
				Saved.CompletedLoopIterations = R.CompletedLoopIterations;
			}
		}
		return Saved;
	}

	void Drained(const FPool& Comp, FState& R)
	{
		if (!HasCursor(R) || R.bTriggerBlockedByReload || R.bReloadStartedEmpty)
		{
			return;
		}
		R.bReloadStartedEmpty = true;
		const int32 Last{ IndexOf(Comp, R.LastCompletedStageTag) };
		const int32 Start{ R.CompletedLoopIterations > 0 && Last != INDEX_NONE && R.ResumeStageTag == R.LastCompletedStageTag ? Last - 1 : Last };
		const int32 I{ Next(Comp, Start, { true, true }) };
		if (I == INDEX_NONE || Comp.ReloadStages[I].StageTag != R.ResumeStageTag)
		{
			R.bHasSavedProgress = I != INDEX_NONE;
			R.ResumeStageTag = I != INDEX_NONE ? Comp.ReloadStages[I].StageTag : FGameplayTag{};
			R.SavedStageProgress = 0;
			R.bSavedTimeSatisfied = false;
			R.CompletedLoopIterations = 0;
		}
	}

	[[nodiscard]] static FRecord Record(FState& R, EEvent Type)
	{
		FRecord Event;
		Event.Run = R.Run;
		Event.EntrySequence = R.EntrySequence;
		Event.Sequence = ++R.ReloadSequence;
		Event.EventType = Type;
		Event.StageTag = R.ActiveStageTag;
		Event.StageIteration = R.StageIteration;
		Event.CompletedLoopIterations = R.CompletedLoopIterations;
		Event.EffectiveDuration = R.ActiveStageDuration;
		Event.bStartedEmpty = R.bReloadStartedEmpty;
		return Event;
	}

	[[nodiscard]] static FEquipmentReloadStepResult EvaluateStep(const FPool& Comp, const FState& R,
		const FComponentState_Resource* State, const FEquipmentReloadEntryKey& Entry, const double Now, const bool bAuthority)
	{
		FEquipmentReloadStepResult Result;
		Result.StageIndex = IndexOf(Comp, R.ActiveStageTag);
		if (!R.bIsReloading || Result.StageIndex == INDEX_NONE)
		{
			return Result;
		}
		const auto& Stage{ Comp.ReloadStages[Result.StageIndex] };
		Result.Key = Entry;
		Result.bConfirmed = State && State->Reload.bIsReloading && State->Reload.Run == R.Run
			&& State->Reload.EntrySequence == R.EntrySequence && State->Reload.ActiveStageTag == R.ActiveStageTag;
		Result.Sequence = R.ReloadSequence;
		Result.GateRevision = R.GateRevision;
		Result.Handle = R.Run;
		Result.EntrySequence = R.EntrySequence;
		Result.StageTag = R.ActiveStageTag;
		Result.StageIteration = R.StageIteration;
		Result.EffectiveStageDuration = R.ActiveStageDuration;
		Result.StageStartProgress = Progress(R, Now);
		Result.CompletionMode = Stage.CompletionMode;
		Result.InteractionTag = Stage.InteractionTag;
		Result.FinishLoopTag = Stage.FinishLoopTag;
		Result.bInteractionSatisfied = R.bInteractionSatisfied;
		const bool bTimed{ Result.CompletionMode != EGate::Interaction };
		if (bTimed)
		{
			Result.Deadline = R.ActiveStageStartServerTime + R.ActiveStageDuration;
			Result.WaitDuration = static_cast<float>(FMath::Max(0.0, Result.Deadline - Now));
			Result.bTimeSatisfied = R.bTimeSatisfied || Now >= Result.Deadline;
			// A due deadline still has to be processed once. An elapsed AND has no further wake.
			Result.bNeedsTimer = !R.bTimeSatisfied && (bAuthority || Result.CompletionMode == EGate::Timed);
		}
		Result.bWaitingForInteraction = Stage.CompletionMode != EGate::Timed && !R.bInteractionSatisfied
			&& !(Stage.CompletionMode == EGate::TimedOrInteraction && Result.bTimeSatisfied);
		Result.bWindowOpen = Result.bWaitingForInteraction && (!bTimed || Result.bTimeSatisfied
			|| Now >= R.ActiveStageStartServerTime + Stage.EarliestInteractionFraction * R.ActiveStageDuration);
		if (Stage.bLoopUntilFull && Comp.RefillMode == EEquipmentResourceRefillMode::ManualAndPassive
			&& Comp.RegenRatePerSecond > 0 && State && bAuthority)
		{
			Result.CapacityDeadline = State->AnchorServerTime + Comp.RegenDelaySeconds
				+ FMath::Max(0.0f, Comp.MaxCapacity - State->AnchorAmount) / Comp.RegenRatePerSecond;
		}
		Result.Status = EStatus::Active;
		return Result;
	}

	static FEquipmentReloadStepResult Step(const FEquipmentGlobalContext& Context, const FPool& Comp, const FState& R, double Now)
	{
		const FEquipmentReloadEntryKey Entry{ Context.Instance.GetInstanceSerialId(), Context.ComponentIndex, Comp.ResourceIdTag, R.Run, R.EntrySequence };
		return EvaluateStep(Comp, R, Context.Instance.GetReplicatedStateView(Context.ComponentIndex).GetPtr<FComponentState_Resource>(),
			Entry, Now, Context.HasAuthority());
	}

	static void Enter(const FPool& Comp, FState& R, int32 Index, double Now, float Fraction, int32 Iteration)
	{
		const auto& Stage{ Comp.ReloadStages[Index] };
		R.bInteractionSatisfied = false;
		R.bTimeSatisfied = false;
		R.GateRevision = 0;
		R.bSavedTimeSatisfied = false;
		R.ActiveStageTag = Stage.StageTag;
		R.StageIteration = Iteration;
		R.ActiveStageDuration = Stage.CompletionMode == EGate::Interaction ? 0.0f : R.DurationScale * Stage.Duration;
		if (R.ActiveStageDuration == 0 && (Stage.CompletionMode == EGate::TimedAndInteraction || Stage.CompletionMode == EGate::TimedOrInteraction))
		{
			UE_LOGFMT(LogCommonEquipment, Warning, "Hybrid reload stage {Tag} has zero scaled duration.", Stage.StageTag.ToString());
		}
		R.ActiveStageStartServerTime = Now - Fraction * R.ActiveStageDuration;
		R.SavedStageProgress = 0;
		R.bIsReloading = true;
	}

	[[nodiscard]] static FGameplayTag Tag(EEvent Type)
	{
		switch (Type)
		{
		case EEvent::Started: return EquipmentTags::Event_Reload_Started.GetTag();
		case EEvent::StageEntered: return EquipmentTags::Event_Reload_StageEntered.GetTag();
		case EEvent::StageSkipped: return EquipmentTags::Event_Reload_StageSkipped.GetTag();
		case EEvent::StageCompleted: return EquipmentTags::Event_Reload_StageCompleted.GetTag();
		case EEvent::Completed: return EquipmentTags::Event_Reload_Completed.GetTag();
		case EEvent::Interrupted: return EquipmentTags::Event_Reload_Interrupted.GetTag();
		case EEvent::StateSync: return EquipmentTags::Event_Reload_StateSync.GetTag();
		default: return {};
		}
	}

	static void Emit(const FEquipmentGlobalContext& Context, const FPool& Comp, const FRecord& Event,
		bool bPredicted = false, bool bHistorical = false, AActor* Target = nullptr)
	{
		FEquipmentReloadEventPayload Payload;
		if (!Context.Instance.QueryResourceInfo(Comp.ResourceIdTag, Payload.ResourceSnapshot))
		{
			return;
		}
		const auto& Info{ Payload.ResourceSnapshot };
		Payload.ResourceComponentIndex = Context.ComponentIndex;
		Payload.ResourceIdTag = Comp.ResourceIdTag;
		Payload.EventType = Event.EventType;
		Payload.Entry = { Context.Instance.GetInstanceSerialId(), Context.ComponentIndex, Comp.ResourceIdTag, Event.Run, Event.EntrySequence };
		Payload.Cause = Event.Cause;
		Payload.CompletionMode = Info.CompletionMode;
		Payload.InteractionTag = Info.InteractionTag;
		Payload.FinishLoopTag = Info.FinishLoopTag;
		Payload.bTimeSatisfied = Info.bTimeSatisfied;
		Payload.bInteractionSatisfied = Info.bInteractionSatisfied;
		Payload.bHasReloadTimer = Info.bHasReloadTimer;
		Payload.bWaitingForReloadInteraction = Info.bWaitingForReloadInteraction;
		Payload.bCanSubmitReloadInteraction = Info.bCanSubmitReloadInteraction;
		Payload.bCanFinishReloadLoop = Info.bCanFinishReloadLoop;
		Payload.bReloadInteractionPending = Info.bReloadInteractionPending;
		Payload.bReloadDurationIsIndeterminate = Info.bReloadDurationIsIndeterminate;
		Payload.GateRevision = Info.GateRevision;
		Payload.bEntryConfirmed = Info.bEntryConfirmed;
		Payload.Run = Event.Run;
		Payload.Sequence = Event.Sequence;
		Payload.StageTag = Event.StageTag;
		Payload.StageIndex = IndexOf(Comp, Event.StageTag);
		Payload.StageIteration = Event.StageIteration;
		Payload.TotalStages = Info.TotalReloadStages;
		Payload.CompletedStageCount = Info.CompletedReloadStageCount;
		Payload.CompletedLoopIterations = Event.CompletedLoopIterations;
		Payload.LastCompletedStageTag = Info.LastCompletedReloadStageTag;
		Payload.MandatoryStageTag = Info.MandatoryReloadStageTag;
		Payload.EffectiveStageDuration = Event.EffectiveDuration;
		if (Payload.StageIndex != INDEX_NONE)
		{
			const auto& Stage{ Comp.ReloadStages[Payload.StageIndex] };
			// The terminal snapshot is already idle. Reconstruct the completed path from
			// the entry record, including the empty-only suffix and the final insert.
			Payload.CompletionMode = Stage.CompletionMode;
			Payload.InteractionTag = Stage.InteractionTag;
			Payload.FinishLoopTag = Stage.FinishLoopTag;
			if (Event.EventType == EEvent::Completed || Event.EventType == EEvent::StageCompleted)
			{
				Payload.TotalStages = 0;
				Payload.CompletedStageCount = 0;
				Payload.LastCompletedStageTag = Event.StageTag;
				for (int32 I{}; I < Comp.ReloadStages.Num(); ++I)
				{
					if (Applies(Comp.ReloadStages[I], { Event.bStartedEmpty, Event.bChamberEmpty }))
					{
						++Payload.TotalStages;
						Payload.CompletedStageCount += I <= Payload.StageIndex;
					}
				}
				if (Stage.bLoopUntilFull && Info.bIsReloading && Info.ActiveReloadStageTag == Event.StageTag)
				{
					--Payload.CompletedStageCount;
				}
			}
			Payload.BaseStageDuration = Stage.Duration;
			Payload.ComputedPlayRate = UEquipmentReloadBlueprintLibrary::ComputeReloadStagePlayRate(
				Stage.ReferenceAnimLength > 0 ? Stage.ReferenceAnimLength : Stage.Duration, Event.EffectiveDuration);
		}
		Payload.bPredicted = bPredicted;
		Payload.bHistorical = bHistorical;
		if (const auto* Local{ Context.Instance.GetLocalStateView(Context.ComponentIndex).GetPtr<FComponentLocalState_Resource>() })
		{
			Payload.bSuppressPlayback = Local->bReloadPlaybackSuppressed && Info.bHasPendingPrediction && Info.bIsReloading;
		}
		Payload.bIsInstantSnap = Event.EventType == EEvent::StateSync;
		Payload.StageStartProgress = Event.StartProgress;
		Payload.bIsResume = Event.bIsResume;
		Payload.bIsReloading = Info.bIsReloading;
		Payload.bStartedEmpty = Event.bStartedEmpty;
		Payload.bBlocksTrigger = Info.bReloadBlocksTrigger;
		Payload.bCommittedResource = Event.bCommittedResource;
		FEquipmentEvent Message;
		Message.EventTag = Tag(Event.EventType);
		Message.Payload = FInstancedStruct::Make(Payload);
		Message.Instigator = Context.GetOwnerPawn();
		if (Target)
		{
			if (IsValid(Target) && Target->Implements<UEquipmentActorInterface>())
			{
				UE::CommonEquipment::Visuals::SendEvent(Target, Context, Message);
			}
		}
		else
		{
			Context.Instance.BroadcastEquipmentEvent(Message);
		}
	}

	static void Publish(const FEquipmentGlobalContext& Context, const FPool& Comp, const FRecord& First, const FRecord* Second = nullptr)
	{
		const bool bAuthority{ Context.HasAuthority() };
		if (bAuthority)
		{
			Context.Instance.AppendReloadTransition(Context.ComponentIndex, First);
			if (Second)
			{
				Context.Instance.AppendReloadTransition(Context.ComponentIndex, *Second);
			}
			Context.MarkReplicatedStateDirty();
		}
		else
		{
			auto& Keys{ Context.GetLocalState<FComponentLocalState_Resource>()->PredictedReload.Emitted };
			if (First.EventType != EEvent::StageCompleted)
			{
				Keys.Add(First);
			}
			if (Second)
			{
				Keys.Add(*Second);
			}
			if (Keys.Num() > FEquipmentReloadHistory::Limit)
			{
				Keys.RemoveAt(0, Keys.Num() - FEquipmentReloadHistory::Limit, EAllowShrinking::No);
			}
		}
		if (Tag(First.EventType).IsValid() && (bAuthority || First.EventType != EEvent::StageCompleted))
		{
			Emit(Context, Comp, First, !bAuthority);
		}
		// A listener may have interrupted, removed or restarted this item during the first event.
		const auto* Local{ Context.Instance.GetLocalStateView(Context.ComponentIndex).GetPtr<FComponentLocalState_Resource>() };
		const auto* State{ Context.Instance.GetReplicatedStateView(Context.ComponentIndex).GetPtr<FComponentState_Resource>() };
		if (Second && Local && State)
		{
			const auto& Current{ bAuthority ? State->Reload : Local->PredictedReload.State };
			if ((Second->EventType == EEvent::Completed || Second->EventType == EEvent::Interrupted || Current.ReloadSequence == Second->Sequence)
				&& (bAuthority || Local->PredictedReload.bActive))
			{
				Emit(Context, Comp, *Second, !bAuthority);
			}
		}
		Context.Instance.NotifyResourceStateChanged(Context.ComponentIndex);
	}
}

bool UEquipmentGlobalSystem_Resource::BeginReload(const FEquipmentGlobalContext& Context, FConstStructView Data,
	FEquipmentReloadRequest Request, FEquipmentReloadStepResult& OutStep) const
{
	using namespace UE::CommonEquipment::Reload;
	const auto& Comp{ Data.Get<FPool>() };
	const auto* Snapshot{ Context.Instance.GetReplicatedStateView(Context.ComponentIndex).GetPtr<FComponentState_Resource>() };
	auto* Local{ Context.GetLocalState<FComponentLocalState_Resource>() };
	OutStep = {};
	FEquipmentResourceQuery Info;
	FEquipmentChamberState Chambers;
	if (!Snapshot || !Local || !Local->ObservedReload.bSlotted || Local->bTransferring || Request.ActivationId == 0
		|| (!Context.HasAuthority() && !Context.IsLocallyControlled()) || Validate(Comp, false)
		|| !QueryPool(Context, Data, Info, &Chambers) || !Info.bCanReload)
	{
		return false;
	}

	const auto Update{ BindForUpdate(Context.Instance, Context.ComponentIndex, FEquipmentComponent_Resource::StaticStruct()) };
	Local = Update.GetLocalState<FComponentLocalState_Resource>();
	auto* State{ Update.EditReplicatedState<FComponentState_Resource>() };
	Snapshot = Context.Instance.GetReplicatedStateView(Context.ComponentIndex).GetPtr<FComponentState_Resource>();
	if (!Snapshot || (Context.HasAuthority() && !State) || !Local || !Local->ObservedReload.bSlotted
		|| Snapshot->Reload.bIsReloading || Local->PredictedReload.bActive)
	{
		return false;
	}
	const double Now{ GetServerNow(Context) };
	if (!Context.HasAuthority())
	{
		auto& Prediction{ Local->PredictedReload };
		Prediction = {};
		Prediction.State = Snapshot->Reload;
		Prediction.Baseline = Snapshot->Reload.ReloadSequence;
		Prediction.bActive = true;
	}
	auto& R{ Context.HasAuthority() ? State->Reload : Local->PredictedReload.State };
	const bool bResume{ HasCursor(R) };
	const FReloadPath Path{ bResume ? R.bReloadStartedEmpty : Info.CurrentAmount <= KINDA_SMALL_NUMBER, Chambers.LoadedMask == 0 };
	const int32 Index{ Cursor(Comp, R, Path, CanFill(Info)) };
	if (Index == INDEX_NONE)
	{
		return false;
	}
	if (Context.HasAuthority())
	{
		for (int32 I{ Index }; I < Comp.ReloadStages.Num(); ++I)
		{
			const auto& Required{ Comp.ReloadStages[I] };
			if (!Applies(Required, Path) || Required.CompletionMode == EGate::Timed || Required.CompletionMode == EGate::TimedOrInteraction) { continue; }
			const auto* Reload{ UEquipmentReloadCoordinatorComponent::Find(Context.Manager) };
			if (!Reload || (!Reload->HasReloadBinding(Context.Instance, Context.ComponentIndex, Request.SourceSerial, Required.InteractionTag)
				&& !Reload->HasReloadBinding(Context.Instance, Context.ComponentIndex, Request.SourceSerial, Required.InteractionTag, true)))
			{
				return false;
			}
		}
	}
	Local->ReloadProviderKey = FObjectKey{ Context.Manager && Comp.ReserveResourceTag.IsValid() ? Context.Manager->ResolveResourceProvider() : nullptr };
	if (!bResume || !R.Run.ReloadCycleId)
	{
		R.Run.ReloadCycleId = R.ReloadSequence + 1;
		if (!bResume)
		{
			R.LastCompletedStageTag = {};
			R.CompletedLoopIterations = 0;
		}
	}
	R.Run.Request = Request;
	R.Run.StartSequence = R.ReloadSequence + 1;
	R.bReloadStartedEmpty = Path.bStartedEmpty;
	R.DurationScale = Scale(Comp, Context.Instance, Path);
	const auto& Stage{ Comp.ReloadStages[Index] };
	const float Fraction{ R.ResumeStageTag == Stage.StageTag ? R.SavedStageProgress : 0.0f };
	const int32 Iteration{ Stage.bLoopUntilFull && Stage.StageTag == R.LastCompletedStageTag ? R.CompletedLoopIterations + 1 : 1 };
	const bool bElapsed{ R.bSavedTimeSatisfied && R.ResumeStageTag == Stage.StageTag };
	Enter(Comp, R, Index, Now, bElapsed ? 1.0f : Fraction, Iteration);
	R.bTimeSatisfied = bElapsed;
	R.EntrySequence = R.ReloadSequence + 2;
	auto Start{ Record(R, EEvent::Started) };
	auto Entry{ Record(R, EEvent::StageEntered) };
	Start.bIsResume = Entry.bIsResume = bResume;
	Start.StartProgress = Entry.StartProgress = bElapsed ? 1.0f : Fraction;
	R.EntrySequence = Entry.Sequence;
	OutStep = Step(Context, Comp, R, Now);
	OutStep.bIsResume = bResume;
	Publish(Update, Comp, Start, &Entry);
	return true;
}

bool UEquipmentGlobalSystem_Resource::QueryReloadStep(const FEquipmentGlobalContext& Context, FConstStructView Data, FEquipmentReloadStepResult& Out) const
{
	using namespace UE::CommonEquipment::Reload;
	const auto* State{ Context.GetReplicatedState<FComponentState_Resource>() };
	const auto* Local{ Context.GetLocalState<FComponentLocalState_Resource>() };
	if (!State || !Local || !Local->ObservedReload.bSlotted) { return false; }
	const auto& R{ Local->PredictedReload.bActive ? Local->PredictedReload.State : State->Reload };
	Out = Step(Context, Data.Get<FPool>(), R, GetServerNow(Context));
	return Out.Status == EStatus::Active;
}

bool UEquipmentGlobalSystem_Resource::ProcessReloadSignal(const FEquipmentGlobalContext& Context, FConstStructView Data,
	const FEquipmentReloadEntryKey& Expected, const FEquipmentReloadSignal& Signal, FEquipmentReloadStepResult& OutStep) const
{
	using namespace UE::CommonEquipment::Reload;
	const auto& Comp{ Data.Get<FPool>() };
	const bool bAuthority{ Context.HasAuthority() };
	auto* Local{ Context.GetLocalState<FComponentLocalState_Resource>() };
	const auto* Snapshot{ Context.Instance.GetReplicatedStateView(Context.ComponentIndex).GetPtr<FComponentState_Resource>() };
	const auto Token{ Expected };
	OutStep = {};
	OutStep.Status = EStatus::Stale;
	if (!Snapshot || !Local || Local->bTransferring || (!bAuthority && !Local->PredictedReload.bActive))
	{
		return false;
	}
	auto R{ bAuthority ? Snapshot->Reload : Local->PredictedReload.State };
	if (!R.bIsReloading || Token.Run != R.Run || Token.EntrySequence != R.EntrySequence || Token.ResourceIdTag != Comp.ResourceIdTag)
	{
		return false;
	}
	const double Now{ GetServerNow(Context) };
	OutStep = Step(Context, Comp, R, Now);
	const int32 Index{ OutStep.StageIndex };
	const auto Abort{ [&]()
	{
		OutStep.Status = EStatus::Interrupted;
		OutStep.Disposition = EDisposition::Ended;
		InterruptReload(BindForUpdate(Context.Instance, Context.ComponentIndex, FEquipmentComponent_Resource::StaticStruct()), Data, R.Run);
		return false;
	} };
	FEquipmentResourceQuery Info;
	FEquipmentChamberState Chambers;
	if (Index == INDEX_NONE || !QueryPool(Context, Data, Info, &Chambers))
	{
		return Abort();
	}
	// Reading the reserve may call a Blueprint provider that cancels, stows or
	// replaces the item. Reacquire both views before spending anything.
	const auto Update{ BindForUpdate(Context.Instance, Context.ComponentIndex, FEquipmentComponent_Resource::StaticStruct()) };
	Local = Update.GetLocalState<FComponentLocalState_Resource>();
	auto* State{ Update.EditReplicatedState<FComponentState_Resource>() };
	if (!Local || (bAuthority && !State) || !Local->ObservedReload.bSlotted || (!bAuthority && !Local->PredictedReload.bActive))
	{
		return false;
	}
	const auto& Live{ bAuthority ? State->Reload : Local->PredictedReload.State };
	if (!Live.bIsReloading || Live.Run != R.Run || Live.EntrySequence != R.EntrySequence)
	{
		return false;
	}
	UObject* Provider{ bAuthority && Context.Manager && Comp.ReserveResourceTag.IsValid()
		? Context.Manager->ResolveResourceProvider() : nullptr };
	if (bAuthority && (Local->ReloadProviderKey != FObjectKey{ Provider } || (Provider && !IsValid(Provider))))
	{
		return Abort();
	}
	const FStage Stage{ Comp.ReloadStages[Index] };
	const bool bAction{ Signal.Type == ESignal::Interaction || Signal.Type == ESignal::Finish };
	const bool bFallback{ OutStep.bTimeSatisfied && (Stage.CompletionMode == EGate::TimedOrInteraction || Stage.CompletionMode == EGate::Timed) };
	const bool bFinish{ Signal.Type == ESignal::Finish && !bFallback };
	const bool bDryLoop{ Stage.bLoopUntilFull && !CanFill(Info) };
	if (!bAuthority && (Stage.CompletionMode != EGate::Timed || bAction))
	{
		OutStep.Status = EStatus::AwaitingAuthority;
		OutStep.bNeedsTimer = false;
		OutStep.Disposition = EDisposition::Waiting;
		return false;
	}
	if (bAction && !bFallback && (!OutStep.bWaitingForInteraction || !Signal.Action.IsValid()
		|| (bFinish ? Signal.Action != Stage.FinishLoopTag : Signal.Action != Stage.InteractionTag || !OutStep.bWindowOpen)))
	{
		OutStep.Disposition = EDisposition::Rejected;
		return false;
	}
	const bool bSkip{ bFinish || bDryLoop };
	ECause Cause{ bFinish ? ECause::FinishRequested : bDryLoop
		? (Info.CurrentAmount + KINDA_SMALL_NUMBER >= Info.MaxCapacity ? ECause::Full : ECause::SupplyExhausted)
		: bFallback ? ECause::Deadline : Stage.CompletionMode == EGate::TimedAndInteraction ? ECause::Both : ECause::Interaction };
	const bool bLatch{ Signal.Type == ESignal::Revoke ? false : R.bInteractionSatisfied || (bAction && !bFallback && !bFinish) };
	const bool bReady{ bSkip || bFallback || (bLatch && (OutStep.bTimeSatisfied || Stage.CompletionMode != EGate::TimedAndInteraction)) };
	if (!bReady)
	{
		if (bAuthority && (R.bTimeSatisfied != OutStep.bTimeSatisfied || R.bInteractionSatisfied != bLatch))
		{
			R.bTimeSatisfied = OutStep.bTimeSatisfied;
			R.bInteractionSatisfied = bLatch;
			++R.GateRevision;
			State->Reload = R;
			Context.MarkReplicatedStateDirty();
			OutStep = Step(Context, Comp, R, Now);
			SyncReloadVisualState(Context, Data, nullptr);
			Context.Instance.NotifyResourceStateChanged(Context.ComponentIndex);
		}
		OutStep.Disposition = EDisposition::Waiting;
		return true;
	}
	const float OldAmount{ Info.CurrentAmount };
	const bool bWasOverheated{ Info.bIsOverheated };
	if (!bAuthority)
	{
		Info.CurrentAmount = FMath::Min(Info.MaxCapacity, Info.CurrentAmount + Local->PredictedReload.Inserts);
		Info.ReserveAmount -= Local->PredictedReload.Inserts;
	}
	float Gain{};
	bool bDrew{};
	bool bChanged{};
	const bool bChambers{ UE::CommonEquipment::Chamber::Enabled(Comp) };
	if (!bSkip && Stage.CommitMode == EMode::RemoveMagazine)
	{
		// The magazine leaves now, even if the reload is interrupted before the replacement.
		// This is neither a shot nor a reserve withdrawal. Keep the original reload path.
		Info.CurrentAmount = bChambers ? static_cast<float>(UE::CommonEquipment::Chamber::Count(Chambers)) : 0.0f;
		bChanged = Info.CurrentAmount != OldAmount;
		if (bChanged && bAuthority)
		{
			State->AnchorAmount = Info.CurrentAmount;
			State->AnchorServerTime = Now;
			++State->Revision;
		}
	}
	else if (!bSkip && Stage.CommitMode != EMode::None)
	{
		const auto [Base, Desired]{ PlanTransfer(Comp, Stage, Info) };
		if (Desired > KINDA_SMALL_NUMBER)
		{
			if (!bAuthority || Info.bHasInfiniteReserve)
			{
				Gain = Info.bHasInfiniteReserve ? Desired : FMath::Min(Desired, Info.ReserveAmount);
			}
			else if (Provider)
			{
				// Provider Blueprints may synchronously cancel the ability. Finish the paid mutation first.
				Local->bTransferring = true;
				const float Requested{ bChambers ? FMath::Min(Desired, Info.ReserveAmount) : Desired };
				const float Granted{ IEquipmentResourceProviderInterface::Execute_TryConsumeResource(Provider, Comp.ReserveResourceTag, Requested) };
				Gain = FMath::IsFinite(Granted) ? FMath::Clamp(Granted, 0.0f, Requested) : 0.0f;
				if (bChambers && !UE::CommonEquipment::Chamber::IsWhole(Gain))
				{
					// A custom provider may grant less than the whole rounds requested.
					const float Whole{ FMath::FloorToFloat(Gain) };
					if (IsValid(Provider))
					{
						IEquipmentResourceProviderInterface::Execute_AddResource(Provider, Comp.ReserveResourceTag, Gain - Whole);
					}
					Gain = Whole;
				}
				const auto AfterGrant{ BindForUpdate(Context.Instance, Context.ComponentIndex, FEquipmentComponent_Resource::StaticStruct()) };
				Local = AfterGrant.GetLocalState<FComponentLocalState_Resource>();
				State = AfterGrant.EditReplicatedState<FComponentState_Resource>();
				if (Local)
				{
					Local->bTransferring = false;
				}
				if (!Local || !State || !Local->ObservedReload.bSlotted || !State->Reload.bIsReloading || State->Reload.EntrySequence != R.EntrySequence || State->Reload.Run != R.Run)
				{
					if (Gain > 0 && IsValid(Provider))
					{
						IEquipmentResourceProviderInterface::Execute_AddResource(Provider, Comp.ReserveResourceTag, Gain);
					}
					return false;
				}
				bDrew = Gain > 0;
			}
		}
		if (Gain > 0)
		{
			Info.CurrentAmount = Base + Gain;
			Info.ReserveAmount -= Gain;
		}
		bChanged = Gain > 0 || bWasOverheated;
		if (bChambers && Gain > 0)
		{
			if (Stage.CommitMode == EMode::FullMagazine && (Comp.MaxCapacity > 0
				? !Comp.bRetainChamberedRoundsOnReload : Comp.bDiscardRemainingOnReload))
			{
				Chambers = {};
			}
			if (Comp.MaxCapacity == 0)
			{
				UE::CommonEquipment::Chamber::Fill(Comp, Chambers, Info.CurrentAmount);
			}
		}
		if (bChanged && bAuthority)
		{
			State->AnchorAmount = Info.CurrentAmount;
			State->Chambers = Chambers;
			State->AnchorServerTime = Now;
			State->bOverheated = false;
			++State->Revision;
		}
		if (!bAuthority)
		{
			Local->PredictedReload.Inserts += Gain;
		}
	}

	const bool bSkipped{ bSkip || (Stage.bLoopUntilFull && Gain <= 0 && !bChanged) };
	if (!bSkip && bSkipped) { Cause = ECause::NoGrant; }
	auto Done{ Record(R, bSkipped ? EEvent::StageSkipped : EEvent::StageCompleted) };
	Done.Cause = Cause;
	Done.bCommittedResource = bAuthority && (Gain > 0 || (Stage.CommitMode == EMode::RemoveMagazine && bChanged));
	Done.bChamberEmpty = Chambers.LoadedMask == 0;
	if (!bSkipped)
	{
		R.LastCompletedStageTag = Stage.StageTag;
	}
	if (Stage.bLoopUntilFull && Gain > 0)
	{
		R.CompletedLoopIterations = R.StageIteration;
	}
	Done.CompletedLoopIterations = R.CompletedLoopIterations;
	if (bChanged)
	{
		Info.bIsOverheated = false;
	}
	const bool bRepeat{ Stage.bLoopUntilFull && Gain > KINDA_SMALL_NUMBER && CanFill(Info) };
	const int32 Following{ Next(Comp, Index, { R.bReloadStartedEmpty, Done.bChamberEmpty }, !CanFill(Info)) };
	const int32 NextIndex{ bRepeat ? Index : Following };
	R.bTriggerBlockedByReload = (bSkipped ? R.bTriggerBlockedByReload : Stage.bBlocksTriggerAfterCompletion) && Following != INDEX_NONE;
	R.MandatoryStageTag = R.bTriggerBlockedByReload ? Comp.ReloadStages[Following].StageTag : FGameplayTag{};
	// A provider can end the ability during withdrawal. Keep the paid transfer,
	// but never publish a fresh entry or a second terminal for that activation.
	const bool bCancel{ Local->bInterruptPending };
	Local->bInterruptPending = false;
	FRecord Subsequent;
	if (NextIndex != INDEX_NONE)
	{
		Enter(Comp, R, NextIndex, Now, 0, bRepeat ? R.StageIteration + 1 : 1);
		if (bCancel)
		{
			Subsequent = Record(R, EEvent::Interrupted);
			Pause(Comp, R, Now);
			R.LastTerminal = Subsequent;
			OutStep.Status = EStatus::Interrupted;
		}
		else
		{
			R.EntrySequence = R.ReloadSequence + 1;
			Subsequent = Record(R, EEvent::StageEntered);
			R.EntrySequence = Subsequent.Sequence;
			OutStep = Step(Context, Comp, R, Now);
		}
	}
	else if (bAuthority)
	{
		// A magazine can be inserted before a mandatory closing or chambering stage.
		// Only the completed run feeds it. Direct chamber inserts were already committed above.
		if (bChambers && Comp.MaxCapacity > 0 && !bCancel)
		{
			const uint32 Before{ State->Chambers.LoadedMask };
			UE::CommonEquipment::Chamber::Fill(Comp, State->Chambers, State->AnchorAmount);
			if (Before != State->Chambers.LoadedMask && !bChanged)
			{
				++State->Revision;
			}
		}
		Subsequent = Record(R, bCancel ? EEvent::Interrupted : EEvent::Completed);
		Subsequent.bCommittedResource = Done.bCommittedResource;
		Subsequent.bChamberEmpty = Done.bChamberEmpty;
		Subsequent.Cause = Cause;
		R = {};
		R.Run = Subsequent.Run;
		R.ReloadSequence = Subsequent.Sequence;
		R.LastTerminal = Subsequent;
		OutStep.Status = bCancel ? EStatus::Interrupted : EStatus::Completed;
	}
	else
	{
		OutStep.Status = EStatus::AwaitingAuthority;
	}
	OutStep.Sequence = R.ReloadSequence;
	OutStep.Disposition = R.bIsReloading ? EDisposition::Advanced : EDisposition::Ended;
	OutStep.bNeedsTimer &= OutStep.Status == EStatus::Active;
	OutStep.AmountTransferred = bAuthority ? Gain : 0;
	(bAuthority ? State->Reload : Local->PredictedReload.State) = R;
	Publish(Update, Comp, Done, NextIndex != INDEX_NONE || bAuthority ? &Subsequent : nullptr);
	if (bAuthority && bChanged)
	{
		if (bDrew && Context.Manager)
		{
			Context.Manager->NotifyReserveChanged(Comp.ReserveResourceTag);
		}
		EmitLifecycleTags(Context.Instance, Context.GetOwnerPawn(), Comp, OldAmount, Info.CurrentAmount,
			UE::CommonEquipment::Chamber::Capacity(Comp), bWasOverheated, false);
	}
	return !bCancel;
}

bool UEquipmentGlobalSystem_Resource::InterruptReload(const FEquipmentGlobalContext& Context, FConstStructView Data,
	const FEquipmentReloadHandle& Handle) const
{
	using namespace UE::CommonEquipment::Reload;
	if (!Context.HasAuthority())
	{
		return ReleaseReloadPrediction(Context, Data, Handle.Request, true);
	}
	auto* State{ Context.EditReplicatedState<FComponentState_Resource>() };
	auto* Local{ Context.GetLocalState<FComponentLocalState_Resource>() };
	if (!State || !Local || !State->Reload.bIsReloading || Handle != State->Reload.Run)
	{
		return false;
	}
	if (Local->bTransferring)
	{
		Local->bInterruptPending = true;
		return true;
	}
	auto& R{ State->Reload };
	const auto& Comp{ Data.Get<FPool>() };
	const auto End{ Record(R, EEvent::Interrupted) };
	Pause(Comp, R, GetServerNow(Context));
	R.LastTerminal = End;
	Publish(Context, Comp, End);
	if (auto* Reload{ UEquipmentReloadCoordinatorComponent::Find(Context.Manager) }) { Reload->NotifyReloadInterrupted(Context.Instance, Context.ComponentIndex, End.Run); }
	return true;
}

bool UEquipmentGlobalSystem_Resource::RejectReloadRequest(const FEquipmentGlobalContext& Context, FConstStructView Data,
	FEquipmentReloadRequest Request) const
{
	using namespace UE::CommonEquipment::Reload;
	auto* State{ Context.EditReplicatedState<FComponentState_Resource>() };
	if (!State || !Context.HasAuthority() || !Request.ActivationId || !SupportsReloadBinding(Data))
	{
		return false;
	}
	auto Refused{ Record(State->Reload, EEvent::Rejected) };
	Refused.Run.Request = Request;
	Refused.Run.StartSequence = Refused.Sequence;
	State->Reload.LastTerminal = Refused;
	Publish(Context, Data.Get<FPool>(), Refused);
	return true;
}

bool UEquipmentGlobalSystem_Resource::ReleaseReloadPrediction(const FEquipmentGlobalContext& Context, FConstStructView Data,
	FEquipmentReloadRequest Request, bool bRejected) const
{
	auto* Local{ Context.GetLocalState<FComponentLocalState_Resource>() };
	if (!Local || Context.HasAuthority() || !Request.ActivationId || Local->PredictedReload.State.Run.Request != Request
		|| Local->PredictedReload.bReleased)
	{
		return false;
	}
	Local->PredictedReload.bActive = false;
	Local->PredictedReload.bReleased = true;
	if (bRejected)
	{
		SyncReloadVisualState(Context, Data, nullptr);
	}
	Context.Instance.NotifyResourceStateChanged(Context.ComponentIndex);
	return true;
}

bool UEquipmentGlobalSystem_Resource::ResetReloadProgress(const FEquipmentGlobalContext& Context, FConstStructView Data) const
{
	using namespace UE::CommonEquipment::Reload;
	auto* State{ Context.EditReplicatedState<FComponentState_Resource>() };
	if (!State || !Context.HasAuthority() || !SupportsReloadBinding(Data))
	{
		return false;
	}
	const auto Run{ State->Reload.Run };
	InterruptReload(Context, Data, Run);
	const auto Update{ BindForUpdate(Context.Instance, Context.ComponentIndex, FEquipmentComponent_Resource::StaticStruct()) };
	State = Update.EditReplicatedState<FComponentState_Resource>();
	if (!State || State->Reload.bIsReloading)
	{
		return false;
	}
	auto& R{ State->Reload };
	const auto Marker{ Record(R, EEvent::Reset) };
	const auto Last{ R.LastTerminal };
	R = {};
	R.LastTerminal = Last;
	R.Run.OwnerEpoch = Marker.Run.OwnerEpoch;
	R.ReloadSequence = Marker.Sequence;
	Publish(Update, Data.Get<FPool>(), Marker);
	return SyncReloadVisualState(BindForUpdate(Context.Instance, Context.ComponentIndex, FEquipmentComponent_Resource::StaticStruct()), Data, nullptr);
}

bool UEquipmentGlobalSystem_Resource::IsTriggerBlockedByReload(const FEquipmentGlobalContext& Context, FConstStructView Data) const
{
	const auto* State{ Context.GetReplicatedState<FComponentState_Resource>() };
	const auto* Local{ Context.GetLocalState<FComponentLocalState_Resource>() };
	return State && (State->Reload.bTriggerBlockedByReload || (Local && (Local->bTransferring
		|| (Local->PredictedReload.bActive && Local->PredictedReload.State.bTriggerBlockedByReload))));
}

bool UEquipmentGlobalSystem_Resource::SyncReloadVisualState(const FEquipmentGlobalContext& Context, FConstStructView Data, AActor* Target) const
{
	using namespace UE::CommonEquipment::Reload;
	const auto* State{ Context.GetReplicatedState<FComponentState_Resource>() };
	const auto* Local{ Context.GetLocalState<FComponentLocalState_Resource>() };
	const auto& Comp{ Data.Get<FPool>() };
	if (!State || Comp.StorageMode != EEquipmentResourceStorageMode::PerItem
		|| (Comp.RefillMode != EEquipmentResourceRefillMode::ManualReload && Comp.RefillMode != EEquipmentResourceRefillMode::ManualAndPassive))
	{
		return false;
	}
	const bool bPredicted{ Local && Local->PredictedReload.bActive };
	auto R{ bPredicted ? Local->PredictedReload.State : State->Reload };
	const float Offset{ Progress(R, GetServerNow(Context)) };
	auto Sync{ Record(R, EEvent::StateSync) };
	Sync.Sequence = R.bIsReloading ? R.EntrySequence : R.ReloadSequence;
	Sync.StartProgress = Offset;
	Emit(Context, Comp, Sync, bPredicted, false, Target);
	return true;
}

void UEquipmentGlobalSystem_Resource::OnEquipped(const FEquipmentGlobalContext& Context, FConstStructView Data) const
{
	if (const auto* State{ Context.GetReplicatedState<FComponentState_Resource>() }; State &&
		(State->Reload.bIsReloading || UE::CommonEquipment::Reload::HasCursor(State->Reload)))
	{
		SyncReloadVisualState(Context, Data, nullptr);
	}
}

void UEquipmentGlobalSystem_Resource::OnEquipBegin(const FEquipmentGlobalContext& Context, FConstStructView Data) const
{
	OnEquipped(Context, Data);
}

void UEquipmentGlobalSystem_Resource::OnReloadHistoryChanged(const FEquipmentGlobalContext& Context, FConstStructView Data, bool bFinal) const
{
	using namespace UE::CommonEquipment::Reload;
	const auto* State{ Context.GetReplicatedState<FComponentState_Resource>() };
	auto* Local{ Context.GetLocalState<FComponentLocalState_Resource>() };
	if (Context.HasAuthority() || !State || !Local || !Local->ObservedReload.bSlotted || !SupportsReloadBinding(Data))
	{
		return;
	}
	const auto R{ State->Reload };
	auto& Observed{ Local->ObservedReload };
	auto& Prediction{ Local->PredictedReload };
	const int64 Previous{ Observed.LastSequence };
	const bool bGateOnly{ Observed.bInitial && Previous == R.ReloadSequence };
	if (bGateOnly && Observed.LastEntry == R.EntrySequence && Observed.LastRun == R.Run && Observed.LastGateRevision == R.GateRevision)
	{
		return;
	}
	const auto* History{ Context.Instance.FindReloadHistory(Context.ComponentIndex) };
	TArray<FRecord> Records;
	if (History && Observed.bInitial)
	{
		for (const auto& Event : History->RecentTransitions)
		{
			if (Event.Sequence > Previous && Event.Sequence <= R.ReloadSequence)
			{
				Records.Add(Event);
			}
		}
	}
	bool bGap{ !bGateOnly && (!Observed.bInitial || Records.IsEmpty() || Records.Num() != R.ReloadSequence - Previous) };
	auto* Coordinator{ UEquipmentReloadCoordinatorComponent::Find(Context.Manager) };
	// A complete but invalid range or an overflow can never be repaired by the other object.
	// Wait only while the history is behind the current snapshot and can still cover it.
	if (Coordinator && Observed.bInitial && bGap && !bFinal && R.ReloadSequence > Previous
		&& R.ReloadSequence - Previous <= FEquipmentReloadHistory::Limit
		&& (!History || History->RecentTransitions.IsEmpty() || History->RecentTransitions.Last().Sequence < R.ReloadSequence)
		&& Coordinator->AwaitHistory(Context.Instance, Context.ComponentIndex))
	{
		return;
	}
	if (Coordinator) { Coordinator->CancelHistoryWait(Context.Instance, Context.ComponentIndex); }
	for (int32 I{}; I < Records.Num(); ++I)
	{
		const auto& Event{ Records[I] };
		bGap |= Event.Sequence != Previous + I + 1 || Event.EventType == EEvent::Reset
			|| Event.Run.StartSequence <= 0 || Event.Run.StartSequence > Event.Sequence;
		if (Event.EventType == EEvent::Started)
		{
			bGap |= Event.Run.StartSequence != Event.Sequence;
		}
		else if (I > 0 && Event.EventType != EEvent::Rejected && Records[I - 1].EventType != EEvent::Rejected)
		{
			bGap |= Event.Run != Records[I - 1].Run;
		}
	}
	if (!bGap && R.bIsReloading)
	{
		bGap = !Records.ContainsByPredicate([&](const FRecord& Event)
		{
			return Event.Sequence == R.EntrySequence && Event.Run == R.Run && Event.StageTag == R.ActiveStageTag
				&& Event.StageIteration == R.StageIteration && Event.EventType == EEvent::StageEntered;
		}) && R.EntrySequence > Previous;
	}
	Observed.bInitial = true;
	Observed.LastSequence = R.ReloadSequence;
	const auto& Comp{ Data.Get<FPool>() };
	if (Coordinator && Observed.LastEntry && (bGateOnly || !R.bIsReloading || Observed.LastEntry != R.EntrySequence || Observed.LastRun != R.Run))
	{
		Coordinator->ForgetReloadEntry({ Context.Instance.GetInstanceSerialId(), Context.ComponentIndex, Comp.ResourceIdTag, Observed.LastRun, Observed.LastEntry });
	}
	Observed.LastEntry = R.EntrySequence;
	Observed.LastRun = R.Run;
	Observed.LastGateRevision = R.GateRevision;
	const auto Expected{ Prediction.State.Run };
	const int64 Baseline{ Prediction.Baseline };
	const bool bBound{ Expected.StartSequence > Baseline && Expected.StartSequence <= Previous };
	const auto Matches{ [&](const FEquipmentReloadHandle& Run)
	{
		return Expected.Request.ActivationId && Run.Request == Expected.Request && Run.OwnerEpoch == Expected.OwnerEpoch
			&& Run.StartSequence > Baseline && (!bBound || Run.StartSequence == Expected.StartSequence);
	} };
	const bool bConfirmedEnd{ Matches(R.LastTerminal.Run) && R.LastTerminal.Sequence > Previous };
	const bool bSuperseded{ (Prediction.bActive || Prediction.bReleased) && R.Run.StartSequence > Baseline
		&& !Matches(R.Run) && !bConfirmedEnd };
	const auto Emitted{ Prediction.Emitted };
	bool bSync{ bGap || bGateOnly };
	if (bConfirmedEnd || bSuperseded)
	{
		Prediction = {};
		FEquipmentReloadStepResult Closed;
		Closed.Handle = Expected;
		Closed.Status = EStatus::AwaitingAuthority;
		Context.Instance.OnReloadCorrection.Broadcast(Context.ComponentIndex, Closed);
		bSync |= bSuperseded || R.LastTerminal.EventType == EEvent::Rejected;
	}
	else if (Prediction.bActive && Matches(R.Run) && R.bIsReloading)
	{
		const auto& P{ Prediction.State };
		// A delayed acknowledgement for an earlier predicted entry must not rewind a later one.
		const bool bKnown{ Emitted.ContainsByPredicate([&](const FRecord& E)
		{
			return E.EventType == EEvent::StageEntered && E.StageTag == R.ActiveStageTag && E.StageIteration == R.StageIteration;
		}) };
		if (!bKnown || P.EntrySequence <= R.EntrySequence)
		{
			bSync |= !bKnown || P.Run != R.Run || !FMath::IsNearlyEqual(P.ActiveStageStartServerTime, R.ActiveStageStartServerTime, 0.06)
				|| P.ActiveStageDuration != R.ActiveStageDuration;
			Prediction.State = R;
			Prediction.Inserts = 0;
			const auto Corrected{ Step(Context, Comp, R, GetServerNow(Context)) };
			bSync |= Corrected.CompletionMode != EGate::Timed;
			Context.Instance.OnReloadCorrection.Broadcast(Context.ComponentIndex, Corrected);
		}
	}
	if (!bGap)
	{
		for (auto Event : Records)
		{
			if (!Tag(Event.EventType).IsValid())
			{
				bSync = true;
				continue;
			}
			if (Matches(Event.Run) && Emitted.ContainsByPredicate([&](const FRecord& E)
			{
				return E.Run.OwnerEpoch == Event.Run.OwnerEpoch && E.EventType == Event.EventType
					&& E.StageTag == Event.StageTag && E.StageIteration == Event.StageIteration;
			}))
			{
				continue;
			}
			const bool bLive{ R.bIsReloading && Event.Sequence == R.EntrySequence };
			if (bLive)
			{
				Event.StartProgress = Progress(R, GetServerNow(Context));
			}
			Emit(Context, Comp, Event, false, !bLive && Event.Sequence < R.ReloadSequence);
		}
	}
	else if (bConfirmedEnd && Tag(R.LastTerminal.EventType).IsValid())
	{
		Emit(Context, Comp, R.LastTerminal, false, R.LastTerminal.Sequence < R.ReloadSequence);
	}
	if (bSync)
	{
		SyncReloadVisualState(Context, Data, nullptr);
	}
}
