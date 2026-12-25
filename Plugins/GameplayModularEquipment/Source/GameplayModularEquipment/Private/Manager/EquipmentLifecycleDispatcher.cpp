#include "Manager/EquipmentLifecycleDispatcher.h"

#include "EquipmentInstanceAccess.h"
#include "Containers/AllowShrinking.h"
#include "Containers/Array.h"
#include "EquipmentComponent.h"
#include "EquipmentDefinition.h"
#include "EquipmentInstance.h"
#include "EquipmentLog.h"
#include "EquipmentManagerComponent.h"
#include "EquipmentReloadCoordinatorComponent.h"
#include "EquipmentGlobalSystemRegistry.h"
#include "GameFramework/Actor.h"
#include "HAL/IConsoleManager.h"
#include "Logging/StructuredLog.h"
#include "Manager/EquipmentInputRouter.h"
#include "Manager/EquipmentPredictionState.h"
#include "Math/UnrealMathUtility.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "Templates/Tuple.h"
#include "Templates/UnrealTemplate.h"

namespace UE::Equipment::Private
{
	static constexpr int32 MaxDeferredSlots{ 64 };

	static TAutoConsoleVariable<int32> CVarLogTransitions(
		TEXT("Equipment.Debug.LogTransitions"),
		0,
		TEXT("Logs equipment slot lifecycle transitions when non-zero."),
		ECVF_Default);
}

void FEquipmentLifecycleDispatcher::ApplyEffectiveSlotState(const FGameplayTag SlotTag, const EEquipmentTransitionFlags ExtraFlags)
{
	if (!SlotTag.IsValid())
	{
		return;
	}

	if (Lifecycle.Depth() > 0)
	{
		auto& Queue{ Lifecycle.Deferred() };
		constexpr int32 Limit{ UE::Equipment::Private::MaxDeferredSlots };
		if (Queue.Num() >= Limit)
		{
			// Keep final state changes, including teardown, without retaining an unbounded tail.
			if (!Lifecycle.HasSlot(SlotTag))
			{
				return;
			}
			for (int32 Index{ Limit }; Index < Queue.Num(); ++Index)
			{
				if (Queue[Index].Key == SlotTag)
				{
					Queue[Index].Value = ExtraFlags;
					return;
				}
			}
		}
		Queue.Emplace(SlotTag, ExtraFlags);
		return;
	}

	const TGuardValue<int32> Guard{ Lifecycle.Depth(), 1 };
	ApplyEffectiveSlotStateInternal(SlotTag, ExtraFlags);
	DrainDeferredSlots();
}

void FEquipmentLifecycleDispatcher::ResumeDeferredSlots()
{
	if (Lifecycle.Depth() == 0 && !Lifecycle.Deferred().IsEmpty())
	{
		const TGuardValue<int32> Guard{ Lifecycle.Depth(), 1 };
		DrainDeferredSlots();
	}
}

void FEquipmentLifecycleDispatcher::DrainDeferredSlots()
{
	auto& Queue{ Lifecycle.Deferred() };
	int32 Drained{ 0 };
	while (Drained < Queue.Num() && Drained < UE::Equipment::Private::MaxDeferredSlots)
	{
		const auto Next{ Queue[Drained++] };
		ApplyEffectiveSlotStateInternal(Next.Key, Next.Value);
	}
	if (Drained < Queue.Num())
	{
		Queue.RemoveAt(0, Drained, EAllowShrinking::No);
		if (!Lifecycle.LimitReached())
		{
			UE_LOGFMT(LogEquipment, Warning, "Equipment lifecycle limit reached on '{Manager}'. Resuming {Slots} slots next tick.",
				Manager.GetName(), Queue.Num());
		}
		Lifecycle.LimitReached() = true;
		Manager.UpdateComponentTickEnabled();
	}
	else
	{
		Queue.Reset();
		Lifecycle.LimitReached() = false;
	}
}

