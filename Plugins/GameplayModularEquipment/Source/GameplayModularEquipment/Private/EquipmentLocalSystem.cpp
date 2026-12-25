#include "EquipmentLocalSystem.h"
#include "Net/EquipmentRecentHistory.h"

#include "EquipmentInstanceAccess.h"
#include "EquipmentComponent.h"
#include "EquipmentGlobalSystem.h"
#include "EquipmentDefinition.h"
#include "EquipmentInstance.h"
#include "EquipmentManagerComponent.h"
#include "EquipmentLocalValues.h"
#include "EquipmentLog.h"
#include "Logging/StructuredLog.h"
#include "StructUtils/InstancedStruct.h"
#include "Templates/UnrealTemplate.h"
#include "UObject/Class.h"
#if WITH_EDITOR
#include "Misc/DataValidation.h"
#endif

#include UE_INLINE_GENERATED_CPP_BY_NAME(EquipmentLocalSystem)

bool FEquipmentLocalStep::Bind(const UEquipmentDefinition& Definition, TArray<int32>& Indices) const
{
	Indices.Reset();
	const auto* Implementation{ System.GetPtr() };
	if (!Implementation || System.GetScriptStruct() == FEquipmentLocalSystem::StaticStruct()
		|| !UE::Equipment::Local::ValidValue({ System.GetScriptStruct(), System.GetMemory() })
		|| !FEquipmentLocalStageTraits::IsStage(StageTag) || !Implementation->SupportsStage(StageTag)) { return false; }

	TArray<FEquipmentLocalRequirement> Arguments;
	Implementation->DescribeInputs(Arguments);
	for (const auto& Argument : Arguments)
	{
		if (!Argument.Type || !Argument.Type->IsChildOf(FEquipmentComponent::StaticStruct()) || !Argument.Selector.IsValid())
		{
			Indices.Reset();
			return false;
		}
		if (Argument.Selector.Scope != EEquipmentSelectorScope::DeclaringNode)
		{
			Indices.Add(INDEX_NONE);
			continue;
		}
		const int32 Index{ Definition.ResolveComponentIndex(Argument.Type, Argument.Selector) };
		if (Index == INDEX_NONE && !Argument.bOptional)
		{
			Indices.Reset();
			return false;
		}
		Indices.Add(Index);
	}
	return true;
}

#if WITH_EDITOR
EDataValidationResult UEquipmentLocalSystemPreset::IsDataValid(FDataValidationContext& Context) const
{
	const auto Base{ Super::IsDataValid(Context) };
	const auto Before{ Context.GetNumErrors() };
	ValidateSchedule(Context);
	return Base == EDataValidationResult::Invalid || Context.GetNumErrors() > Before
		? EDataValidationResult::Invalid : EDataValidationResult::Valid;
}

void UEquipmentLocalSystemPreset::ValidateSchedule(FDataValidationContext& Context, const UEquipmentDefinition* Definition) const
{
	for (int32 Index{}; Index < Steps.Num(); ++Index)
	{
		if (!Steps[Index].System.IsValid() || Steps[Index].System.GetScriptStruct() == FEquipmentLocalSystem::StaticStruct())
		{
			Context.AddError(FText::Format(INVTEXT("Local step {0} needs a concrete system."), FText::AsNumber(Index)));
			continue;
		}
		const auto& Config{ Steps[Index].System };
		if (!UE::Equipment::Local::ValidValue({ Config.GetScriptStruct(), Config.GetMemory() }))
		{
			Context.AddError(FText::Format(INVTEXT("Local step {0} may only contain values."), FText::AsNumber(Index)));
			continue;
		}
		const auto& System{ Config.Get() };
		TArray<FEquipmentLocalRequirement> Inputs;
		System.DescribeInputs(Inputs);
		if (!FEquipmentLocalStageTraits::IsStage(Steps[Index].StageTag) || !System.SupportsStage(Steps[Index].StageTag))
		{
			Context.AddError(FText::Format(INVTEXT("Local step {0} does not support this stage."), FText::AsNumber(Index)));
		}
		for (const auto& Input : Inputs)
		{
			if (!Input.Type || !Input.Type->IsChildOf(FEquipmentComponent::StaticStruct()) || !Input.Selector.IsValid())
			{
				Context.AddError(FText::Format(INVTEXT("Local step {0} has an invalid component selector."), FText::AsNumber(Index)));
			}
			else if (Input.Selector.Scope != EEquipmentSelectorScope::DeclaringNode
				&& FEquipmentLocalStageTraits::Resolve(Steps[Index].StageTag).Scope == EEquipmentLocalStageScope::NodeLocal)
			{
				Context.AddError(FText::Format(INVTEXT("Local lifecycle step {0} must bind on the declaring node."), FText::AsNumber(Index)));
			}
			else if (Definition && Input.Selector.Scope == EEquipmentSelectorScope::DeclaringNode)
			{
				Definition->ValidateComponentSelector(Context, FString::Printf(TEXT("Local step %d"), Index), Input.Type, Input.Selector);
			}
		}
	}
}
#endif

