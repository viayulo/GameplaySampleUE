#include "Manager/EquipmentInputRouter.h"

#include "Containers/Array.h"
#include "Containers/Map.h"
#include "EquipmentComponent.h"
#include "EquipmentGlobalSystem.h"
#include "EquipmentDefinition.h"
#include "EquipmentGlobalContext.h"
#include "EquipmentInputRoutingPolicy.h"
#include "EquipmentInstance.h"
#include "EquipmentLog.h"
#include "EquipmentManagerComponent.h"
#include "EquipmentReloadInteraction.h"
#include "EquipmentGlobalSystemRegistry.h"
#include "EquipmentSlotTypes.h"
#include "GameFramework/Actor.h"
#include "HAL/IConsoleManager.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "StructUtils/StructView.h"
#include "Templates/UnrealTemplate.h"

namespace UE::Equipment::Private
{
	static TAutoConsoleVariable<int32> CVarLogInput(
		TEXT("Equipment.Debug.LogInput"),
		0,
		TEXT("Logs equipment input routing when non-zero."),
		ECVF_Default);
}

void FEquipmentInputRouter::Tick()
{
	FlushPendingServerInputEvents();

	// Dispatch Held events locally only for latched routes with bDispatchHeld == true (Held is never sent over network).
	if (!Routing.Routes().IsEmpty())
	{
		TArray<FEquipmentActiveInputRoute> HeldRoutes;
		for (const TPair<FGameplayTag, FEquipmentActiveInputRoute>& Pair : Routing.Routes())
		{
			if (Pair.Value.bDispatchHeld)
			{
				HeldRoutes.Add(Pair.Value);
			}
		}

		for (const FEquipmentActiveInputRoute& Route : HeldRoutes)
		{
			DispatchHeld(Route);
		}
	}
}

void FEquipmentInputRouter::DispatchHeld(const FEquipmentActiveInputRoute& Route)
{
	// A previous target's callback can unbind, replace the press or remove just one item.
	for (const FEquipmentLatchedInputTarget& Target : Route.Targets)
	{
		DispatchInput(Target, EEquipmentInputEvent::Held);
	}
}

void FEquipmentInputRouter::CancelAll()
{
	// Detach both sets before cancellation. A global system can synchronously remove equipment.
	const auto LocalRoutes{ MoveTemp(Routing.Routes()) };
	const auto ServerTargets{ MoveTemp(Routing.ServerLatches()) };
	Routing.Outgoing().Reset();
	const auto CancelTarget{ [this](const FEquipmentLatchedInputTarget& Target, const bool bServer)
	{
		DispatchInput(Target, EEquipmentInputEvent::Canceled, bServer, /*bAllowServerBatchQueue=*/false);
	} };
	for (const auto& Route : LocalRoutes)
	{
		for (const FEquipmentLatchedInputTarget& Target : Route.Value.Targets)
		{
			CancelTarget(Target, false);
		}
	}
	for (const FEquipmentLatchedInputTarget& Target : ServerTargets)
	{
		CancelTarget(Target, true);
	}
}

const FEquipmentInputRouteRule* FEquipmentInputRouter::ResolveRuleCached(const FGameplayTag InputTag)
{
	if (!Manager.GetInputRoutingPolicy() || !InputTag.IsValid())
	{
		return nullptr;
	}

	auto& Cache{ Routing.RouteCache() };
	if (const FEquipmentInputRouteRule* const* CachedPtr = Cache.Find(InputTag))
	{
		return *CachedPtr;
	}

	const FGameplayTagContainer OccupiedPoints = Manager.GetOccupiedWieldingPoints();
	const FEquipmentInputRouteRule* ResolvedRule = Manager.GetInputRoutingPolicy()->ResolveRule(InputTag, OccupiedPoints);
	Cache.Add(InputTag, ResolvedRule);
	return ResolvedRule;
}