void FEquipmentLifecycleDispatcher::ApplyEffectiveSlotStateInternal(const FGameplayTag SlotTag, const EEquipmentTransitionFlags ExtraFlags)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(UEquipmentManagerComponent_ApplyEffectiveSlotState);

	FEquipmentSlotStateSnapshot Effective;
	// A removed slot must still run teardown against the empty snapshot.
	(void)Manager.GetEffectiveSlotState(SlotTag, Effective);

	FEquipmentSlotStateSnapshot LastApplied = Lifecycle.Applied().FindRef(SlotTag);
	UEquipmentInstance* PrevInst = LastApplied.Instance.Get();
	UEquipmentInstance* NewInst = Effective.Instance.Get();

	const EEquipmentTransitionFlags PersistentOriginFlags = ExtraFlags & (EEquipmentTransitionFlags::Predicted | EEquipmentTransitionFlags::Rollback);

	// A server press can latch during the readiness tolerance at the end of Equipping.
	// Only an unchanged hold or normal completion at the same point preserves it.
	const bool bCouldHoldInput{ LastApplied.ActivationState == EEquipmentSlotActivation::Equipping
		|| LastApplied.ActivationState == EEquipmentSlotActivation::Equipped };
	const bool bSameHold{ PrevInst == NewInst && LastApplied.ActiveWieldingPoint == Effective.ActiveWieldingPoint
		&& (LastApplied.ActivationState == Effective.ActivationState || Effective.ActivationState == EEquipmentSlotActivation::Equipped) };
	if (PrevInst && bCouldHoldInput && !bSameHold)
	{
		FEquipmentInputRouter{ Manager }.CancelLatchedRoutesForInstance(PrevInst);
	}

	// Step 1: If the instance in this slot changed (or was cleared), tear down the previous instance completely.
	if (PrevInst != NewInst)
	{
		if (PrevInst && !Manager.IsInstanceAttachedToLiveSlot(PrevInst))
		{
			// A removed root will never deliver a selection receipt. Retire its child predictions too.
			FEquipmentManagerAccess::ForgetPredictedModule(Manager, *PrevInst);
			for (const auto& AppliedNode : FEquipmentInstanceAccess::AppliedNodes(*PrevInst))
			{
				FEquipmentPredictionState{ Manager }.ClearPredictedTriggerModesForInstance(AppliedNode.Node.Get());
			}
		}
		if (PrevInst && LastApplied.ActivationState != EEquipmentSlotActivation::Empty)
		{
			const FGameplayTag RemoveReason = Lifecycle.TakeRemoveReason(SlotTag);

			DispatchTeardownHooks(
				*PrevInst,
				SlotTag,
				LastApplied,
				PersistentOriginFlags | EEquipmentTransitionFlags::Synthesized | EEquipmentTransitionFlags::SkipTransition,
				RemoveReason);
		}

		if (PrevInst)
		{
			Lifecycle.StopWatching(*PrevInst);
			Lifecycle.Retained().Remove(SlotTag);
		}

		LastApplied = FEquipmentSlotStateSnapshot();
		LastApplied.Instance = NewInst;
		LastApplied.ActivationState = EEquipmentSlotActivation::Empty;
	}

	if (!NewInst || Effective.ActivationState == EEquipmentSlotActivation::Empty)
	{
		Lifecycle.Applied().Remove(SlotTag);
		Lifecycle.OccupancyChanged();
		return;
	}

	if (const auto* Override{ FEquipmentManagerAccess::RegistryOverride(Manager) })
	{
		NewInst->SetGlobalSystemRegistryOverride(Override);
	}

	// Step 2: Enforce client readiness gate before firing any component hooks.
	if (!NewInst->IsClientReady())
	{
		FEquipmentManagerAccess::WatchReadiness(Manager, *NewInst);
		Lifecycle.Applied().Add(SlotTag, LastApplied);
		return;
	}

	const double Now = Manager.GetServerWorldTimeSeconds();
	const float Elapsed = (Effective.TransitionDuration > 0.0f)
		? FMath::Clamp(static_cast<float>(Now - Effective.TransitionStartTime), 0.0f, Effective.TransitionDuration)
		: 0.0f;

	if (UE::Equipment::Private::CVarLogTransitions.GetValueOnGameThread() != 0)
	{
		UE_LOG(LogEquipment, Log,
			TEXT("EquipmentTransition [%s] %s: %d -> %d (Point=%s, Flags=%u)"),
			(Manager.GetOwner() && Manager.GetOwner()->HasAuthority()) ? TEXT("Auth") : TEXT("Client"),
			*SlotTag.ToString(),
			static_cast<int32>(LastApplied.ActivationState),
			static_cast<int32>(Effective.ActivationState),
			*Effective.ActiveWieldingPoint.ToString(),
			static_cast<uint32>(ExtraFlags));
	}

	EEquipmentSlotActivation CurState = LastApplied.ActivationState;
	const EEquipmentSlotActivation TargetState = Effective.ActivationState;
	const EEquipmentTransitionFlags SynthSkipFlags = PersistentOriginFlags | EEquipmentTransitionFlags::Synthesized | EEquipmentTransitionFlags::SkipTransition;

	if (CurState != EEquipmentSlotActivation::Empty)
	{
		ReconcileTree(*NewInst, SlotTag, LastApplied, SynthSkipFlags);
	}

	if (CurState == EEquipmentSlotActivation::Empty)
	{
		// OnSlotted itself can remove this item and defer teardown to the next tick.
		Lifecycle.Retained().Add(SlotTag, NewInst);
		const bool bDirectJump = (TargetState != EEquipmentSlotActivation::Slotted && TargetState != EEquipmentSlotActivation::Equipping);
		const EEquipmentTransitionFlags SlottedFlags = bDirectJump ? SynthSkipFlags : ExtraFlags;
		DispatchLifecycleHooks(
			*NewInst, SlotTag, FGameplayTag(), SlottedFlags, 0.0f, 0.0f, FGameplayTag(),
			&UEquipmentGlobalSystem::OnSlotted, /*bReverseOrder=*/false);
		CurState = EEquipmentSlotActivation::Slotted;
	}
	FEquipmentInstanceAccess::FlushPending(*NewInst);

	if (CurState == TargetState)
	{
		// Same activation state, but wielding point changed (e.g. rollback from predicted alternate point).
		if (LastApplied.ActiveWieldingPoint != Effective.ActiveWieldingPoint
			&& (TargetState == EEquipmentSlotActivation::Equipping || TargetState == EEquipmentSlotActivation::Equipped))
		{
			DispatchLifecycleHooks(
				*NewInst, SlotTag, LastApplied.ActiveWieldingPoint, SynthSkipFlags, 0.0f, 0.0f, FGameplayTag(),
				&UEquipmentGlobalSystem::OnUnequipBegin, /*bReverseOrder=*/true);
			DispatchLifecycleHooks(
				*NewInst, SlotTag, LastApplied.ActiveWieldingPoint, SynthSkipFlags, 0.0f, 0.0f, FGameplayTag(),
				&UEquipmentGlobalSystem::OnUnequipped, /*bReverseOrder=*/true);
			DispatchLifecycleHooks(
				*NewInst, SlotTag, Effective.ActiveWieldingPoint, SynthSkipFlags, Elapsed, Effective.TransitionDuration, FGameplayTag(),
				&UEquipmentGlobalSystem::OnEquipBegin, /*bReverseOrder=*/false);
			if (TargetState == EEquipmentSlotActivation::Equipped)
			{
				DispatchLifecycleHooks(
					*NewInst, SlotTag, Effective.ActiveWieldingPoint, SynthSkipFlags, 0.0f, 0.0f, FGameplayTag(),
					&UEquipmentGlobalSystem::OnEquipped, /*bReverseOrder=*/false);
			}
		}

		Lifecycle.Applied().Add(SlotTag, Effective);
		Lifecycle.OccupancyChanged();
		return;
	}

	switch (CurState)
	{
		case EEquipmentSlotActivation::Slotted:
			if (TargetState == EEquipmentSlotActivation::Equipping)
			{
				DispatchLifecycleHooks(
					*NewInst, SlotTag, Effective.ActiveWieldingPoint, ExtraFlags, Elapsed, Effective.TransitionDuration, FGameplayTag(),
					&UEquipmentGlobalSystem::OnEquipBegin, /*bReverseOrder=*/false);
			}
			else if (TargetState == EEquipmentSlotActivation::Equipped)
			{
				DispatchLifecycleHooks(
					*NewInst, SlotTag, Effective.ActiveWieldingPoint, SynthSkipFlags, Elapsed, Effective.TransitionDuration, FGameplayTag(),
					&UEquipmentGlobalSystem::OnEquipBegin, /*bReverseOrder=*/false);
				DispatchLifecycleHooks(
					*NewInst, SlotTag, Effective.ActiveWieldingPoint, SynthSkipFlags, 0.0f, 0.0f, FGameplayTag(),
					&UEquipmentGlobalSystem::OnEquipped, /*bReverseOrder=*/false);
			}
			else if (TargetState == EEquipmentSlotActivation::Unequipping)
			{
				DispatchLifecycleHooks(
					*NewInst, SlotTag, Effective.ActiveWieldingPoint, SynthSkipFlags, 0.0f, 0.0f, FGameplayTag(),
					&UEquipmentGlobalSystem::OnEquipBegin, /*bReverseOrder=*/false);
				DispatchLifecycleHooks(
					*NewInst, SlotTag, Effective.ActiveWieldingPoint, SynthSkipFlags | EEquipmentTransitionFlags::Interrupted,
					Elapsed, Effective.TransitionDuration, FGameplayTag(),
					&UEquipmentGlobalSystem::OnUnequipBegin, /*bReverseOrder=*/true);
			}
			break;

		case EEquipmentSlotActivation::Equipping:
			if (TargetState == EEquipmentSlotActivation::Equipped)
			{
				DispatchLifecycleHooks(
					*NewInst, SlotTag, Effective.ActiveWieldingPoint, ExtraFlags, 0.0f, Effective.TransitionDuration, FGameplayTag(),
					&UEquipmentGlobalSystem::OnEquipped, /*bReverseOrder=*/false);
			}
			else if (TargetState == EEquipmentSlotActivation::Unequipping)
			{
				DispatchLifecycleHooks(
					*NewInst, SlotTag, Effective.ActiveWieldingPoint, ExtraFlags | EEquipmentTransitionFlags::Interrupted,
					Elapsed, Effective.TransitionDuration, FGameplayTag(),
					&UEquipmentGlobalSystem::OnUnequipBegin, /*bReverseOrder=*/true);
			}
			else if (TargetState == EEquipmentSlotActivation::Slotted)
			{
				DispatchLifecycleHooks(
					*NewInst, SlotTag, LastApplied.ActiveWieldingPoint, SynthSkipFlags | EEquipmentTransitionFlags::Interrupted,
					0.0f, 0.0f, FGameplayTag(),
					&UEquipmentGlobalSystem::OnUnequipBegin, /*bReverseOrder=*/true);
				DispatchLifecycleHooks(
					*NewInst, SlotTag, LastApplied.ActiveWieldingPoint, SynthSkipFlags, 0.0f, 0.0f, FGameplayTag(),
					&UEquipmentGlobalSystem::OnUnequipped, /*bReverseOrder=*/true);
			}
			break;

		case EEquipmentSlotActivation::Equipped:
			if (TargetState == EEquipmentSlotActivation::Unequipping)
			{
				DispatchLifecycleHooks(
					*NewInst, SlotTag, Effective.ActiveWieldingPoint, ExtraFlags, Elapsed, Effective.TransitionDuration, FGameplayTag(),
					&UEquipmentGlobalSystem::OnUnequipBegin, /*bReverseOrder=*/true);
			}
			else if (TargetState == EEquipmentSlotActivation::Slotted)
			{
				DispatchLifecycleHooks(
					*NewInst, SlotTag, LastApplied.ActiveWieldingPoint, SynthSkipFlags, 0.0f, 0.0f, FGameplayTag(),
					&UEquipmentGlobalSystem::OnUnequipBegin, /*bReverseOrder=*/true);
				DispatchLifecycleHooks(
					*NewInst, SlotTag, LastApplied.ActiveWieldingPoint, SynthSkipFlags, 0.0f, 0.0f, FGameplayTag(),
					&UEquipmentGlobalSystem::OnUnequipped, /*bReverseOrder=*/true);
			}
			else if (TargetState == EEquipmentSlotActivation::Equipping)
			{
				DispatchLifecycleHooks(
					*NewInst, SlotTag, LastApplied.ActiveWieldingPoint, SynthSkipFlags, 0.0f, 0.0f, FGameplayTag(),
					&UEquipmentGlobalSystem::OnUnequipBegin, /*bReverseOrder=*/true);
				DispatchLifecycleHooks(
					*NewInst, SlotTag, LastApplied.ActiveWieldingPoint, SynthSkipFlags, 0.0f, 0.0f, FGameplayTag(),
					&UEquipmentGlobalSystem::OnUnequipped, /*bReverseOrder=*/true);
				DispatchLifecycleHooks(
					*NewInst, SlotTag, Effective.ActiveWieldingPoint, PersistentOriginFlags | EEquipmentTransitionFlags::Synthesized,
					Elapsed, Effective.TransitionDuration, FGameplayTag(),
					&UEquipmentGlobalSystem::OnEquipBegin, /*bReverseOrder=*/false);
			}
			break;

		case EEquipmentSlotActivation::Unequipping:
			if (TargetState == EEquipmentSlotActivation::Slotted)
			{
				DispatchLifecycleHooks(
					*NewInst, SlotTag, LastApplied.ActiveWieldingPoint, ExtraFlags, 0.0f, Effective.TransitionDuration, FGameplayTag(),
					&UEquipmentGlobalSystem::OnUnequipped, /*bReverseOrder=*/true);
			}
			else if (TargetState == EEquipmentSlotActivation::Equipping)
			{
				DispatchLifecycleHooks(
					*NewInst, SlotTag, Effective.ActiveWieldingPoint, ExtraFlags | EEquipmentTransitionFlags::Interrupted,
					Elapsed, Effective.TransitionDuration, FGameplayTag(),
					&UEquipmentGlobalSystem::OnEquipBegin, /*bReverseOrder=*/false);
			}
			else if (TargetState == EEquipmentSlotActivation::Equipped)
			{
				DispatchLifecycleHooks(
					*NewInst, SlotTag, LastApplied.ActiveWieldingPoint, SynthSkipFlags, 0.0f, 0.0f, FGameplayTag(),
					&UEquipmentGlobalSystem::OnUnequipped, /*bReverseOrder=*/true);
				DispatchLifecycleHooks(
					*NewInst, SlotTag, Effective.ActiveWieldingPoint, SynthSkipFlags, 0.0f, 0.0f, FGameplayTag(),
					&UEquipmentGlobalSystem::OnEquipBegin, /*bReverseOrder=*/false);
				DispatchLifecycleHooks(
					*NewInst, SlotTag, Effective.ActiveWieldingPoint, SynthSkipFlags, 0.0f, 0.0f, FGameplayTag(),
					&UEquipmentGlobalSystem::OnEquipped, /*bReverseOrder=*/false);
			}
			break;

		default:
			break;
	}

	Lifecycle.Applied().Add(SlotTag, Effective);
	Lifecycle.OccupancyChanged();
}

