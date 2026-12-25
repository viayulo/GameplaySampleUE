#include "EquipmentReloadInteraction.h"
#include "Net/EquipmentRecentHistory.h"

#include "Engine/World.h"
#include "EquipmentDefinition.h"
#include "EquipmentGameplayTags.h"
#include "EquipmentInstance.h"
#include "EquipmentManagerComponent.h"
#include "EquipmentReloadCoordinatorComponent.h"
#include "EquipmentResourceBinding.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Pawn.h"
#include "Misc/DataValidation.h"
#include "Templates/UnrealTemplate.h"
#include "Net/Core/PushModel/PushModel.h"
#include "TimerManager.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(EquipmentReloadInteraction)

namespace UE::Equipment::Reload
{
	using FKey = FEquipmentReloadEntryKey;
	using FStep = FEquipmentReloadStepResult;
	using EStatus = EEquipmentReloadStatus;
	using ESignal = EEquipmentReloadSignalType;
	using EGate = EEquipmentReloadStageCompletionMode;
	using EControl = EEquipmentReloadControl;
	using EResult = EEquipmentReloadReceiptResult;
	using EDenial = EEquipmentReloadDenial;

	[[nodiscard]] static int32 PoolIndex(const UEquipmentInstance& Host, FGameplayTag Id)
	{
		if (!Host.GetDefinition()) { return INDEX_NONE; }
		const auto Match{ Private::FResourceBinding::Find(*Host.GetDefinition(), Id,
			[&](int32 Index, FConstStructView) { return Host.GetResolvedGlobalSystem(Index); }) };
		return Match.GlobalSystem ? Match.Index : INDEX_NONE;
	}

	[[nodiscard]] static UEquipmentInstance* SourceFor(const UEquipmentInstance& Host, int32 Serial)
	{
		return Host.FindCommittedNodeBySerialId(Serial);
	}

	[[nodiscard]] static UEquipmentInstance* HostFor(UEquipmentInstance* Source, const FKey& Key)
	{
		if (!IsValid(Source) || Source->GetInstanceSerialId() != Key.Run.Request.SourceSerial) { return nullptr; }
		auto* Host{ Source->ResolveReloadHostBySerial(Key.HostSerial) };
		return Host && Host->GetInstanceSerialId() == Key.HostSerial && PoolIndex(*Host, Key.ResourceIdTag) == Key.ComponentIndex
			? Host : nullptr;
	}

	[[nodiscard]] static bool Eligible(const UEquipmentInstance& Source, EEquipmentModuleInputFilter Filter)
	{
		const auto* Root{ Source.GetRootInstance() };
		const auto* Active{ Root->GetEffectiveActiveModuleInstance() };
		return Filter == EEquipmentModuleInputFilter::AlwaysEligible
			|| (Filter == EEquipmentModuleInputFilter::OnlyWhenRootModuleActive ? Root == Active : Source.GetExecutionHostInstance() == Active);
	}
}

#if WITH_EDITOR
void FEquipmentComponent_ReloadInput::ValidateComponent(int32 ComponentIndex, FDataValidationContext& Context) const
{
	TSet<FGameplayTag> Actions;
	for (const auto& Binding : Bindings)
	{
		if (!Binding.InteractionTag.IsValid() || (!Binding.bLogical && !Binding.bPhysical && !Binding.bAuthorityAI)
			|| (Binding.bLogical && (!Binding.EquipmentActionTag.IsValid() || Actions.Contains(Binding.EquipmentActionTag))))
		{
			Context.AddError(INVTEXT("Reload inputs need distinct logical actions, an interaction tag and a permitted source."));
		}
		if (Binding.bLogical) { Actions.Add(Binding.EquipmentActionTag); }
	}
}
#endif

const UScriptStruct* UEquipmentGlobalSystem_ReloadInput::GetTargetComponentType() const
{
	return FEquipmentComponent_ReloadInput::StaticStruct();
}

bool UEquipmentGlobalSystem_ReloadInput::Capture(const FEquipmentGlobalContext& Context, FConstStructView Data,
	FGameplayTag Action, FEquipmentReloadEntryKey& Entry, FGameplayTag& Interaction)
{
	if (!UEquipmentReloadCoordinatorComponent::Find(Context.Manager)) { return false; }
	for (const auto& Binding : Data.Get<FEquipmentComponent_ReloadInput>().Bindings)
	{
		if (!Binding.bLogical || Binding.EquipmentActionTag != Action) { continue; }
		auto* Host{ Context.Instance.ResolveReloadHost(Binding.bRootHost) };
		FEquipmentReloadStepResult Step;
		if (Host->QueryReloadStep(Binding.ResourceIdTag, Step) && Step.Key.Run.Request.SourceSerial == Context.Instance.GetInstanceSerialId()
			&& (Binding.InteractionTag == Step.InteractionTag || Binding.InteractionTag == Step.FinishLoopTag
				|| Binding.InteractionTag == EquipmentTags::Interaction_Reload_Cancel))
		{
			if (Entry.IsValid()) { Entry = {}; return false; }
			Entry = Step.Key;
			Interaction = Binding.InteractionTag;
		}
	}
	return Entry.IsValid();
}