namespace UE::Equipment::Local
{
	static FEquipmentComponentAddress ResolveAddress(UEquipmentInstance& Host, UEquipmentInstance& Node,
		const FEquipmentLocalRequirement& Requirement)
	{
		const auto& Selector{ Requirement.Selector };
		if (Selector.Scope != EEquipmentSelectorScope::EffectiveInPartition)
		{
			auto& Owner{ Selector.Scope == EEquipmentSelectorScope::ExecutionHost ? Host : Node };
			return { Owner.GetInstanceSerialId(), Owner.GetDefinition()->ResolveComponentIndex(Requirement.Type, Selector) };
		}
		// Resolve the selected occurrence on each node before applying override precedence.
		FEquipmentComponentAddress Result;
		int32 Priority{ MIN_int32 };
		int32 BestDepth{ -1 };
		Host.ForEachTreeNodeCanonical([&](UEquipmentInstance& Part, int32 Depth)
		{
			const auto* Def{ Part.GetDefinition() };
			const int32 Index{ Def->ResolveComponentIndex(Requirement.Type, Selector) };
			const auto* Config{ Index == INDEX_NONE ? nullptr : Def->GetComponentAt(Index).GetPtr() };
			if (!Config || (Depth && !Config->bOverridesHostComponent)) { return; }
			if (Config->OverridePriority > Priority || (Config->OverridePriority == Priority && Depth > BestDepth))
			{
				Priority = Config->OverridePriority;
				BestDepth = Depth;
				Result = { Part.GetInstanceSerialId(), Index };
			}
		}, true);
		return Result;
	}
}

void UEquipmentInstance::CompileSteps(UEquipmentInstance& DeclaringNode, EEquipmentLocalStageScope Scope, TArray<FEquipmentBoundStep>& Out)
{
	const auto* Def{ DeclaringNode.GetDefinition() };
	const auto* Preset{ Def ? Def->LocalSystemPreset.Get() : nullptr };
	if (!Preset) { return; }
	for (int32 Index{}; Index < Preset->Steps.Num(); ++Index)
	{
		const auto& Step{ Preset->Steps[Index] };
		TArray<int32> Preview;
		if (FEquipmentLocalStageTraits::Resolve(Step.StageTag).Scope != Scope || !Step.Bind(*Def, Preview)) { continue; }
		FEquipmentBoundStep Bound;
		Bound.Step = Step;
		Bound.Preset = Preset;
		Bound.StepIndex = Index;
		Bound.DeclaringNodeSerialId = DeclaringNode.InstanceSerialId;
		TArray<FEquipmentLocalRequirement> Requirements;
		Step.System.Get().DescribeInputs(Requirements);
		for (const auto& Req : Requirements)
		{
			if (Scope == EEquipmentLocalStageScope::NodeLocal && Req.Selector.Scope != EEquipmentSelectorScope::DeclaringNode) { break; }
			const auto Address{ UE::Equipment::Local::ResolveAddress(*this, DeclaringNode, Req) };
			if (Address.ComponentIndex == INDEX_NONE && !Req.bOptional) { break; }
			Bound.Inputs.Add(Address);
		}
		if (Bound.Inputs.Num() == Requirements.Num()) { Out.Add(MoveTemp(Bound)); }
	}
}