UEquipmentInstance* FEquipmentInputRouter::FindInstanceAtWieldingPoint(const FGameplayTag WieldingPointTag) const
{
	if (!WieldingPointTag.IsValid())
	{
		return nullptr;
	}

	for (const FEquipmentSlotConfig& Config : Manager.GetSlotConfigs())
	{
		FEquipmentSlotStateSnapshot Snap;
		if (!Manager.GetEffectiveSlotState(Config.SlotTag, Snap))
		{
			continue;
		}

		UEquipmentInstance* Inst = Snap.Instance.Get();
		if (!Inst || !Inst->IsReadyForUse(0.0f))
		{
			continue;
		}

		if (Snap.ActiveWieldingPoint == WieldingPointTag)
		{
			return Inst;
		}

		if (const UEquipmentDefinition* Def = Inst->GetDefinition())
		{
			if (Def->WieldingRule.AdditionalOccupiedPoints.HasTagExact(WieldingPointTag))
			{
				return Inst;
			}
		}
	}

	return nullptr;
}

uint64 FEquipmentInputRouter::HandleRawInput(const FGameplayTag InputTag, const EEquipmentInputEvent Event)
{
	if (!InputTag.IsValid())
	{
		return 0;
	}

	const AActor* Owner = Manager.GetOwner();
	const bool bPredictingClient = Manager.IsPredictingOwnerClient() || Manager.IsSimulatingPredictingClientForTest();
	const bool bHasAuth = !bPredictingClient && Owner && Owner->HasAuthority();
	if (!bHasAuth && !bPredictingClient)
	{
		return 0;
	}

	TRACE_CPUPROFILER_EVENT_SCOPE(UEquipmentManagerComponent_HandleRawInput);

	if (UE::Equipment::Private::CVarLogInput.GetValueOnGameThread() != 0)
	{
		UE_LOG(LogEquipment, Log,
			TEXT("HandleRawInput [%s] %s Event=%d"),
			bHasAuth ? TEXT("Auth") : TEXT("Client"),
			*InputTag.ToString(),
			static_cast<int32>(Event));
	}

	if (Event == EEquipmentInputEvent::Pressed)
	{
		return DispatchPress(InputTag, nullptr);
	}

	if (Event == EEquipmentInputEvent::Held)
	{
		if (const FEquipmentActiveInputRoute* Route = Routing.Routes().Find(InputTag))
		{
			DispatchHeld(FEquipmentActiveInputRoute{ *Route });
		}
		return 0;
	}

	// Released or Canceled: dispatch to the exact latched targets and clear the route.
	if (FEquipmentActiveInputRoute LatchedRoute; Routing.Routes().RemoveAndCopyValue(InputTag, LatchedRoute))
	{
		for (const FEquipmentLatchedInputTarget& Target : LatchedRoute.Targets)
		{
			DispatchInput(Target, Event);
		}
		Manager.UpdateComponentTickEnabled();
	}
	return 0;
}

bool FEquipmentInputRouter::ResolveRoute(FGameplayTag InputTag, FEquipmentActiveInputRoute& NewRoute)
{
	const FEquipmentInputRouteRule* Rule = ResolveRuleCached(InputTag);
	if (!Rule)
	{
		return false;
	}

	NewRoute = {};
	NewRoute.InputTag = InputTag;
	NewRoute.bDispatchHeld = Rule->bDispatchHeld;

	for (const FEquipmentInputRouteTarget& RouteTarget : Rule->Targets)
	{
		if (!RouteTarget.EquipmentActionTag.IsValid())
		{
			continue;
		}

		if (UEquipmentInstance* TargetInst = FindInstanceAtWieldingPoint(RouteTarget.WieldingPointTag))
		{
			auto Resolved{ ResolvePressTarget(*TargetInst, RouteTarget.EquipmentActionTag, InputTag, false) };
			if (!Resolved.ReloadEntry.IsValid() || !NewRoute.Targets.ContainsByPredicate([&](const auto& Other)
				{ return Other.ReloadEntry == Resolved.ReloadEntry; }))
			{
				NewRoute.Targets.Add(MoveTemp(Resolved));
			}
		}
	}

	if (NewRoute.Targets.ContainsByPredicate([](const auto& Target) { return Target.ReloadEntry.IsValid(); }))
	{
		// A contextual reload press must have exactly one actionable destination.
		NewRoute.Targets.RemoveAll([](const auto& Target) { return !Target.ReloadEntry.IsValid(); });
		if (NewRoute.Targets.Num() > 1) { return false; }
		NewRoute.bDispatchHeld = false;
	}
	return !NewRoute.Targets.IsEmpty();
}