void FEquipmentLifecycleDispatcher::DispatchTeardownHooks(
	UEquipmentInstance& Instance,
	const FGameplayTag SlotTag,
	const FEquipmentSlotStateSnapshot& FromState,
	const EEquipmentTransitionFlags Flags,
	const FGameplayTag RemoveReason, const bool bCascadeChildren)
{
	if (!FEquipmentInstanceAccess::IsPinned(Instance) && !Instance.IsClientReady())
	{
		return;
	}

	if (FromState.ActivationState == EEquipmentSlotActivation::Equipped)
	{
		DispatchLifecycleHooks(
			Instance, SlotTag, FromState.ActiveWieldingPoint, Flags, 0.0f, 0.0f, RemoveReason,
			&UEquipmentGlobalSystem::OnUnequipBegin, /*bReverseOrder=*/true, bCascadeChildren);
		DispatchLifecycleHooks(
			Instance, SlotTag, FromState.ActiveWieldingPoint, Flags, 0.0f, 0.0f, RemoveReason,
			&UEquipmentGlobalSystem::OnUnequipped, /*bReverseOrder=*/true, bCascadeChildren);
	}
	else if (FromState.ActivationState == EEquipmentSlotActivation::Equipping)
	{
		DispatchLifecycleHooks(
			Instance, SlotTag, FromState.ActiveWieldingPoint, Flags | EEquipmentTransitionFlags::Interrupted,
			0.0f, 0.0f, RemoveReason,
			&UEquipmentGlobalSystem::OnUnequipBegin, /*bReverseOrder=*/true, bCascadeChildren);
		DispatchLifecycleHooks(
			Instance, SlotTag, FromState.ActiveWieldingPoint, Flags, 0.0f, 0.0f, RemoveReason,
			&UEquipmentGlobalSystem::OnUnequipped, /*bReverseOrder=*/true, bCascadeChildren);
	}
	else if (FromState.ActivationState == EEquipmentSlotActivation::Unequipping)
	{
		DispatchLifecycleHooks(
			Instance, SlotTag, FromState.ActiveWieldingPoint, Flags, 0.0f, 0.0f, RemoveReason,
			&UEquipmentGlobalSystem::OnUnequipped, /*bReverseOrder=*/true, bCascadeChildren);
	}

	if (FromState.ActivationState != EEquipmentSlotActivation::Empty)
	{
		DispatchLifecycleHooks(
			Instance, SlotTag, FGameplayTag(), Flags, 0.0f, 0.0f, RemoveReason,
			&UEquipmentGlobalSystem::OnUnslotted, /*bReverseOrder=*/true, bCascadeChildren);
	}
}