void UEquipmentInstance::CompileLocalSchedules()
{
	TArray<FEquipmentBoundStep> Next;
	ForEachTreeNodeCanonical([&](UEquipmentInstance& Node, int32)
	{
		CompileSteps(Node, EEquipmentLocalStageScope::ExecutionPartition, Next);
	}, true);
	for (auto& Entry : Next)
	{
		if (const auto* Old{ PartitionSchedule.FindByPredicate([&](const auto& Previous)
			{ return Entry.DeclaringNodeSerialId == Previous.DeclaringNodeSerialId && Entry.Preset == Previous.Preset
				&& Entry.StepIndex == Previous.StepIndex; }) })
		{
			Entry.Scratch = Old->Scratch;
		}
	}
	PartitionSchedule = MoveTemp(Next);
	++ScheduleRevision;
}

void UEquipmentInstance::BindLocalSystems()
{
	UnbindLocalSystems();
	bLocalSystemsBound = true;
	CompileSteps(*this, EEquipmentLocalStageScope::NodeLocal, LocalSchedule);
	if (GetExecutionHostInstance() == this) { CompileLocalSchedules(); }
}

void UEquipmentInstance::UnbindLocalSystems()
{
	bLocalSystemsBound = false;
	++ScheduleRevision;
	RecentFeedback.Reset();
	DeferredLocalStages.Reset();
	LocalSchedule.Reset();
	PartitionSchedule.Reset();
}

bool UEquipmentInstance::EvaluateLocalStageSync(FGameplayTag StageTag, FStructView MutablePayload)
{
	const auto Traits{ FEquipmentLocalStageTraits::Resolve(StageTag) };
	if (Traits.DeliveryPolicy != EEquipmentStageDeliveryPolicy::SynchronousEvaluation || bTerminatingLocalStage
		|| !MutablePayload.IsValid() || MutablePayload.GetScriptStruct() != Traits.ExpectedPayloadType
		|| !UE::Equipment::Local::ValidValue(MutablePayload))
	{
		UE_LOGFMT(LogEquipment, Warning, "Invalid synchronous evaluation for {Stage}", StageTag.ToString());
		return false;
	}
	auto* Host{ Traits.Scope == EEquipmentLocalStageScope::ExecutionPartition ? GetExecutionHostInstance() : this };
	if (Host->PartitionSchedule.IsEmpty() && Host->LocalSchedule.IsEmpty()) { return true; }
	FEquipmentLocalEvent Event{ StageTag };
	Event.EventId.SourceSerial = InstanceSerialId;
	// The built-in rates consist only of scalars. Custom payloads can acquire unsafe dynamic
	// fields during evaluation, so only copy a validated result back to the caller.
	if (StageTag == EquipmentTags::Stage_PrepareTrigger)
	{
		Host->EvaluateLocalStage(Event, MutablePayload, Traits.bReverseOrder);
		return true;
	}
	FInstancedStruct Tentative{ FConstStructView{ MutablePayload } };
	Host->EvaluateLocalStage(Event, FStructView{ Tentative }, Traits.bReverseOrder);
	if (!UE::Equipment::Local::ValidValue(Tentative)) { return false; }
	MutablePayload.GetScriptStruct()->CopyScriptStruct(MutablePayload.GetMemory(), Tentative.GetMemory());
	return true;
}

bool UEquipmentInstance::NotifyLocalStage(FGameplayTag StageTag, TInstancedStruct<FEquipmentStagePayload> Payload,
	FVector Origin, bool bHasOrigin, FEquipmentResourceOperation Operation)
{
	using EPolicy = EEquipmentStageDeliveryPolicy;
	if (!bLocalSystemsBound || bTerminatingLocalStage || !FEquipmentLocalStageTraits::IsStage(StageTag)) { return false; }
	const auto Traits{ FEquipmentLocalStageTraits::Resolve(StageTag) };
	if (Traits.DeliveryPolicy == EPolicy::SynchronousEvaluation
		|| (Traits.ExpectedPayloadType && Payload.GetScriptStruct() != Traits.ExpectedPayloadType)
		|| (Payload.IsValid() && !UE::Equipment::Local::ValidValue({ Payload.GetScriptStruct(), Payload.GetMemory() })))
	{
		UE_LOGFMT(LogEquipment, Warning, "Invalid notification payload or policy for {Stage}", StageTag.ToString());
		return false;
	}
	FEquipmentLocalEvent Event{ StageTag, Origin, bHasOrigin, Operation, false, MoveTemp(Payload) };
	if (!++PresentationSequence) { ++PresentationSequence; }
	Event.EventId = { GetInstanceSerialId(), PresentationSequence, Operation };
	auto* Host{ Traits.Scope == EEquipmentLocalStageScope::ExecutionPartition ? GetExecutionHostInstance() : this };
	return Host->DispatchLocalNotification(MoveTemp(Event), Traits);
}

