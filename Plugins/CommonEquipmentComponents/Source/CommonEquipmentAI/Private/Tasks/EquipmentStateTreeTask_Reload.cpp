#include "Tasks/EquipmentStateTreeTask_Reload.h"

#include "Containers/Array.h"
#include "EquipmentInstance.h"
#include "EquipmentManagerComponent.h"
#include "EquipmentReloadCoordinatorComponent.h"
#include "EquipmentReloadEvents.h"
#include "EquipmentReloadHistory.h"
#include "EquipmentReloadInteraction.h"
#include "EquipmentReloadTypes.h"
#include "EquipmentResourceTypes.h"
#include "EquipmentStateTreeHelpers.h"
#include "EquipmentTypes.h"
#include "GameFramework/Pawn.h"
#include "NativeGameplayTags.h"
#include "StateTreeExecutionContext.h"
#include "StateTreeLinker.h"

bool FEquipmentStateTreeTask_Reload::Link(FStateTreeLinker& Linker)
{
	Linker.LinkExternalData(PawnHandle);
	return Linker.GetStatus() == EStateTreeLinkerStatus::Succeeded;
}

UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_EquipmentAI_Reload, "Input.Equipment.Reload");

FEquipmentStateTreeTask_ReloadInstanceData::FEquipmentStateTreeTask_ReloadInstanceData()
	: ReloadInputTag(TAG_EquipmentAI_Reload)
{
}

struct FEquipmentAIReloadRun : TSharedFromThis<FEquipmentAIReloadRun>
{
	using FOptions = FEquipmentStateTreeTask_ReloadInstanceData;
	using EStatus = EStateTreeRunStatus;
	using EEvent = EEquipmentReloadEventType;
	using FHandle = FEquipmentReloadHandle;
	using FEntry = FEquipmentReloadEntryKey;

	TWeakObjectPtr<UEquipmentInstance> Host;
	TWeakObjectPtr<UEquipmentInstance> Source;
	TWeakObjectPtr<UEquipmentReloadCoordinatorComponent> Coordinator;
	FGameplayTag Pool;
	FGameplayTag Input;
	int32 Index{ INDEX_NONE };
	int32 SourceSerial{};
	UE::Equipment::AI::FControllerSubscription Subscription;
	FDelegateHandle EventListener, ReceiptListener;

	// Only Commit establishes ownership. Preserve terminal results by handle across
	// synchronous callbacks, including when the driver begins another run immediately.
	struct FObservation
	{
		FHandle Handle;
		EStatus Outcome{ EStatus::Running };
	};
	TArray<FObservation, TInlineAllocator<2>> Observations;
	int64 Baseline{};
	bool bStarting{};
	bool bOwned{};
	bool bDetached{};
	FHandle Tracked;
	EStatus Outcome{ EStatus::Running };

	FEntry Entry;
	FEntry Pending;
	FEntry Satisfied;
	float Wait{};
	float Cooldown{};
	float RetryDelay{};
	int32 Retries{};

	void Listen(APawn& Pawn)
	{
		EventListener = Host->OnEquipmentEventNative.AddSP(AsShared(), &FEquipmentAIReloadRun::OnEvent);
		ReceiptListener = Coordinator->OnReloadReceipt.AddSP(AsShared(), &FEquipmentAIReloadRun::OnReceipt);
		Subscription.Bind(Pawn, AsShared());
	}

	void OnPossessionLost()
	{
		if (bDetached) { return; }
		bDetached = true;
		Subscription.Reset();
		if (Host.IsValid()) { Host->OnEquipmentEventNative.Remove(EventListener); }
		if (Coordinator.IsValid()) { Coordinator->OnReloadReceipt.Remove(ReceiptListener); }
	}

	~FEquipmentAIReloadRun() { OnPossessionLost(); }