EEquipmentActionInputRole UEquipmentGlobalSystem_ReloadInput::GetActionInputRole(const FEquipmentGlobalContext& Context,
	FConstStructView Data, FGameplayTag Action, int32& Priority) const
{
	FEquipmentReloadEntryKey Entry;
	FGameplayTag Interaction;
	if (!Capture(Context, Data, Action, Entry, Interaction)) { return EEquipmentActionInputRole::None; }
	Priority = MAX_int32;
	return EEquipmentActionInputRole::Consumer;
}

void UEquipmentGlobalSystem_ReloadInput::OnActionInput(const FEquipmentGlobalContext& Context, FConstStructView Data,
	FGameplayTag Action, EEquipmentInputEvent Event) const
{
	auto* Reload{ UEquipmentReloadCoordinatorComponent::Find(Context.Manager) };
	if (Event == EEquipmentInputEvent::Pressed && Reload && Context.CapturedReloadEntry.IsValid())
	{
		Reload->RequestReloadInteraction(&Context.Instance, Context.CapturedReloadEntry.ResourceIdTag,
			Context.CapturedReloadEntry, Context.CapturedReloadInteraction);
	}
}

bool UEquipmentReloadCoordinatorComponent::HasReloadBinding(const UEquipmentInstance& Host, int32 ComponentIndex, int32 SourceSerial,
	FGameplayTag Action, bool bPhysical) const
{
	using namespace UE::Equipment::Reload;
	auto* Source{ SourceFor(Host, SourceSerial) };
	if (!Action.IsValid() || !Source || !Source->GetDefinition() || !IsInstanceAttachedToLiveSlot(Source)) { return false; }
	const bool bCancel{ Action == EquipmentTags::Interaction_Reload_Cancel };
	const bool bAI{ ReloadControl == EControl::AuthorityAI };
	if (bPhysical)
	{
		if ((ReloadControl != EControl::PhysicalOnly && ReloadControl != EControl::Mixed)
			|| !ReloadAdapter.IsValid() || !ReloadAdapter->Supports(*Source, Action)) { return false; }
	}
	else if (!bCancel && ReloadControl == EControl::PhysicalOnly) { return false; }
	int32 Matches{};
	for (const auto& Data : Source->GetDefinition()->Components)
	{
		const auto* Input{ Data.GetPtr<FEquipmentComponent_ReloadInput>() };
		if (!Input || !Eligible(*Source, Input->ModuleInputFilter)) { continue; }
		for (const auto& B : Input->Bindings)
		{
			if (B.InteractionTag == Action && Source->ResolveReloadHost(B.bRootHost) == &Host
				&& PoolIndex(Host, B.ResourceIdTag) == ComponentIndex && (B.bAllowStowed || Host.IsReadyForUse())
				&& (bPhysical ? B.bPhysical : bAI ? B.bAuthorityAI : B.bLogical && B.EquipmentActionTag.IsValid()))
			{
				++Matches;
			}
		}
	}
	return Matches == 1;
}

void UEquipmentReloadCoordinatorComponent::DescribeReloadInput(const UEquipmentInstance& Host, FEquipmentResourceQuery& Info, bool bWindowOpen) const
{
	if (!Info.bIsReloading || !Info.bEntryConfirmed || (!Host.IsLocallyControlled() && !Host.HasAuthority())) { return; }
	const auto& Key{ Info.ReloadEntry };
	Info.bReloadInteractionPending = PendingReloadActions.ContainsByPredicate([&](const auto& Pending) { return Pending.Entry == Key; });
	if (Info.bReloadInteractionPending || !Info.bWaitingForReloadInteraction) { return; }
	Info.bCanSubmitReloadInteraction = bWindowOpen && HasReloadBinding(Host, Key.ComponentIndex, Key.Run.Request.SourceSerial, Info.InteractionTag);
	Info.bCanFinishReloadLoop = HasReloadBinding(Host, Key.ComponentIndex, Key.Run.Request.SourceSerial, Info.FinishLoopTag);
}