uint64 FEquipmentInputRouter::TryBeginInputPress(FGameplayTag InputTag, const FEquipmentInputPressFilter& Filter)
{
	const AActor* Owner{ Manager.GetOwner() };
	if (!InputTag.IsValid() || !Owner || (!Owner->HasAuthority() && !Manager.IsPredictingOwnerClient()
		&& !Manager.IsSimulatingPredictingClientForTest()))
	{
		return 0;
	}
	return DispatchPress(InputTag, &Filter);
}

uint64 FEquipmentInputRouter::DispatchPress(FGameplayTag InputTag, const FEquipmentInputPressFilter* Filter)
{
	const auto HasReload = [](const FEquipmentLatchedInputTarget& Target) { return Target.ReloadEntry.IsValid(); };
	const auto* Existing{ Routing.Routes().Find(InputTag) };
	if (Existing && Existing->Targets.ContainsByPredicate(HasReload))
	{
		// Repeated raw key-down is not an insertion edge. Never transfer an existing ID.
		return Filter ? 0 : Existing->PressId;
	}
	if (Existing && Filter && Filter->bFailIfRouteActive) { return 0; }
	const uint64 PriorId{ Existing ? Existing->PressId : 0 };
	FEquipmentActiveInputRoute NewRoute;
	const auto ResolveCandidate = [&]()
	{
		if (!ResolveRoute(InputTag, NewRoute)) { return false; }
		if (!Filter) { return true; }
		if ((Filter->bRequireSingleTarget && NewRoute.Targets.Num() != 1)
			|| (Filter->bDisallowContextualReload && NewRoute.Targets.ContainsByPredicate(HasReload)))
		{
			return false;
		}
		return NewRoute.Targets.ContainsByPredicate([Filter](const FEquipmentLatchedInputTarget& Target)
		{
			return (Filter->RequiredRoot.IsExplicitlyNull() || (Filter->RequiredRoot.IsValid() && Target.RootInstance == Filter->RequiredRoot))
				&& (Filter->RequiredConsumer.IsExplicitlyNull() || (Filter->RequiredConsumer.IsValid() && Target.Consumer.Instance == Filter->RequiredConsumer));
		});
	};

	// Raw input retains its original cancel-before-resolve behavior.
	if (PriorId && Filter)
	{
		if (!ResolveCandidate()) { return 0; }
		const auto* Current{ Routing.Routes().Find(InputTag) };
		if (!Current || Current->PressId != PriorId) { return 0; }
	}
	if (FEquipmentActiveInputRoute Previous; PriorId && Routing.Routes().RemoveAndCopyValue(InputTag, Previous))
	{
		for (const auto& Target : Previous.Targets)
		{
			DispatchInput(Target, EEquipmentInputEvent::Canceled);
		}
	}
	// Both cancellation and the optional observer can synchronously start another
	// press, change the routing policy or detach the original consumer.
	const auto StillEligible = [&]()
	{
		return !Routing.Routes().Contains(InputTag) && ResolveCandidate() && !Routing.Routes().Contains(InputTag);
	};
	if (!StillEligible() || (Filter && Filter->OnBeforeDispatchPress && (!Filter->OnBeforeDispatchPress() || !StillEligible())))
	{
		Manager.UpdateComponentTickEnabled();
		return 0;
	}

	// Latch each target immediately before its press. A synchronous cancellation
	// must not send a terminal event to targets that never received Pressed.
	const uint64 PressId{ Routing.NextPressId() };
	NewRoute.PressId = PressId;
	const auto Targets{ MoveTemp(NewRoute.Targets) };
	Routing.Routes().Add(InputTag, MoveTemp(NewRoute));
	for (const FEquipmentLatchedInputTarget& Target : Targets)
	{
		auto* Route{ Routing.Routes().Find(InputTag) };
		if (!Route || Route->PressId != PressId)
		{
			break;
		}
		if (UEquipmentInstance* Inst{ Target.RootInstance.Get() }; Inst && Inst->IsReadyForUse(0.0f))
		{
			Route->Targets.Add_GetRef(Target).Observers.Reset();
			DispatchInput(Target, EEquipmentInputEvent::Pressed);
		}
	}

	Manager.UpdateComponentTickEnabled();
	return PressId;
}