bool UEquipmentInstance::DispatchLocalNotification(FEquipmentLocalEvent Event, FEquipmentLocalStageTraits Traits)
{
	using EPolicy = EEquipmentStageDeliveryPolicy;
	if (!bLocalSystemsBound || bTerminatingLocalStage) { return false; }
	if (Traits.DeliveryPolicy == EPolicy::TerminalNotification)
	{
		TGuardValue<bool> Terminal{ bTerminatingLocalStage, true };
		++ScheduleRevision;
		DeferredLocalStages.Reset();
		EvaluateLocalStage(Event, {}, Traits.bReverseOrder);
		return true;
	}
	if (bDispatchingLocalStage)
	{
		// Retain already-drained entries to bound self-triggering signals across the whole dispatch.
		if (DeferredLocalStages.Num() >= 64) { return false; }
		DeferredLocalStages.Add(MoveTemp(Event));
		return true;
	}
	TGuardValue<bool> Dispatch{ bDispatchingLocalStage, true };
	const uint32 Revision{ ScheduleRevision };
	EvaluateLocalStage(Event, {}, Traits.bReverseOrder);
	for (int32 Index{}; Revision == ScheduleRevision && Index < DeferredLocalStages.Num(); ++Index)
	{
		const auto Next{ MoveTemp(DeferredLocalStages[Index]) };
		EvaluateLocalStage(Next, {}, FEquipmentLocalStageTraits::Resolve(Next.StageTag).bReverseOrder);
	}
	DeferredLocalStages.Reset();
	return true;
}