namespace UE::Equipment::Private
{
	static TArray<FEquipmentAppliedNode> SnapshotTree(UEquipmentInstance& Root)
	{
		TArray<FEquipmentAppliedNode> Result;
		Root.ForEachTreeNodeCanonical([&](UEquipmentInstance& Node, int32)
		{
			auto& Entry{ Result.AddDefaulted_GetRef() };
			Entry.Node = &Node;
			Entry.ParentSerialId = Node.GetParentInstance() ? Node.GetParentInstance()->GetInstanceSerialId() : 0;
			Entry.ExecutionHostSerialId = Node.GetExecutionHostInstance()->GetInstanceSerialId();
			Entry.AttachSlotTag = Node.GetAttachedSlotTag();
			FEquipmentInstanceAccess::UpdateChildren(Node);
		});
		return Result;
	}
}

void FEquipmentLifecycleDispatcher::ReconcileTree(UEquipmentInstance& Root, FGameplayTag SlotTag,
	const FEquipmentSlotStateSnapshot& Applied, EEquipmentTransitionFlags Flags)
{
	auto& Current{ FEquipmentInstanceAccess::AppliedNodes(Root) };
	auto Previous{ MoveTemp(Current) };
	Current = UE::Equipment::Private::SnapshotTree(Root);
	TMap<int32, const FEquipmentAppliedNode*> OldBySerial;
	for (int32 I{ Previous.Num() - 1 }; I >= 0; --I)
	{
		auto& Old{ *Previous[I].Node };
		OldBySerial.Add(Old.GetInstanceSerialId(), &Previous[I]);
		if (!Root.FindCommittedNodeBySerialId(Old.GetInstanceSerialId()))
		{
			FEquipmentInputRouter{ Manager }.CancelLatchedRoutesForInstance(&Old);
			FEquipmentPredictionState{ Manager }.ClearPredictedTriggerModesForInstance(&Old);
			DispatchTeardownHooks(Old, SlotTag, Applied, Flags, {}, false);
		}
	}
	for (const auto& Entry : Current)
	{
		auto& Child{ *Entry.Node };
		if (&Child == &Root) { continue; }
		const auto* Old{ OldBySerial.FindRef(Child.GetInstanceSerialId()) };
		if (Old)
		{
			const bool bNewHost{ Old->ExecutionHostSerialId != Entry.ExecutionHostSerialId };
			if (bNewHost)
			{
				FEquipmentInputRouter{ Manager }.CancelLatchedRoutesForInstance(&Child);
				if (auto* Reload{ UEquipmentReloadCoordinatorComponent::Find(&Manager) }) { Reload->InvalidateReloadSource(Child, false); }
				DispatchLifecycleHooks(Child, SlotTag, Applied.ActiveWieldingPoint, Flags, 0, 0, {},
					&UEquipmentGlobalSystem::OnExecutionPartitionChanged, false, false);
				FEquipmentInstanceAccess::ResetScratch(Child);
			}
			if (bNewHost || Old->ParentSerialId != Entry.ParentSerialId || Old->AttachSlotTag != Entry.AttachSlotTag)
			{
				DispatchLifecycleHooks(Child, SlotTag, Applied.ActiveWieldingPoint, Flags, 0, 0, {},
					&UEquipmentGlobalSystem::OnParentAttachmentChanged, false, false);
			}
			continue;
		}
		DispatchLifecycleHooks(Child, SlotTag, {}, Flags, 0, 0, {}, &UEquipmentGlobalSystem::OnSlotted, false, false);
		if (Applied.ActivationState == EEquipmentSlotActivation::Equipped || Applied.ActivationState == EEquipmentSlotActivation::Equipping)
		{
			DispatchLifecycleHooks(Child, SlotTag, Applied.ActiveWieldingPoint, Flags, 0, 0, {}, &UEquipmentGlobalSystem::OnEquipBegin, false, false);
			if (Applied.ActivationState == EEquipmentSlotActivation::Equipped)
			{
				DispatchLifecycleHooks(Child, SlotTag, Applied.ActiveWieldingPoint, Flags, 0, 0, {}, &UEquipmentGlobalSystem::OnEquipped, false, false);
			}
		}
	}
}