FEquipmentLatchedInputTarget FEquipmentInputRouter::ResolvePressTarget(
	UEquipmentInstance& Instance, const FGameplayTag ActionTag, const FGameplayTag InputTag, const bool bFromServerRpc)
{
	FEquipmentLatchedInputTarget Target;
	Target.RootInstance = &Instance;
	Target.ActionTag = ActionTag;
	Target.InputTag = InputTag;
	Target.TargetId = Routing.NextTargetId();
	const UEquipmentDefinition* Def{ Instance.GetDefinition() };
	if (!Def || !ActionTag.IsValid())
	{
		return Target;
	}
	if (const auto* Override{ FEquipmentManagerAccess::RegistryOverride(Manager) })
	{
		Instance.SetGlobalSystemRegistryOverride(Override);
	}
	Instance.EnsureGlobalSystemsResolved();

	const bool bIsAuthorityContext = !Manager.IsSimulatingPredictingClientForTest() && Manager.GetOwner() && Manager.GetOwner()->HasAuthority();


	auto ShouldRunForPolicy = [bFromServerRpc, bIsAuthorityContext](const EEquipmentInputNetPolicy NetPolicy) -> bool
	{
		if (bFromServerRpc)
		{
			return NetPolicy == EEquipmentInputNetPolicy::ServerOnly || NetPolicy == EEquipmentInputNetPolicy::Both;
		}
		if (bIsAuthorityContext)
		{
			// Single-player / listen-host / AI executes all policies directly on authority.
			return true;
		}
		return NetPolicy == EEquipmentInputNetPolicy::LocalOnly || NetPolicy == EEquipmentInputNetPolicy::Both;
	};

	auto NeedsServerBatchForPolicy = [bFromServerRpc, bIsAuthorityContext](const EEquipmentInputNetPolicy NetPolicy) -> bool
	{
		return !bFromServerRpc
			&& !bIsAuthorityContext
			&& (NetPolicy == EEquipmentInputNetPolicy::ServerOnly || NetPolicy == EEquipmentInputNetPolicy::Both);
	};

	FGameplayTag ActiveWieldingPoint;
	FEquipmentSlotStateSnapshot Snap;
	if (Manager.GetEffectiveSlotState(Instance.GetSlotTag(), Snap))
	{
		ActiveWieldingPoint = Snap.ActiveWieldingPoint;
	}

	const auto* Active{ Instance.GetEffectiveActiveModuleInstance() };
	int32 BestPriority{ MIN_int32 };
	bool bBestActive{};
	int32 BestDepth{ -1 };
	bool bForwardConsumer{};
	Instance.ForEachTreeNodeCanonical([&](UEquipmentInstance& Node, int32 Depth)
	{
		const auto* Config{ Node.GetDefinition() };
		const bool bActive{ Node.GetExecutionHostInstance() == Active };
		for (int32 Index{}; Config && Index < Config->GetNumComponents(); ++Index)
		{
			const auto* GlobalSystem{ Node.GetResolvedGlobalSystem(Index) };
			const auto Data{ Config->GetComponentAt(Index) };
			const auto* Component{ Data.GetPtr() };
			if (!GlobalSystem || !Component
				|| (Component->ModuleInputFilter == EEquipmentModuleInputFilter::OnlyWhenActiveModule && !bActive)
				|| (Component->ModuleInputFilter == EEquipmentModuleInputFilter::OnlyWhenRootModuleActive && Active != &Instance))
			{
				continue;
			}
			FEquipmentGlobalContext Context{ Node, &Manager };
			Context.ComponentIndex = Index;
			Context.SlotTag = Instance.GetSlotTag();
			Context.ActiveWieldingPoint = ActiveWieldingPoint;
			Context.BindState();
			int32 Priority{ Component->InputPriority };
			const auto Role{ GlobalSystem->GetActionInputRole(Context, Data, ActionTag, Priority) };
			const auto Policy{ GlobalSystem->GetInputNetPolicy(Data, ActionTag) };
			if (Role == EEquipmentActionInputRole::Observer)
			{
				Target.bForwardToServer |= NeedsServerBatchForPolicy(Policy);
				if (ShouldRunForPolicy(Policy))
				{
					Target.Observers.Add({ &Node, Index });
				}
			}
			else if (Role == EEquipmentActionInputRole::Consumer && (BestDepth < 0 || Priority > BestPriority
				|| (Priority == BestPriority && (bActive != bBestActive ? bActive : Depth > BestDepth))))
			{
				BestPriority = Priority;
				BestDepth = Depth;
				bBestActive = bActive;
				Target.Consumer = { &Node, Index };
				Target.ReloadEntry = {};
				Target.ReloadInteraction = {};
				if (Data.GetPtr<FEquipmentComponent_ReloadInput>())
				{
					// Routing below uses ReloadEntry.IsValid() to choose the server path.
					(void)UEquipmentGlobalSystem_ReloadInput::Capture(Context, Data, ActionTag, Target.ReloadEntry, Target.ReloadInteraction);
				}
				Target.bDispatchConsumer = ShouldRunForPolicy(Policy);
				bForwardConsumer = NeedsServerBatchForPolicy(Policy);
			}
		}
	});
	Target.bForwardToServer = !Target.ReloadEntry.IsValid() && (Target.bForwardToServer || bForwardConsumer);
	return Target;
}