void UEquipmentInstance::EvaluateLocalStage(const FEquipmentLocalEvent& Event, FStructView MutablePayload, bool bReverseOrder)
{
	const bool bPartition{ FEquipmentLocalStageTraits::Resolve(Event.StageTag).Scope == EEquipmentLocalStageScope::ExecutionPartition };
	auto& Schedule{ bPartition ? PartitionSchedule : LocalSchedule };
	if (!Definition || (Schedule.IsEmpty() && (!bGlobalSystemsPinned || MutablePayload.IsValid()))) { return; }
	const uint32 Revision{ ScheduleRevision };
	TArray<FEquipmentLocalSignal> Signals;
	// Validate before another system can inspect or deliver any request.
	const auto ValidateSignals{ [&]()
	{
		Signals.RemoveAll([](const FEquipmentLocalSignal& Signal)
		{
			return !Signal.SignalTag.IsValid() || (Signal.Payload.IsValid()
				&& !UE::Equipment::Local::ValidValue({ Signal.Payload.GetScriptStruct(), Signal.Payload.GetMemory() }));
		});
	} };
	if (!MutablePayload.IsValid() && bGlobalSystemsPinned)
	{
		using FKey = TPair<const UScriptStruct*, FGameplayTag>;
		struct FDefault
		{
			FKey Key;
			int32 Depth;
			bool bOverride;
			int32 Priority;
		};
		TArray<FDefault> Defaults;
		TMap<FKey, int32> Winners;
		TArray<FEquipmentComponentAddress> Targets;
		const auto Collect{ [&](UEquipmentInstance& Node, int32 Depth)
		{
			for (int32 Index{}; Index < Node.Definition->GetNumComponents(); ++Index)
			{
				const auto* System{ Node.GetResolvedGlobalSystem(Index) };
				const auto View{ Node.Definition->GetComponentAt(Index) };
				if (!System || !View.IsValid()) { continue; }
				const int32 First{ Signals.Num() };
				System->ContributeDefaultSignals(View, Index, Event, Signals);
				for (int32 I{ First }; I < Signals.Num(); ++I)
				{
					auto& Signal{ Signals[I] };
					Signal.Target = { Node.InstanceSerialId, Index };
					Targets.Add(Signal.Target);
					auto& D{ Defaults.Add_GetRef({ { System->GetTargetComponentType(), Signal.SignalTag },
						Depth, Depth > 0 && View->bOverridesHostComponent, View->OverridePriority }) };
					if (!D.bOverride) { continue; }
					const auto* Winner{ Winners.Find(D.Key) };
					if (!Winner || D.Priority > Defaults[*Winner].Priority ||
						(D.Priority == Defaults[*Winner].Priority && Depth > Defaults[*Winner].Depth))
					{
						Winners.Add(D.Key, I);
					}
				}
			}
		} };
		if (bPartition) { ForEachTreeNodeCanonical(Collect, true); }
		else { Collect(*this, 0); }
		// Winner indices refer to the original order, so compact only after all comparisons.
		int32 Kept{};
		for (int32 I{}; I < Defaults.Num(); ++I)
		{
			const auto& D{ Defaults[I] };
			const auto* Winner{ Winners.Find(D.Key) };
			if (Winner && (!D.Depth || (D.bOverride && Targets[*Winner] != Targets[I]))) { continue; }
			if (Kept != I) { Signals[Kept] = MoveTemp(Signals[I]); }
			++Kept;
		}
		Signals.SetNum(Kept, EAllowShrinking::No);
		ValidateSignals();
	}
	TArray<FEquipmentLocalArgument, TInlineAllocator<4>> Inputs;
	TArray<TInstancedStruct<FEquipmentLocalReadModel>, TInlineAllocator<4>> Models;
	const double ServerTime{ GetShotTime() };
	for (int32 Position{}; Position < Schedule.Num(); ++Position)
	{
		auto& Entry{ Schedule[bReverseOrder ? Schedule.Num() - Position - 1 : Position] };
		if (Entry.Step.StageTag != Event.StageTag) { continue; }
		Inputs.Reset();
		Models.Reset(Entry.Inputs.Num());
		bool bReady{ true };
		for (const auto Address : Entry.Inputs)
		{
			auto& Arg{ Inputs.AddDefaulted_GetRef() };
			const int32 Index{ Address.ComponentIndex };
			if (Index == INDEX_NONE) { continue; }
			const auto* Source{ Address.NodeSerialId == InstanceSerialId ? this : FindCommittedNodeBySerialId(Address.NodeSerialId) };
			if (!Source) { bReady = false; break; }
			const auto View{ Source->Definition->GetComponentAt(Index) };
			const auto* Config{ View.GetPtr() };
			const auto Replicated{ Source->GetReplicatedStateView(Index) };
			const auto Local{ Source->GetLocalStateView(Index) };
			if (!Config || Config->GetReplicatedStateType() != Replicated.GetScriptStruct()
				|| Config->GetLocalStateType() != Local.GetScriptStruct())
			{
				bReady = false;
				break;
			}
			Arg.Address = Address;
			const auto* Expected{ Config->GetLocalReadModelType() };
			if (!Expected) { continue; }
			const auto* Global{ Source->GetResolvedGlobalSystem(Index) };
			auto& Model{ Models.Add_GetRef(Global
				? Global->PublishLocalReadModel(View, Replicated, Local, ServerTime)
				: Config->PublishLocalReadModel(Replicated, Local, ServerTime)) };
			Arg.ReadModel = FConstStructView{ Model.GetScriptStruct(), Model.GetMemory() };
			if (Expected != Model.GetScriptStruct() || !UE::Equipment::Local::ValidValue(Arg.ReadModel))
			{
				bReady = false;
				break;
			}
		}
		if (bReady)
		{
			FEquipmentLocalCall Call{ Event, Inputs, Signals, Entry.Scratch, MutablePayload };
			Entry.Step.System.Get().Evaluate(Call);
			if (MutablePayload.IsValid())
			{
				if (!UE::Equipment::Local::ValidValue(MutablePayload)) { return; }
				Signals.Reset();
			}
			else { ValidateSignals(); }
		}
	}
	if (MutablePayload.IsValid()) { return; }

	// Integrations may remove the item synchronously. No bound references survive into a callback.
	for (const auto& Signal : Signals)
	{
		if (Revision != ScheduleRevision) { break; }
		auto* Target{ Signal.Target.NodeSerialId == InstanceSerialId ? this : FindCommittedNodeBySerialId(Signal.Target.NodeSerialId) };
		if (!Target || (bPartition ? Target->GetExecutionHostInstance() != this : Target != this)) { continue; }
		if (const auto* System{ Target->GetResolvedGlobalSystem(Signal.Target.ComponentIndex) })
		{
			System->DeliverSignal(*Target, Event, Signal);
		}
		if (Revision != ScheduleRevision) { break; }
		Target->OnLocalSignal.Broadcast(Event, Signal);
	}
}