void FEquipmentInstanceAccess::BeginSlot(UEquipmentInstance& Item, const UEquipmentDefinition& Definition)
{
	// A hook may change the registry. Freeze the set before the first callback.
	Item.GetCompiledPartitionCache();
	Item.bGlobalSystemsPinned = true;
	Item.BindLocalSystems();
	if (!Item.GetParentInstance()) { Item.LastAppliedTreeNodes = UE::Equipment::Private::SnapshotTree(Item); }
	else { UpdateChildren(Item); }
}

void FEquipmentLifecycleDispatcher::DispatchLifecycleHooks(
	UEquipmentInstance& Instance,
	const FGameplayTag SlotTag,
	const FGameplayTag ActivePoint,
	const EEquipmentTransitionFlags Flags,
	const float Elapsed,
	const float Duration,
	const FGameplayTag RemoveReason,
	void (UEquipmentGlobalSystem::*HookFn)(const FEquipmentGlobalContext&, FConstStructView) const,
	const bool bReverseOrder, const bool bCascadeChildren)
{
	const UEquipmentDefinition* Def = Instance.GetDefinition();
	if (!Def)
	{
		return;
	}

	if (const auto* Override{ FEquipmentManagerAccess::RegistryOverride(Manager) })
	{
		Instance.SetGlobalSystemRegistryOverride(Override);
	}
	Instance.EnsureGlobalSystemsResolved();
	if (HookFn == &UEquipmentGlobalSystem::OnSlotted)
	{
		FEquipmentInstanceAccess::BeginSlot(Instance, *Def);
	}
	const auto Cascade{ [&]()
	{
		if (!bCascadeChildren) { return; }
		const auto Snapshot{ FEquipmentInstanceAccess::SnapshotChildren(Instance) };
		for (auto& Child : Snapshot)
		{
			if (Child)
			{
				DispatchLifecycleHooks(*Child, SlotTag, ActivePoint, Flags, Elapsed, Duration, RemoveReason, HookFn, bReverseOrder);
			}
		}
	} };
	if (bReverseOrder)
	{
		Cascade();
	}

	if (HookFn == &UEquipmentGlobalSystem::OnUnslotted || HookFn == &UEquipmentGlobalSystem::OnUnequipBegin)
	{
		Instance.ResetShotPrediction(HookFn == &UEquipmentGlobalSystem::OnUnslotted);
		if (auto* Reload{ UEquipmentReloadCoordinatorComponent::Find(&Manager) })
		{
			Reload->InvalidateReloadSource(Instance, HookFn == &UEquipmentGlobalSystem::OnUnequipBegin);
		}
	}
	if (HookFn == &UEquipmentGlobalSystem::OnOwnerControllerChanged)
	{
		Instance.ResetShotPrediction();
	}
	if (HookFn == &UEquipmentGlobalSystem::OnUnequipped)
	{
		Instance.NotifyLocalStage(EquipmentTags::Stage_Unequipped);
	}
	if (HookFn == &UEquipmentGlobalSystem::OnUnslotted)
	{
		// Finish teardown before releasing the schedule, even when a signal removed this item.
		Instance.NotifyLocalStage(EquipmentTags::Stage_Unslotted);
		FEquipmentInstanceAccess::ReleaseSchedule(Instance);
	}
	const int32 NumComponents = Def->GetNumComponents();
	const int32 StartIdx = bReverseOrder ? (NumComponents - 1) : 0;
	const int32 EndIdx = bReverseOrder ? -1 : NumComponents;
	const int32 Step = bReverseOrder ? -1 : 1;

	for (int32 Index = StartIdx; Index != EndIdx; Index += Step)
	{
		const UEquipmentGlobalSystem* GlobalSystem = Instance.GetResolvedGlobalSystem(Index);
		if (!GlobalSystem)
		{
			continue;
		}

		FEquipmentGlobalContext Context(Instance, &Manager);
		Context.ComponentIndex = Index;
		Context.SlotTag = SlotTag;
		Context.ActiveWieldingPoint = ActivePoint;
		Context.RemoveReason = RemoveReason;
		Context.BindState();
		Context.Flags = Flags;
		Context.TransitionElapsed = Elapsed;
		Context.TransitionDuration = Duration;

		(GlobalSystem->*HookFn)(Context, Def->GetComponentAt(Index));
	}

	if (HookFn == &UEquipmentGlobalSystem::OnSlotted)
	{
		Instance.NotifyLocalStage(EquipmentTags::Stage_Slotted);
	}
	if (HookFn == &UEquipmentGlobalSystem::OnEquipped)
	{
		Instance.NotifyLocalStage(EquipmentTags::Stage_Equipped);
	}
	if (!bReverseOrder)
	{
		Cascade();
	}
	if (HookFn == &UEquipmentGlobalSystem::OnUnslotted)
	{
		Instance.OnUnslottedNative.Broadcast();
		if (auto* Reload{ UEquipmentReloadCoordinatorComponent::Find(&Manager) }) { Reload->RetireHost(Instance); }
		FEquipmentInstanceAccess::EndSlot(Instance);
	}
}