// The manager owns the registration. Items, ability callbacks and timer captures stay weak.
// A detached registration can finish unwinding a paid mutation but cannot start another one.
struct FEquipmentReloadDriver
{
	using FStep = FEquipmentReloadStepResult;
	using FKey = FEquipmentReloadEntryKey;
	using EStatus = EEquipmentReloadStatus;
	using ESignal = EEquipmentReloadSignalType;
	uint64 Id{};
	TWeakObjectPtr<UEquipmentReloadCoordinatorComponent> Coordinator;
	TWeakObjectPtr<UEquipmentInstance> Source;
	TWeakObjectPtr<UEquipmentInstance> Host;
	TWeakObjectPtr<UObject> Provider;
	FGameplayTag Pool;
	FGameplayTag Slot;
	int32 Index{ INDEX_NONE };
	bool bTagged{};
	bool bAllowStowed{};
	bool bWaitForStowDeadline{};
	bool bBound{};
	bool bBusy{};
	bool bProcessing{};
	bool bRecheck{};
	bool bDetached{};
	FTimerHandle Timer;
	FEquipmentReloadDriverHooks Hooks;
	FStep Current;
	TWeakObjectPtr<UEquipmentReloadPhysicalSource> Reservation;
	int64 PhysicalId{};
	FKey ReservedKey;

	void ReleaseObject(bool bAccepted = false, bool bTransferred = false)
	{
		const auto Old{ PhysicalId };
		PhysicalId = 0;
		if (Old && Reservation.IsValid()) { Reservation->Release(ReservedKey, Old, bAccepted, bTransferred); }
	}

	[[nodiscard]] bool Valid() const
	{
		auto* M{ Coordinator.Get() };
		auto* H{ Host.Get() };
		auto* S{ Source.Get() };
		return !bDetached && M && S && H && M->IsInstanceAttachedToLiveSlot(S) && M->IsInstanceAttachedToLiveSlot(H)
			&& H->GetRootInstance()->GetSlotTag() == Slot && H->GetRootInstance() == S->GetRootInstance()
			&& (!bTagged || (!Provider.IsStale() && Provider.Get() == M->ResolveResourceProvider()))
			&& (Hooks.IsCurrent ? Hooks.IsCurrent() : ((bAllowStowed || H->IsReadyForUse())
				&& UE::Equipment::Reload::Eligible(*S, EEquipmentModuleInputFilter::OnlyWhenActiveModule)));
	}

	void Stop(bool bInterrupt)
	{
		if (bDetached) { return; }
		auto* M{ Coordinator.Get() };
		const auto Ending{ Current };
		if (M) { M->ReleaseReloadDriver(Id); }
		if (PhysicalId && !bProcessing) { ReleaseObject(); }
		if (M && M->ReloadAdapter.IsValid()) { M->ReloadAdapter->Retire(Ending.Key); }
		if (bInterrupt && Host.IsValid() && bBound) { Host->InterruptReload(Pool, Ending.Handle); }
		if (Hooks.End)
		{
			auto Result{ Ending };
			if (bInterrupt) { Result.Status = EStatus::Interrupted; }
			Hooks.End(Result);
		}
	}

	void Schedule(double Deadline)
	{
		if (Hooks.Schedule) { Hooks.Schedule(Current, Deadline); return; }
		auto* M{ Coordinator.Get() };
		if (!M || !M->GetWorld()) { return; }
		auto& Timers{ M->GetWorld()->GetTimerManager() };
		Timers.ClearTimer(Timer);
		if (Deadline < 0) { return; }
		const auto Wake{ FTimerDelegate::CreateUObject(M, &UEquipmentReloadCoordinatorComponent::WakeReloadDriver, Id, Current.Key) };
		const float Delay{ static_cast<float>(Deadline - M->GetServerWorldTimeSeconds()) };
		if (Delay > 0) { Timers.SetTimer(Timer, Wake, Delay, false); }
		else { Timer = Timers.SetTimerForNextTick(Wake); }
	}