bool FEquipmentInstanceAccess::AcceptFeedback(UEquipmentInstance& Item, int32 ComponentIndex, FGameplayTag StageTag,
	FGameplayTag SignalTag, const FEquipmentPresentationEventId& EventId)
{
	auto& Recent{ Item.GetExecutionHostInstance()->RecentFeedback };
	const FEquipmentComponentAddress Target{ Item.GetInstanceSerialId(), ComponentIndex };
	if (Recent.ContainsByPredicate([&](const auto& Delivered)
		{
			return Delivered.Target == Target && Delivered.Stage == StageTag
				&& Delivered.Signal == SignalTag && EventId.Matches(Delivered.Id);
		}))
	{
		return false;
	}
	// Remember before delivery, including on a listen server that can reenter the multicast.
	UE::Equipment::AppendRecent<64>(Recent, { EventId, Target, StageTag, SignalTag });
	return true;
}

void UEquipmentManagerComponent::MulticastStageFeedback_Implementation(UEquipmentInstance* Root, int32 Serial,
	int32 ComponentIndex, FGameplayTag StageTag, FGameplayTag SignalTag, FName VariantId, FVector Origin,
	FEquipmentPresentationEventId EventId)
{
	if (!IsValid(Root) || Root->GetParentInstance() || !Root->IsClientReady() || !IsInstanceAttachedToLiveSlot(Root)) { return; }
	auto* Item{ Root->FindCommittedNodeBySerialId(Serial) };
	auto* Source{ Root->FindCommittedNodeBySerialId(EventId.SourceSerial) };
	if (!IsValid(Item) || !Source || Item->GetOwningManager() != this || Source->GetExecutionHostInstance() != Item->GetExecutionHostInstance()
		|| !FEquipmentInstanceAccess::IsPinned(*Item) || !FEquipmentInstanceAccess::IsLocalBound(*Item) || Origin.ContainsNaN() || Serial <= 0 || (FEquipmentLocalStageTraits::Resolve(StageTag).Scope == EEquipmentLocalStageScope::NodeLocal && Item != Source)
		|| (!EventId.EventSequence && !EventId.CorrelatedOperation.IsAttempt()) || !SignalTag.IsValid()
		|| !FEquipmentLocalStageTraits::IsStage(StageTag)
		|| FEquipmentLocalStageTraits::Resolve(StageTag).DeliveryPolicy == EEquipmentStageDeliveryPolicy::SynchronousEvaluation)
	{
		return;
	}
	const auto* System{ Item->GetResolvedGlobalSystem(ComponentIndex) };
	if (!System) { return; }
	if (!FEquipmentInstanceAccess::AcceptFeedback(*Item, ComponentIndex, StageTag, SignalTag, EventId)) { return; }
	const FEquipmentLocalEvent Event{ StageTag, Origin, true, EventId.CorrelatedOperation, true, {}, EventId, VariantId };
	const FEquipmentLocalSignal Signal{ SignalTag, { Serial, ComponentIndex }, {} };
	const uint32 Revision{ FEquipmentInstanceAccess::ScheduleRevision(*Item) };
	System->DeliverSignal(*Item, Event, Signal);
	// Authority already publishes the originating request. Remote listeners also need its confirmation.
	if (IsValid(Item) && !Item->HasAuthority() && Revision == FEquipmentInstanceAccess::ScheduleRevision(*Item))
	{
		Item->OnLocalSignal.Broadcast(Event, Signal);
	}
}