	[[nodiscard]] bool Arm()
	{
		FEquipmentResourceQuery Info;
		if (!Host.IsValid() || !Host->QueryResourceInfo(Pool, Info) || Info.ResourceComponentIndex != Index
			|| Info.bIsReloading || !Info.bCanReload || bDetached || !Host.IsValid() || !Source.IsValid() || !Coordinator.IsValid())
		{
			return false;
		}
		const auto* History{ Host->FindReloadHistory(Index) };
		Baseline = History && !History->RecentTransitions.IsEmpty() ? History->RecentTransitions.Last().Sequence : 0;
		Observations.Reset();
		bStarting = true;
		return true;
	}

	[[nodiscard]] static EStatus Status(EEvent Type)
	{
		if (Type == EEvent::Completed) { return EStatus::Succeeded; }
		if (Type == EEvent::Interrupted) { return EStatus::Failed; }
		return EStatus::Running;
	}

	void Observe(const FHandle& Run, EEvent Type)
	{
		if (Type == EEvent::Rejected || !Run.Request.ActivationId || Run.Request.SourceSerial != SourceSerial
			|| Run.StartSequence <= Baseline || (Type != EEvent::Started && Status(Type) == EStatus::Running)) { return; }
		auto* Found{ Observations.FindByPredicate([&](const FObservation& Record) { return Record.Handle == Run; }) };
		if (!Found) { Found = &Observations.Add_GetRef({ Run }); }
		if (Type != EEvent::Started) { Found->Outcome = Status(Type); }
	}

	void OnEvent(UEquipmentInstance& Sender, const FEquipmentEvent& Event)
	{
		const auto* Payload{ Event.Payload.GetPtr<FEquipmentReloadEventPayload>() };
		if (!Payload || Payload->bHistorical || Payload->ResourceComponentIndex != Index || Host.Get() != &Sender) { return; }
		if (bStarting) { Observe(Payload->Run, Payload->EventType); }
		else if (Tracked.Request.ActivationId && Payload->Run == Tracked && Status(Payload->EventType) != EStatus::Running)
		{
			Outcome = Status(Payload->EventType);
		}
	}

	[[nodiscard]] bool Live(FEquipmentReloadStepResult& Step) const
	{
		return Host.IsValid() && Host->QueryReloadStep(Pool, Step) && Step.Key.IsValid()
			&& Step.Key.HostSerial == Host->GetInstanceSerialId() && Step.Key.ComponentIndex == Index
			&& Step.Key.Run == Step.Handle;
	}

	[[nodiscard]] bool Commit(const FHandle* Native)
	{
		if (bDetached || !Host.IsValid()) { return false; }
		if (const auto* History{ Host->FindReloadHistory(Index) })
		{
			for (const auto& Record : History->RecentTransitions) { Observe(Record.Run, Record.EventType); }
		}
		if (Native)
		{
			if (!Native->Request.ActivationId) { return false; }
			Tracked = *Native;
		}
		else
		{
			FEquipmentReloadStepResult Step;
			if (Live(Step)) { Observe(Step.Handle, EEvent::Started); }
			if (Observations.Num() != 1) { return false; }
			Tracked = Observations[0].Handle;
		}
		bOwned = true;
		for (const auto& Record : Observations)
		{
			if (Record.Handle == Tracked) { Outcome = Record.Outcome; break; }
		}
		return true;
	}