	FStep Drive(const FEquipmentReloadSignal* Initial)
	{
		using namespace UE::Equipment::Reload;
		FStep Result;
		if (!bBound || bBusy || bDetached) { return Result; }
		TGuardValue<bool> Guard{ bBusy, true };
		int32 Count{};
		bool bFirst{ true };
		for (;;)
		{
			if (bDetached) { return Result; }
			if (!Valid()) { ReleaseObject(); Stop(true); return Result; }
			auto* H{ Host.Get() };
			FStep Step;
			if (!H->QueryReloadStep(Pool, Step) || Step.Handle != Current.Handle)
			{
				Stop(true);
				return Result;
			}
			if (bFirst && Initial && Step.Key != Current.Key)
			{
				// A provider or validator callback superseded the captured edge.
				ReleaseObject();
				Initial = nullptr;
			}
			Current = Step;
			if (H->HasAuthority() && (Step.CompletionMode == EGate::Interaction || Step.CompletionMode == EGate::TimedAndInteraction)
				&& !Coordinator->HasReloadBinding(*H, Index, Source->GetInstanceSerialId(), Step.InteractionTag)
				&& !Coordinator->HasReloadBinding(*H, Index, Source->GetInstanceSerialId(), Step.InteractionTag, true))
			{
				Stop(true);
				return Result;
			}
			FEquipmentReloadSignal Signal;
			const bool bExplicit{ bFirst && Initial };
			if (bExplicit) { Signal = *Initial; }
			if (PhysicalId && (Reservation != Coordinator->ReloadAdapter || !Reservation.IsValid() || !Reservation->StillValid(Step.Key, PhysicalId)))
			{
				ReleaseObject();
				if (!Step.bInteractionSatisfied) { return Result; }
				Signal = { ESignal::Revoke };
			}
			double Deadline{ Step.bNeedsTimer ? Step.Deadline : -1 };
			if (Step.CapacityDeadline > 0 && (Deadline < 0 || Step.CapacityDeadline < Deadline))
			{
				Deadline = Step.CapacityDeadline;
			}
			const double Now{ Coordinator->GetServerWorldTimeSeconds() };
			if (Count >= 128 || (!bExplicit && Signal.Type != ESignal::Revoke && !bRecheck && (Deadline < 0 || Deadline > Now)))
			{
				Schedule(Count >= 128 && bRecheck ? Now : Deadline);
				return Result;
			}
			if (bRecheck && !bExplicit && Signal.Type == ESignal::Timer) { Signal.Type = ESignal::ContextChanged; }
			bRecheck = false;
			++Count;
			FStep Next;
			bProcessing = true;
			const bool bOk{ H->ProcessReloadSignal(Step.Key, Signal, Next) };
			bProcessing = false;
			if (bFirst) { Result = Next; bFirst = false; }
			if (PhysicalId && (bDetached || !bOk || Next.Disposition != EEquipmentReloadDisposition::Waiting))
			{
				ReleaseObject(bOk || Next.AmountTransferred > 0, Next.AmountTransferred > 0);
			}
			if (bDetached) { return Result; }
			if (!bOk)
			{
				if (Next.Status == EStatus::Interrupted) { Stop(true); }
				return Result;
			}
			if (Coordinator.IsValid() && Coordinator->ReloadAdapter.IsValid() && (Step.Key != Next.Key || Next.Status != EStatus::Active))
			{
				Coordinator->ReloadAdapter->Retire(Step.Key);
			}
			Current = Next;
			if (Next.Status == EStatus::AwaitingAuthority) { Schedule(-1); return Result; }
			if (Next.Status != EStatus::Active) { Stop(false); return Result; }
			if (Next.Disposition == EEquipmentReloadDisposition::Waiting && !bRecheck)
			{
				double Wake{ Next.bNeedsTimer ? Next.Deadline : -1 };
				if (Next.CapacityDeadline > Now && (Wake < 0 || Next.CapacityDeadline < Wake)) { Wake = Next.CapacityDeadline; }
				Schedule(Wake);
				return Result;
			}
		}
	}
};

uint64 UEquipmentReloadCoordinatorComponent::RegisterReloadDriver(UEquipmentInstance& Source, UEquipmentInstance& Host,
	FGameplayTag Pool, bool bAllowStowed, FEquipmentReloadDriverHooks Hooks)
{
	using namespace UE::Equipment::Reload;
	const int32 Index{ PoolIndex(Host, Pool) };
	if (Index == INDEX_NONE || Source.GetRootInstance() != Host.GetRootInstance()
		|| !IsInstanceAttachedToLiveSlot(&Source) || !IsInstanceAttachedToLiveSlot(&Host)
		|| ReloadDrivers.ContainsByPredicate([&](const auto& D) { return D->Host.Get() == &Host && D->Index == Index; }))
	{
		return 0;
	}
	auto Driver{ MakeShared<FEquipmentReloadDriver>() };
	Driver->Coordinator = this;
	Driver->Id = ++NextReloadDriver;
	Driver->Source = &Source;
	Driver->Host = &Host;
	Driver->Pool = Pool;
	Driver->Index = Index;
	Driver->Slot = Host.GetRootInstance()->GetSlotTag();
	Driver->bAllowStowed = bAllowStowed;
	Driver->Hooks = MoveTemp(Hooks);
	Driver->Provider = ResolveResourceProvider();
	ReloadDrivers.Add(Driver);
	FEquipmentResourceQuery Info;
	Driver->bTagged = Host.HasAuthority() && Host.QueryResourceInfo(Pool, Info) && Info.ReserveResourceTag.IsValid();
	return Driver->bDetached ? 0 : Driver->Id;
}