void FEquipmentInputRouter::DispatchInput(const FEquipmentLatchedInputTarget& Target,
	const EEquipmentInputEvent InputEvent, const bool bFromServerRpc, const bool bAllowServerBatchQueue)
{
	UEquipmentInstance* Instance{ Target.RootInstance.Get() };
	const UEquipmentDefinition* Def{ Instance ? Instance->GetDefinition() : nullptr };
	if (!Def)
	{
		return;
	}

	// Target is a snapshot. Never carry a pointer into either live container across a callback.
	const auto FindLatch{ [&]() -> FEquipmentLatchedInputTarget*
	{
		const auto Matches{ [&Target](const FEquipmentLatchedInputTarget& Entry) { return Entry.TargetId == Target.TargetId; } };
		if (bFromServerRpc)
		{
			return Routing.ServerLatches().FindByPredicate(Matches);
		}
		auto* Route{ Routing.Routes().Find(Target.InputTag) };
		return Route ? Route->Targets.FindByPredicate(Matches) : nullptr;
	} };
	if (InputEvent == EEquipmentInputEvent::Held && !FindLatch())
	{
		return;
	}

	// Queue the press before any consumer or observer can synchronously cancel it.
	if (bAllowServerBatchQueue && Target.bForwardToServer && InputEvent != EEquipmentInputEvent::Held)
	{
		auto& NetEvent{ Routing.Outgoing().AddDefaulted_GetRef() };
		NetEvent.Instance = Instance;
		NetEvent.ActionTag = Target.ActionTag;
		NetEvent.Event = InputEvent;
		NetEvent.InputTag = Target.InputTag;
	}

	FEquipmentSlotStateSnapshot Snap;
	// A latched release can outlive the slot. Use the empty snapshot in that case.
	(void)Manager.GetEffectiveSlotState(Instance->GetSlotTag(), Snap);
	const auto Deliver{ [&](const FEquipmentInputRecipient& Recipient, bool bObserver)
	{
		auto* Node{ Recipient.Instance.Get() };
		const int32 Index{ Recipient.ComponentIndex };
		const auto* GlobalSystem{ Node ? Node->GetResolvedGlobalSystem(Index) : nullptr };
		if (!GlobalSystem || !Node->GetDefinition())
		{
			return;
		}
		if (InputEvent == EEquipmentInputEvent::Pressed || InputEvent == EEquipmentInputEvent::Held)
		{
			auto* Live{ FindLatch() };
			if (!Live || !Manager.IsInstanceAttachedToLiveSlot(Node))
			{
				return;
			}
			if (bObserver && InputEvent == EEquipmentInputEvent::Pressed)
			{
				Live->Observers.Add(Recipient);
			}
		}
		FEquipmentGlobalContext Context{ *Node, &Manager };
		Context.ComponentIndex = Index;
		Context.SlotTag = Instance->GetSlotTag();
		Context.ActiveWieldingPoint = Snap.ActiveWieldingPoint;
		Context.BindState();
		const auto Data{ Node->GetDefinition()->GetComponentAt(Index) };
		if (bObserver)
		{
			GlobalSystem->OnActionObserved(Context, Data, Target.ActionTag, InputEvent);
		}
		else
		{
			Context.CapturedReloadEntry = Target.ReloadEntry;
			Context.CapturedReloadInteraction = Target.ReloadInteraction;
			GlobalSystem->OnActionInput(Context, Data, Target.ActionTag, InputEvent);
		}
	} };
	if (Target.bDispatchConsumer)
	{
		Deliver(Target.Consumer, false);
	}
	for (const auto& Observer : Target.Observers)
	{
		Deliver(Observer, true);
	}
}