	[[nodiscard]] EStatus Start(APawn& Pawn, const FOptions& Options)
	{
		const auto Target{ UE::Equipment::AI::Resolve(Pawn, Options) };
		Host = Target.Host;
		Source = Target.Source;
		Coordinator = UEquipmentReloadCoordinatorComponent::Find(Target.Manager);
		Pool = Options.ResourceIdTag;
		Input = Options.ReloadInputTag;
		FEquipmentResourceQuery Info;
		if (!Pawn.HasAuthority() || !Host.IsValid() || !Source.IsValid() || !Coordinator.IsValid()
			|| !Host->QueryResourceInfo(Pool, Info) || Info.ResourceComponentIndex == INDEX_NONE) { return EStatus::Failed; }
		Index = Info.ResourceComponentIndex;
		SourceSerial = Source->GetInstanceSerialId();
		Listen(Pawn);
		if (Info.bIsReloading)
		{
			FEquipmentReloadStepResult Step;
			if (Options.JoinPolicy == EEquipmentAIReloadJoinPolicy::StartOnly || !Live(Step)) { return EStatus::Failed; }
			Tracked = Step.Handle;
			return EStatus::Running;
		}
		if (!Info.bCanReload || Options.JoinPolicy == EEquipmentAIReloadJoinPolicy::JoinOnly) { return EStatus::Failed; }

		if (Options.DispatchMode == EEquipmentAIReloadDispatchMode::NativeCoordinator)
		{
			FHandle Direct;
			const bool bStarted{ Arm() && Coordinator->StartNativeReload(Source.Get(), Pool, Options.bUseRootWeaponHost, Options.bAllowStowed, Direct) };
			bStarting = false;
			return bStarted && Commit(&Direct) ? Outcome : EStatus::Failed;
		}

		FEquipmentInputPressFilter Filter;
		Filter.RequiredRoot = Target.Root;
		Filter.RequiredConsumer = Target.Source;
		Filter.bRequireSingleTarget = true;
		Filter.bFailIfRouteActive = Options.ConflictPolicy == EEquipmentAIInputConflictPolicy::FailIfActive;
		Filter.OnBeforeDispatchPress = [this]() { return Arm(); };
		uint64 Id{ Target.Manager->TryBeginInputPress(Input, Filter) };
		const bool bDispatched{ Id && bStarting };
		bStarting = false;
		// Close the observation window before release callbacks can create unrelated runs.
		const bool bCommitted{ bDispatched && Commit(nullptr) };
		UE::Equipment::AI::FinishPress(Target.Manager, Input, Id, EEquipmentInputEvent::Released);
		return bCommitted ? Outcome : EStatus::Failed;
	}

	void InterruptOwned()
	{
		FEquipmentReloadStepResult Step;
		if (bOwned && Live(Step) && Step.Handle == Tracked) { Host->InterruptReload(Pool, Tracked); }
	}

	[[nodiscard]] EStatus CannotInteract(bool bTimer)
	{
		if (bTimer) { return EStatus::Running; }
		InterruptOwned();
		return EStatus::Failed;
	}

	void Retry()
	{
		Pending = {};
		++Retries;
		Cooldown = RetryDelay;
	}

	void OnReceipt(const FEquipmentReloadReceipt& Receipt)
	{
		using EResult = EEquipmentReloadReceiptResult;
		if (!Pending.IsValid() || Receipt.Entry != Pending) { return; }
		if (Receipt.Result == EResult::Advanced || Receipt.Result == EResult::AcceptedWaiting
			|| (Receipt.Result == EResult::Denied && Receipt.Reason == EEquipmentReloadDenial::Latched))
		{
			Satisfied = Pending;
			Pending = {};
		}
		else { Retry(); }
	}