bool UEquipmentReloadCoordinatorComponent::BindReloadDriver(uint64 Id, const FEquipmentReloadStepResult& Step)
{
	const auto Driver{ FindReloadDriver(Id) };
	if (!Driver || Driver->bBound || !Driver->Source.IsValid()
		|| Step.Handle.Request.SourceSerial != Driver->Source->GetInstanceSerialId()) { return false; }
	Driver->Current = Step;
	Driver->bBound = true;
	Driver->Drive(nullptr);
	return true;
}

TSharedPtr<FEquipmentReloadDriver> UEquipmentReloadCoordinatorComponent::FindReloadDriver(uint64 Id) const
{
	for (const auto& Driver : ReloadDrivers)
	{
		if (Driver->Id == Id) { return Driver; }
	}
	return {};
}

void UEquipmentReloadCoordinatorComponent::ReleaseReloadDriver(uint64 Id)
{
	const auto Driver{ FindReloadDriver(Id) };
	if (!Driver) { return; }
	Driver->bDetached = true;
	ReloadDrivers.RemoveSingleSwap(Driver);
	if (GetWorld()) { GetWorld()->GetTimerManager().ClearTimer(Driver->Timer); }
	ForgetReloadEntry(Driver->Current.Key);
	if (!Driver->bProcessing)
	{
		Driver->ReleaseObject();
		if (ReloadAdapter.IsValid()) { ReloadAdapter->Retire(Driver->Current.Key); }
	}
}

void UEquipmentReloadCoordinatorComponent::WakeReloadDriver(uint64 Id, FEquipmentReloadEntryKey Key)
{
	const auto Driver{ FindReloadDriver(Id) };
	if (Driver && Driver->Current.Key == Key)
	{
		Driver->bWaitForStowDeadline = false;
		Driver->Drive(nullptr);
	}
}

void UEquipmentReloadCoordinatorComponent::CorrectReloadDriver(uint64 Id, const FEquipmentReloadStepResult& Step)
{
	const auto Driver{ FindReloadDriver(Id) };
	if (!Driver || !Driver->bBound || Driver->Current.Handle.Request != Step.Handle.Request) { return; }
	if (Step.Key != Driver->Current.Key || Step.GateRevision != Driver->Current.GateRevision)
	{
		ForgetReloadEntry(Driver->Current.Key);
	}
	Driver->Current = Step;
	if (Step.Status == EEquipmentReloadStatus::Active) { Driver->Drive(nullptr); }
	else if (Step.Status == EEquipmentReloadStatus::AwaitingAuthority) { Driver->Schedule(-1); }
	else { Driver->Stop(false); }
}

bool UEquipmentReloadCoordinatorComponent::StartNativeReload(UEquipmentInstance* Source, FGameplayTag Pool, bool bRootHost, bool bAllowStowed)
{
	FEquipmentReloadHandle Ignored;
	return StartNativeReload(Source, Pool, bRootHost, bAllowStowed, Ignored);
}

bool UEquipmentReloadCoordinatorComponent::StartNativeReload(UEquipmentInstance* Source, FGameplayTag Pool,
	bool bRootHost, bool bAllowStowed, FEquipmentReloadHandle& OutHandle)
{
	OutHandle = {};
	if (!IsValid(Source) || !Source->HasAuthority()) { return false; }
	auto* Host{ Source->ResolveReloadHost(bRootHost) };
	const uint64 Id{ RegisterReloadDriver(*Source, *Host, Pool, bAllowStowed, {}) };
	const auto Driver{ FindReloadDriver(Id) };
	FEquipmentReloadStepResult Step;
	if (!Driver || !Driver->Valid() || !Host->BeginReload(Pool, Host->AllocateReloadRequest(Source->GetInstanceSerialId()), Step))
	{
		ReleaseReloadDriver(Id);
		return false;
	}
	if (BindReloadDriver(Id, Step))
	{
		OutHandle = Step.Handle;
		return true;
	}
	Host->InterruptReload(Pool, Step.Handle);
	ReleaseReloadDriver(Id);
	return false;
}

void UEquipmentReloadCoordinatorComponent::NotifyReloadInterrupted(const UEquipmentInstance& Host, int32 Index, const FEquipmentReloadHandle& Handle)
{
	const auto Snapshot{ ReloadDrivers };
	for (const auto& Driver : Snapshot)
	{
		if (Driver->bBound && Driver->Host.Get() == &Host && Driver->Index == Index && Driver->Current.Handle == Handle)
		{
			Driver->Current.Status = EEquipmentReloadStatus::Interrupted;
			Driver->Stop(false);
		}
	}
}