void FEquipmentInputRouter::FlushPendingServerInputEvents()
{
	if (Routing.Outgoing().IsEmpty())
	{
		return;
	}

	const bool bPredictingClient = Manager.IsPredictingOwnerClient() || Manager.IsSimulatingPredictingClientForTest();
	if (!bPredictingClient)
	{
		Routing.Outgoing().Reset();
		return;
	}

	TArray<FEquipmentNetInputEvent> Batch = MoveTemp(Routing.Outgoing());
	Routing.Outgoing().Reset();

	if (Manager.IsPredictingOwnerClient())
	{
		Routing.SendBatch(Batch);
	}
}

void FEquipmentInputRouter::HandleServerBatch(const TArray<FEquipmentNetInputEvent>& Events)
{
	const double Now = Manager.GetServerWorldTimeSeconds();
	for (const FEquipmentNetInputEvent& Ev : Events)
	{
		// Held is never replicated over RPC.
		if (Ev.Event == EEquipmentInputEvent::Held || !Ev.ActionTag.IsValid())
		{
			continue;
		}

		UEquipmentInstance* Inst = Ev.Instance.Get();
		if (!Inst || Inst->GetOuter() != &Manager || !Manager.GetSlotList().FindEntryByInstance(Inst))
		{
			continue;
		}

		const auto MatchesRoute{ [Inst, &Ev](const FEquipmentLatchedInputTarget& Entry)
		{
			return Entry.RootInstance.Get() == Inst && Entry.ActionTag == Ev.ActionTag && Entry.InputTag == Ev.InputTag;
		} };
		if (Ev.Event == EEquipmentInputEvent::Pressed)
		{
			if (!Inst->IsReadyForUse(Manager.GetServerEquipReadyTolerance()))
			{
				continue;
			}

			if (!Routing.AcceptAt(Now))
			{
				continue;
			}

			const auto Target{ ResolvePressTarget(*Inst, Ev.ActionTag, Ev.InputTag, true) };
			auto* Existing{ Routing.ServerLatches().FindByPredicate(MatchesRoute) };
			auto& Latch{ Existing ? *Existing : Routing.ServerLatches().AddDefaulted_GetRef() };
			Latch = Target;
			Latch.Observers.Reset();
			DispatchInput(Target, Ev.Event, /*bFromServerRpc=*/true);
		}
		else if (Ev.Event == EEquipmentInputEvent::Released || Ev.Event == EEquipmentInputEvent::Canceled)
		{
			const int32 Index{ Routing.ServerLatches().IndexOfByPredicate(MatchesRoute) };
			if (Index != INDEX_NONE)
			{
				const auto Target{ Routing.ServerLatches()[Index] };
				Routing.ServerLatches().RemoveAtSwap(Index);
				DispatchInput(Target, Ev.Event, /*bFromServerRpc=*/true);
			}
		}
	}
}