	[[nodiscard]] EStatus Update(const FOptions& Options, float DeltaTime)
	{
		if (Outcome != EStatus::Running) { return Outcome; }
		FEquipmentResourceQuery Info;
		FEquipmentReloadStepResult Step;
		if (bDetached || !Host.IsValid() || !Coordinator.IsValid() || !Host->QueryResourceInfo(Pool, Info)
			|| !Live(Step) || Step.Handle != Tracked)
		{
			if (Host.IsValid())
			{
				if (const auto* History{ Host->FindReloadHistory(Index) })
				{
					for (const auto& Record : History->RecentTransitions)
					{
						if (Record.Run == Tracked && Status(Record.EventType) != EStatus::Running) { return Status(Record.EventType); }
					}
				}
			}
			return Outcome == EStatus::Succeeded ? Outcome : EStatus::Failed;
		}
		if (!Info.bIsReloading || !Info.bWaitingForReloadInteraction || Info.ReloadEntry != Step.Key) { return EStatus::Running; }
		if (Entry != Info.ReloadEntry)
		{
			Entry = Info.ReloadEntry;
			Pending = Satisfied = {};
			Wait = Cooldown = 0.f;
			Retries = 0;
		}
		Wait += DeltaTime;
		Cooldown -= DeltaTime;
		const bool bTimer{ Info.CompletionMode == EEquipmentReloadStageCompletionMode::TimedOrInteraction && Info.bHasReloadTimer };
		if ((Options.InteractiveWaitTimeoutSeconds > 0.f && Wait >= Options.InteractiveWaitTimeoutSeconds)
			|| Retries > Options.MaxInteractionRetriesPerEntry) { return CannotInteract(bTimer); }
		if (Pending.IsValid() || Entry == Satisfied || !Info.bEntryConfirmed) { return EStatus::Running; }
		if (Coordinator->GetReloadControl() != EEquipmentReloadControl::AuthorityAI
			|| Tracked.Request.SourceSerial != SourceSerial || !Source.IsValid()) { return CannotInteract(bTimer); }

		const bool bWantFinish{ Info.FinishLoopTag.IsValid() && Info.MaxCapacity > 0.f
			&& Info.CurrentAmount / Info.MaxCapacity >= Options.EarlyFinishFillRatio };
		FGameplayTag Action;
		if (bWantFinish && Info.bCanFinishReloadLoop) { Action = Info.FinishLoopTag; }
		else if (bWantFinish && Coordinator->HasReloadBinding(*Host, Index, SourceSerial, Info.FinishLoopTag))
		{
			return EStatus::Running;
		}
		else if (Info.bCanSubmitReloadInteraction && Info.InteractionTag.IsValid()) { Action = Info.InteractionTag; }
		else if (!Coordinator->HasReloadBinding(*Host, Index, SourceSerial, Info.InteractionTag)) { return CannotInteract(bTimer); }
		else { return EStatus::Running; }

		if (Wait < Options.InteractiveStepDelaySeconds || Cooldown > 0.f) { return EStatus::Running; }
		// Authority broadcasts the receipt from inside RequestAIReload.
		RetryDelay = Options.InteractiveRetryCooldownSeconds;
		Pending = Entry;
		if (!Coordinator->RequestAIReload(Source.Get(), Entry, Action) && Pending.IsValid()) { Retry(); }
		if (Outcome != EStatus::Running) { return Outcome; }
		return Retries > Options.MaxInteractionRetriesPerEntry ? CannotInteract(bTimer) : EStatus::Running;
	}
};

EStateTreeRunStatus FEquipmentStateTreeTask_Reload::EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult&) const
{
	auto& Data{ Context.GetInstanceData(*this) };
	const auto Run{ MakeShared<FEquipmentAIReloadRun>() };
	const auto Result{ Run->Start(Context.GetExternalData(PawnHandle), Data) };
	if (Result == EStateTreeRunStatus::Running) { Data.Run = Run; }
	return Result;
}

EStateTreeRunStatus FEquipmentStateTreeTask_Reload::Tick(FStateTreeExecutionContext& Context, float DeltaTime) const
{
	const auto& Data{ Context.GetInstanceData(*this) };
	const auto Run{ Data.Run };
	return Run ? Run->Update(Data, DeltaTime) : EStateTreeRunStatus::Failed;
}

void FEquipmentStateTreeTask_Reload::ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult&) const
{
	auto& Data{ Context.GetInstanceData(*this) };
	if (auto Run{ MoveTemp(Data.Run) })
	{
		if (Data.bInterruptOwnedReloadOnExit) { Run->InterruptOwned(); }
	}
}