void UEquipmentReloadCoordinatorComponent::RevalidateReloads()
{
	if (!GetOwner() || !GetOwner()->HasAuthority()) { return; }
	const FEquipmentReloadSignal Signal{ EEquipmentReloadSignalType::ContextChanged };
	const auto Snapshot{ ReloadDrivers };
	for (const auto& Driver : Snapshot)
	{
		// A timed GAS ability that refused cancellation owns its next readiness check.
		if (Driver->bWaitForStowDeadline && Driver->Host.IsValid() && !Driver->Host->IsReadyForUse()) { continue; }
		Driver->bWaitForStowDeadline = false;
		if (Driver->bBusy) { Driver->bRecheck = true; }
		else if (Driver->bBound) { Driver->Drive(&Signal); }
	}
}

void UEquipmentReloadCoordinatorComponent::ClearReloadDrivers()
{
	const auto Snapshot{ ReloadDrivers };
	for (const auto& Driver : Snapshot) { Driver->Stop(true); }
	PendingReloadActions.Reset();
}

void UEquipmentReloadCoordinatorComponent::InvalidateReloadSource(UEquipmentInstance& Source, bool bStow)
{
	const auto Snapshot{ ReloadDrivers };
	for (const auto& Driver : Snapshot)
	{
		if (Driver->Source.Get() != &Source && Driver->Host.Get() != &Source) { continue; }
		// GAS already asks for cancellation on stow. A timed, noncancelable spec
		// rechecks readiness at its existing deadline.
		if (bStow && !Driver->bAllowStowed && Driver->Hooks.End && Driver->Current.CompletionMode == EEquipmentReloadStageCompletionMode::Timed)
		{
			Driver->bWaitForStowDeadline = true;
			continue;
		}
		if (bStow && Driver->bAllowStowed && Driver->Valid())
		{
			const FEquipmentReloadSignal Recheck{ EEquipmentReloadSignalType::ContextChanged };
			if (Driver->bBusy) { Driver->bRecheck = true; }
			else if (GetOwner()->HasAuthority()) { Driver->Drive(&Recheck); }
			continue;
		}
		Driver->Stop(true);
	}
}

void UEquipmentReloadCoordinatorComponent::ForgetReloadEntry(const FEquipmentReloadEntryKey& Entry)
{
	PendingReloadActions.RemoveAll([&](const auto& Pending) { return Pending.Entry == Entry; });
}

void UEquipmentReloadCoordinatorComponent::SetPhysicalReloadSource(UEquipmentReloadPhysicalSource* Adapter)
{
	if (!GetOwner() || !GetOwner()->HasAuthority() || (Adapter && Adapter->GetOwner() != GetOwner())) { return; }
	ReloadAdapter = Adapter;
	RevalidateReloads();
}

void UEquipmentReloadCoordinatorComponent::SetReloadControl(EEquipmentReloadControl Control)
{
	if (GetOwner() && GetOwner()->HasAuthority() && ReloadControl != Control)
	{
		ReloadControl = Control;
		MARK_PROPERTY_DIRTY_FROM_NAME(UEquipmentReloadCoordinatorComponent, ReloadControl, this);
		ClearReloadDrivers();
		OnReloadInputChanged.Broadcast();
	}
}

void UEquipmentReloadCoordinatorComponent::OnRep_ReloadControl()
{
	PendingReloadActions.Reset();
	OnReloadInputChanged.Broadcast();
}

bool UEquipmentReloadCoordinatorComponent::RequestReloadInteraction(UEquipmentInstance* Source, FGameplayTag Pool,
	const FEquipmentReloadEntryKey& Entry, FGameplayTag Action)
{
	return SubmitReloadRequest(Source, Pool, Entry, Action, 0, false);
}

bool UEquipmentReloadCoordinatorComponent::RequestPhysicalReload(UEquipmentInstance* Source, const FEquipmentReloadEntryKey& Entry,
	FGameplayTag Action, int64 Id)
{
	return Id > 0 && SubmitReloadRequest(Source, Entry.ResourceIdTag, Entry, Action, Id, false);
}

bool UEquipmentReloadCoordinatorComponent::RequestAIReload(UEquipmentInstance* Source, const FEquipmentReloadEntryKey& Entry, FGameplayTag Action)
{
	return SubmitReloadRequest(Source, Entry.ResourceIdTag, Entry, Action, 0, true);
}