void FEquipmentInputRouter::CancelLatchedRoutesForInstance(UEquipmentInstance* Instance)
{
	if (!Instance)
	{
		return;
	}

	const auto Extract{ [Instance](FEquipmentLatchedInputTarget& Target, TArray<FEquipmentLatchedInputTarget>& Canceled)
	{
		if (Target.RootInstance.Get() == Instance || Target.Consumer.Instance.Get() == Instance)
		{
			Canceled.Add(Target);
			return true;
		}
		auto Partial{ Target };
		Partial.bDispatchConsumer = false;
		Partial.bForwardToServer = false;
		Partial.Observers.RemoveAll([Instance](const auto& R) { return R.Instance.Get() != Instance; });
		if (!Partial.Observers.IsEmpty())
		{
			Target.Observers.RemoveAll([Instance](const auto& R) { return R.Instance.Get() == Instance; });
			Canceled.Add(MoveTemp(Partial));
		}
		return false;
	} };

	TArray<FEquipmentLatchedInputTarget> CanceledLocalTargets;
	TArray<FGameplayTag> EmptyRouteKeys;

	for (TPair<FGameplayTag, FEquipmentActiveInputRoute>& Pair : Routing.Routes())
	{
		for (int32 Idx = Pair.Value.Targets.Num() - 1; Idx >= 0; --Idx)
		{
			if (Extract(Pair.Value.Targets[Idx], CanceledLocalTargets))
			{
				Pair.Value.Targets.RemoveAt(Idx);
			}
		}

		if (Pair.Value.Targets.IsEmpty())
		{
			EmptyRouteKeys.Add(Pair.Key);
		}
	}

	for (const FGameplayTag& Key : EmptyRouteKeys)
	{
		Routing.Routes().Remove(Key);
	}

	TArray<FEquipmentLatchedInputTarget> CanceledServerTargets;
	for (int32 Idx = Routing.ServerLatches().Num() - 1; Idx >= 0; --Idx)
	{
		if (Extract(Routing.ServerLatches()[Idx], CanceledServerTargets))
		{
			Routing.ServerLatches().RemoveAtSwap(Idx);
		}
	}

	// Detach both sets first. A cancellation callback may remove equipment or reset the controller.
	for (const FEquipmentLatchedInputTarget& Target : CanceledLocalTargets)
	{
		DispatchInput(Target, EEquipmentInputEvent::Canceled);
	}
	for (const FEquipmentLatchedInputTarget& Target : CanceledServerTargets)
	{
		DispatchInput(Target, EEquipmentInputEvent::Canceled, /*bFromServerRpc=*/true);
	}
}