bool UEquipmentReloadCoordinatorComponent::SubmitReloadRequest(UEquipmentInstance* Source, FGameplayTag Pool,
	const FEquipmentReloadEntryKey& Key, FGameplayTag Action, int64 PhysicalId, bool bAI)
{
	using namespace UE::Equipment::Reload;
	auto* Host{ HostFor(Source, Key) };
	FStep Step;
	if (!Host || !Key.IsValid() || !Action.IsValid() || !IsInstanceAttachedToLiveSlot(Source)
		|| (!Host->HasAuthority() && (!Host->IsLocallyControlled() || bAI))
		|| PoolIndex(*Host, Pool) != Key.ComponentIndex || !Host->QueryReloadStep(Pool, Step) || Step.Key != Key || !Step.bConfirmed
		|| PendingReloadActions.ContainsByPredicate([&](const auto& Pending) { return Pending.Entry == Key; })) { return false; }
	if (Action != EquipmentTags::Interaction_Reload_Cancel
		&& (!Step.bWaitingForInteraction || (Action != Step.FinishLoopTag && (Action != Step.InteractionTag || !Step.bWindowOpen)))) { return false; }
	if (!PhysicalId && (bAI != (ReloadControl == EControl::AuthorityAI))) { return false; }
	if (!PhysicalId && !HasReloadBinding(*Host, Key.ComponentIndex, Key.Run.Request.SourceSerial, Action)) { return false; }
	FEquipmentReloadInteractionRequest Request;
	Request.Root = Source->GetRootInstance();
	Request.Attempt = ++NextReloadAttempt;
	Request.Entry = Key;
	Request.Action = Action;
	Request.PhysicalId = PhysicalId;
	if (Host->HasAuthority())
	{
		const uint64 Generation{ ControllerGeneration };
		const auto Receipt{ ReceiveReloadRequest(Request, bAI, true) };
		if (ControllerGeneration == Generation) { OnReloadReceipt.Broadcast(Receipt); }
	}
	else
	{
		PendingReloadActions.Add(Request);
		Server_ReloadInteraction(Request);
		Host->NotifyResourceStateChanged(Key.ComponentIndex);
	}
	return true;
}

void UEquipmentReloadCoordinatorComponent::Server_ReloadInteraction_Implementation(const FEquipmentReloadInteractionRequest& Request)
{
	// Gameplay callbacks can hand the pawn to a different player inside this request.
	const uint64 Generation{ ControllerGeneration };
	const auto Receipt{ ReceiveReloadRequest(Request, false) };
	if (ControllerGeneration == Generation) { Client_ReloadReceipt(Receipt); }
}

void UEquipmentReloadCoordinatorComponent::Client_ReloadReceipt_Implementation(const FEquipmentReloadReceipt& Receipt)
{
	ApplyReloadReceipt(Receipt);
}

void UEquipmentReloadCoordinatorComponent::ApplyReloadReceipt(const FEquipmentReloadReceipt& Receipt)
{
	using namespace UE::Equipment::Reload;
	const auto* Pending{ PendingReloadActions.FindByPredicate([&](const auto& P)
	{
		return P.Attempt == Receipt.Attempt && P.Entry == Receipt.Entry;
	}) };
	if (Pending && (Receipt.Result == EResult::Denied || Receipt.Result == EResult::Stale))
	{
		auto* Host{ HostFor(Pending->Root ? Pending->Root->FindCommittedNodeBySerialId(Receipt.Entry.Run.Request.SourceSerial) : nullptr, Receipt.Entry) };
		ForgetReloadEntry(Receipt.Entry);
		if (Host) { Host->NotifyResourceStateChanged(Receipt.Entry.ComponentIndex); }
	}
	OnReloadReceipt.Broadcast(Receipt);
}

FEquipmentReloadReceipt UEquipmentReloadCoordinatorComponent::ReceiveReloadRequest(const FEquipmentReloadInteractionRequest& Request, bool bAI, bool bLocalAuthority)
{
	using namespace UE::Equipment::Reload;
	const auto& Key{ Request.Entry };
	FEquipmentReloadReceipt Receipt;
	Receipt.Entry = Key;
	Receipt.Attempt = Request.Attempt;
	// Locally recognized strokes and AI do not share the remote owner's attempt counter.
	if (!bLocalAuthority && Request.Attempt <= LastReloadAttempt)
	{
		for (const auto& Previous : ReloadReceipts)
		{
			if (Previous.Attempt == Request.Attempt && Previous.Entry == Key) { return Previous; }
		}
		return Receipt;
	}
	const double Now{ GetServerWorldTimeSeconds() };
	if (Now - ReloadRateStart >= 1 || Now < ReloadRateStart) { ReloadRateCount = 0; ReloadRateStart = Now; }
	const uint64 Generation{ ControllerGeneration };
	auto Finish = [&](EResult Result, EDenial Reason)
	{
		Receipt.Result = Result;
		Receipt.Reason = Reason;
		if (bLocalAuthority || ControllerGeneration != Generation) { return Receipt; }
		UE::Equipment::AppendRecent<32>(ReloadReceipts, Receipt);
		return Receipt;
	};
	if (!bLocalAuthority) { LastReloadAttempt = Request.Attempt; }
	if (++ReloadRateCount > 32) { return Finish(EResult::Denied, EDenial::RateLimit); }
	auto* Source{ Request.Root && !Request.Root->GetParentInstance() ? Request.Root->FindCommittedNodeBySerialId(Key.Run.Request.SourceSerial) : nullptr };
	auto* Host{ HostFor(Source, Key) };
	FStep Step;
	if (!Host || !Host->HasAuthority() || !Key.IsValid() || !IsInstanceAttachedToLiveSlot(Source)
		|| !Host->QueryReloadStep(Key.ResourceIdTag, Step) || Step.Key != Key)
	{
		return Finish(EResult::Stale, EDenial::InvalidEntry);
	}
	Receipt.Sequence = Step.Sequence;
	Receipt.GateRevision = Step.GateRevision;
	TSharedPtr<FEquipmentReloadDriver> Driver;
	for (const auto& Candidate : ReloadDrivers)
	{
		if (Candidate->bBound && Candidate->Current.Key == Key && Candidate->Host.Get() == Host
			&& Candidate->Source.Get() == Source) { Driver = Candidate; break; }
	}
	if (!Driver || Driver->bBusy) { return Finish(EResult::Stale, EDenial::Superseded); }
	if (!Driver->Valid()) { Driver->Stop(true); return Finish(EResult::Stale, EDenial::Source); }
	const bool bPhysical{ Request.PhysicalId != 0 };
	if (bAI != (ReloadControl == EControl::AuthorityAI)
		|| !HasReloadBinding(*Host, Key.ComponentIndex, Key.Run.Request.SourceSerial, Request.Action, bPhysical))
	{
		return Finish(EResult::Denied, EDenial::Source);
	}
	if (Request.Action == EquipmentTags::Interaction_Reload_Cancel)
	{
		Driver->Stop(true);
		return Finish(EResult::Advanced, EDenial::None);
	}
	const bool bFinish{ Request.Action.IsValid() && Request.Action == Step.FinishLoopTag };
	if (!bFinish && Request.Action != Step.InteractionTag) { return Finish(EResult::Denied, EDenial::Action); }
	if (Step.bTimeSatisfied && Step.CompletionMode == EGate::TimedOrInteraction)
	{
		Driver->Drive(nullptr);
		return Finish(EResult::Stale, EDenial::Superseded);
	}
	if (Step.bInteractionSatisfied) { return Finish(EResult::Denied, EDenial::Latched); }
	if (!bFinish && !Step.bWindowOpen) { return Finish(EResult::Denied, EDenial::TooEarly); }
	if (bPhysical)
	{
		if (!ReloadAdapter.IsValid() || !ReloadAdapter->Reserve(Key, Request.Action, Request.PhysicalId))
		{
			return Finish(EResult::Denied, EDenial::Evidence);
		}
		Driver->Reservation = ReloadAdapter;
		Driver->PhysicalId = Request.PhysicalId;
		Driver->ReservedKey = Key;
	}
	const FEquipmentReloadSignal Signal{ bFinish ? ESignal::Finish : ESignal::Interaction, Request.Action };
	const auto Next{ Driver->Drive(&Signal) };
	Receipt.Sequence = Next.Sequence;
	Receipt.GateRevision = Next.GateRevision;
	if (Next.Disposition == EEquipmentReloadDisposition::Waiting && Next.bInteractionSatisfied)
	{
		return Finish(EResult::AcceptedWaiting, EDenial::None);
	}
	if (Next.Disposition == EEquipmentReloadDisposition::Advanced || Next.Disposition == EEquipmentReloadDisposition::Ended)
	{
		return Finish(EResult::Advanced, EDenial::None);
	}
	if (bPhysical) { Driver->ReleaseObject(); }
	return Finish(EResult::Denied, EDenial::Superseded);
}

#if WITH_DEV_AUTOMATION_TESTS
FEquipmentReloadReceipt UEquipmentReloadCoordinatorComponent::TestReloadRequest(const FEquipmentReloadInteractionRequest& Request)
{
	return ReceiveReloadRequest(Request, false);
}
#endif
