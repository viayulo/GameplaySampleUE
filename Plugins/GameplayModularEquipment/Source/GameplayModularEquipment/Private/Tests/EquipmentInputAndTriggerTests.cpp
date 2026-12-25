#if WITH_DEV_AUTOMATION_TESTS

#include "Tests/EquipmentTestAccess.h"
#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "EquipmentAttachmentTypes.h"
#include "EquipmentCoreTestTypes.h"
#include "EquipmentDefinition.h"
#include "EquipmentGameplayTags.h"
#include "EquipmentInputAndTriggerTestTypes.h"
#include "EquipmentInputRoutingPolicy.h"
#include "EquipmentInputTypes.h"
#include "EquipmentInstance.h"
#include "EquipmentLoadoutTypes.h"
#include "EquipmentManagerComponent.h"
#include "EquipmentGlobalSystemRegistry.h"
#include "EquipmentSlotTypes.h"
#include "EquipmentTypes.h"
#include "Tests/EquipmentTestManager.h"
#include "GameplayTagContainer.h"
#include "Misc/AutomationTest.h"
#include "Templates/UnrealTemplate.h"
#include "Trigger/EquipmentComponent_TriggerMode.h"
#include "Trigger/EquipmentTriggerScheduler.h"
#include "Trigger/TriggerMode_Instant.h"
#include "Trigger/TriggerMode_Safety.h"
#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"

#if WITH_GAMEPLAY_DEBUGGER
#include "Debug/GameplayDebuggerCategory_Equipment.h"
#endif

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEquipmentModuleRouting, "Equipment.Core.ModuleInputRouting",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEquipmentModuleRouting::RunTest(const FString&)
{
	using namespace EquipmentTags;
	using namespace UE::Equipment::Tests;
	const FGameplayTag TestSlot{ RemoveReason_Dropped };
	const FGameplayTag Point{ RejectReason_InvalidSlot };
	const FGameplayTag TestInput{ RejectReason_NoAvailablePoint };
	auto* Manager{ MakeTestManager({ TestSlot }) };
	Manager->SetWorldTimeOverrideForTest(10.);
	auto* Policy{ NewObject<UEquipmentInputRoutingPolicy>() };
	auto& Rule{ Policy->Rules.AddDefaulted_GetRef() };
	Rule.InputTag = TestInput;
	Rule.Targets.Add({ Point, Action_Reload });
	Rule.bDispatchHeld = true;
	Manager->SetInputRoutingPolicy(Policy);
	auto* Rifle{ NewObject<UEquipmentDefinition>() };
	Rifle->WieldingRule.PreferredWieldingPoint = Point;
	Rifle->WieldingRule.EquipDuration = 0.f;
	Rifle->Components.AddDefaulted_GetRef().InitializeAs<FTestInputComponent_Both>();
	const auto Observe{ [](UEquipmentDefinition* Def)
	{
		auto& Observer{ Def->Components.AddDefaulted_GetRef().InitializeAs<FTestInputObserver_LocalOnly>() };
		Observer.ModuleInputFilter = EEquipmentModuleInputFilter::AlwaysEligible;
	} };
	Observe(Rifle);
	auto* GL{ NewObject<UEquipmentDefinition>() };
	GL->PartRole = EEquipmentPartRole::IndependentSubEquipment;
	GL->Components.AddDefaulted_GetRef().InitializeAs<FTestInputComponent_Both>().InputPriority = 20;
	auto* Optic{ NewObject<UEquipmentDefinition>() };
	Optic->PartRole = EEquipmentPartRole::HostModifier;
	Observe(Optic);
	auto& Mount{ Rifle->AttachmentSlots.AddDefaulted_GetRef() };
	Mount.SlotTag = AttachSlot_Underbarrel;
	Mount.DefaultPart = GL;
	auto& Rail{ Rifle->AttachmentSlots.AddDefaulted_GetRef() };
	Rail.SlotTag = AttachSlot_Optic;
	Rail.DefaultPart = Optic;
	auto* Root{ Manager->AddEquipment({ Rifle, TestSlot, true }) };
	if (!TestNotNull(TEXT("Root"), Root)) return false;
	auto* Child{ Root->FindAttachedPart(AttachSlot_Underbarrel) };
	auto* Sibling{ Root->FindAttachedPart(AttachSlot_Optic) };
	GRecordedInputs.Reset();
	Manager->HandleRawInput(TestInput, EEquipmentInputEvent::Pressed);
	TestTrue(TEXT("Inactive GL cannot consume"), GRecordedInputs.Num() == 3 && GRecordedInputs[0].Instance == Root);
	TestFalse(TEXT("Optic cannot be selected"), Manager->RequestSetActiveModule(Root, AttachSlot_Optic.GetTag()));
	TestTrue(TEXT("Switch"), Manager->RequestSetActiveModule(Root, AttachSlot_Underbarrel.GetTag()));
	TestTrue(TEXT("Switch cancels old press"), Manager->GetActiveInputRoutes().IsEmpty());
	GRecordedInputs.Reset();
	Manager->HandleRawInput(TestInput, EEquipmentInputEvent::Pressed);
	TestTrue(TEXT("Child and two observers"), GRecordedInputs.Num() == 3 && GRecordedInputs[0].Instance == Child);
	GRecordedInputs.Reset();
	TestTrue(TEXT("Detach sibling"), Manager->DetachPartFromEquipment(Root, AttachSlot_Optic));
	TestTrue(TEXT("Cancel detached observer alone"), GRecordedInputs.Num() == 1 && GRecordedInputs[0].Instance == Sibling);
	GRecordedInputs.Reset();
	Manager->HandleRawInput(TestInput, EEquipmentInputEvent::Released);
	TestTrue(TEXT("Remaining latch releases"), GRecordedInputs.Num() == 2 && GRecordedInputs[0].Instance == Child);
	TestTrue(TEXT("Detach GL"), Manager->DetachPartFromEquipment(Root, AttachSlot_Underbarrel));
	TestTrue(TEXT("Root fallback"), Root->GetEffectiveActiveModuleInstance() == Root);
	GRecordedInputs.Reset();
	return true;
}

BEGIN_DEFINE_SPEC(
	FEquipmentInputSpec,
	"Equipment.Core.Input",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ServerContext | EAutomationTestFlags::EngineFilter)

	FGameplayTag SlotRight() const { return EquipmentTags::RemoveReason_Dropped.GetTag(); }
	FGameplayTag SlotLeft() const { return EquipmentTags::RemoveReason_Consumed.GetTag(); }
	FGameplayTag PointRight() const { return EquipmentTags::RejectReason_InvalidSlot.GetTag(); }
	FGameplayTag PointLeft() const { return EquipmentTags::RejectReason_EmptySlot.GetTag(); }

	FGameplayTag InputPrimary() const { return EquipmentTags::RejectReason_NoAvailablePoint.GetTag(); }
	FGameplayTag InputSecondary() const { return EquipmentTags::RejectReason_InvalidPoint.GetTag(); }
	FGameplayTag ActionPrimary() const { return EquipmentTags::RejectReason_RateLimited.GetTag(); }
	FGameplayTag ActionSecondary() const { return EquipmentTags::RejectReason_Blocked.GetTag(); }

	template <typename... TInputComps>
	UEquipmentDefinition* MakeInputDefinition(const FGameplayTag PreferredPoint, const float EquipDuration = 0.0f)
	{
		UEquipmentDefinition* Def = NewObject<UEquipmentDefinition>(GetTransientPackage());
		Def->WieldingRule.bWieldable = true;
		Def->WieldingRule.PreferredWieldingPoint = PreferredPoint;
		Def->WieldingRule.EquipDuration = EquipDuration;
		Def->WieldingRule.UnequipDuration = 0.0f;

		(Def->Components.AddDefaulted_GetRef().InitializeAs<TInputComps>(), ...);
		return Def;
	}

	UEquipmentManagerComponent* CreateTestManager(UEquipmentGlobalSystemRegistry* Registry = nullptr)
	{
		auto* Manager{ UE::Equipment::Tests::MakeTestManager({ SlotRight(), SlotLeft() }, Registry) };
		Manager->SetWorldTimeOverrideForTest(100.0);
		return Manager;
	}

	UEquipmentInputRoutingPolicy* MakePrimaryPolicy(TArray<FEquipmentInputRouteTarget> Targets, bool bDispatchHeld)
	{
		auto* Policy{ NewObject<UEquipmentInputRoutingPolicy>() };
		auto& Rule{ Policy->Rules.AddDefaulted_GetRef() };
		Rule.InputTag = InputPrimary();
		Rule.Targets = MoveTemp(Targets);
		Rule.bDispatchHeld = bDispatchHeld;
		return Policy;
	}
END_DEFINE_SPEC(FEquipmentInputSpec)

void FEquipmentInputSpec::Define()
{
	using namespace UE::Equipment::Tests;
	AfterEach([] { GRecordedInputs.Reset(); });

	Describe("Routing Policy and Latching", [this]()
	{
		It("cancels a held press on replicated replacement and routes the next press to the new occupant", [this]()
		{
			auto* Registry{ MakeTestRegistry() };
			auto* Manager{ CreateTestManager(Registry) };
			auto* Def{ MakeInputDefinition<FTestInputComponent_Both>(PointRight()) };
			auto* First{ Manager->AddEquipment({ Def, SlotRight(), true }) };
			auto* Replacement{ NewObject<UEquipmentInstance>(Manager) };
			Replacement->SetGlobalSystemRegistryOverride(Registry);
			Replacement->InitializeFromDefinition(*Def, SlotRight());
			Manager->SetInputRoutingPolicy(MakePrimaryPolicy({ { PointRight(), ActionPrimary() } }, true));
			Manager->SetSimulatePredictingClientForTest(true);

			GRecordedInputs.Reset();
			Manager->HandleRawInput(InputPrimary(), EEquipmentInputEvent::Pressed);
			Manager->SetReplicatedSlotStateForTest(SlotRight(), { Replacement, EEquipmentSlotActivation::Equipped, PointRight() });
			TestTrue(TEXT("Old latch removed"), Manager->GetActiveInputRoutes().IsEmpty());
			const auto& Batch{ Manager->GetPendingServerInputEventsForTest() };
			if (TestEqual(TEXT("One press and one cancellation queued"), Batch.Num(), 2))
			{
				TestTrue(TEXT("Both events target displaced item"), Batch[0].Instance == First && Batch[1].Instance == First);
				TestEqual(TEXT("Batch ends in cancellation"), Batch[1].Event, EEquipmentInputEvent::Canceled);
			}
			Manager->TickManagerForTest(0.016f);
			Manager->HandleRawInput(InputPrimary(), EEquipmentInputEvent::Released);
			if (TestEqual(TEXT("No held or release event leaks to replacement"), GRecordedInputs.Num(), 2))
			{
				TestTrue(TEXT("Old item receives cancellation"), GRecordedInputs[1].Instance == First);
				TestEqual(TEXT("Old press canceled"), GRecordedInputs[1].Event, EEquipmentInputEvent::Canceled);
			}
			Manager->HandleRawInput(InputPrimary(), EEquipmentInputEvent::Pressed);
			if (TestEqual(TEXT("Next press reaches one consumer"), GRecordedInputs.Num(), 3))
			{
				TestTrue(TEXT("New route targets replacement"), GRecordedInputs.Last().Instance == Replacement);
			}
			Manager->ResetControllerState();
		});

		It("matches rules per occupied points, latches Pressed targets across occupancy changes, and flushes Canceled on leaving Equipped", [this]()
		{
			GRecordedInputs.Reset();
			UEquipmentManagerComponent* Manager = CreateTestManager();

			UEquipmentDefinition* RightDef = MakeInputDefinition<FTestInputComponent_LocalOnly>(PointRight());
			UEquipmentDefinition* LeftDef = MakeInputDefinition<FTestInputComponent_LocalOnly>(PointLeft());

			UEquipmentInstance* RightInst = Manager->AddEquipment({ RightDef, SlotRight(), true });
			UEquipmentInstance* LeftInst = Manager->AddEquipment({ LeftDef, SlotLeft(), false });
			TestNotNull(TEXT("RightInst slotted & equipped"), RightInst);
			TestNotNull(TEXT("LeftInst slotted"), LeftInst);

			// Policy rule 0: Dual-wield (PointLeft occupied) routes InputPrimary -> PointLeft:ActionPrimary
			// Policy rule 1: Fallback (empty query) routes InputPrimary -> PointRight:ActionSecondary
			UEquipmentInputRoutingPolicy* Policy = NewObject<UEquipmentInputRoutingPolicy>(GetTransientPackage());
			{
				FEquipmentInputRouteRule DualRule;
				DualRule.InputTag = InputPrimary();
				DualRule.OccupiedPointsQuery = FGameplayTagQuery::MakeQuery_MatchTag(PointLeft());
				DualRule.Targets.Add({ PointLeft(), ActionPrimary() });
				DualRule.bDispatchHeld = true;
				Policy->Rules.Add(MoveTemp(DualRule));

				FEquipmentInputRouteRule SingleRule;
				SingleRule.InputTag = InputPrimary();
				SingleRule.Targets.Add({ PointRight(), ActionSecondary() });
				SingleRule.bDispatchHeld = false;
				Policy->Rules.Add(MoveTemp(SingleRule));
			}
			Policy->CompileRules();
			Manager->SetInputRoutingPolicy(Policy);

			// Single-wield right only -> matches SingleRule -> latches RightInst:ActionSecondary
			Manager->HandleRawInput(InputPrimary(), EEquipmentInputEvent::Pressed);
			TestEqual(TEXT("Pressed latched RightInst"), GRecordedInputs.Num(), 1);
			if (GRecordedInputs.Num() == 1)
			{
				TestTrue(TEXT("Target is RightInst"), GRecordedInputs[0].Instance == RightInst);
				TestEqual(TEXT("Action is ActionSecondary"), GRecordedInputs[0].ActionTag, ActionSecondary());
			}
			TestEqual(TEXT("ActiveInputRoutes has 1 route"), Manager->GetActiveInputRoutes().Num(), 1);

			// Now equip LeftInst (occupancy changes while InputPrimary is still held!).
			// Released must STILL go to the latched RightInst:ActionSecondary, NOT LeftInst:ActionPrimary.
			Manager->RequestEquipSlot(SlotLeft());
			GRecordedInputs.Reset();
			Manager->HandleRawInput(InputPrimary(), EEquipmentInputEvent::Released);
			TestEqual(TEXT("Released goes to exact latched RightInst"), GRecordedInputs.Num(), 1);
			if (GRecordedInputs.Num() == 1)
			{
				TestTrue(TEXT("Latched RightInst received Released"), GRecordedInputs[0].Instance == RightInst);
				TestEqual(TEXT("Latched ActionSecondary received Released"), GRecordedInputs[0].ActionTag, ActionSecondary());
				TestEqual(TEXT("Event is Released"), GRecordedInputs[0].Event, EEquipmentInputEvent::Released);
			}
			TestEqual(TEXT("ActiveInputRoutes cleared after Release"), Manager->GetActiveInputRoutes().Num(), 0);

			// Now both points are occupied -> cache invalidated -> InputPrimary matches DualRule -> LeftInst:ActionPrimary (with bDispatchHeld=true)
			GRecordedInputs.Reset();
			Manager->HandleRawInput(InputPrimary(), EEquipmentInputEvent::Pressed);
			TestEqual(TEXT("Dual-wield Pressed goes to LeftInst"), GRecordedInputs.Num(), 1);
			if (GRecordedInputs.Num() == 1)
			{
				TestTrue(TEXT("Target is LeftInst"), GRecordedInputs[0].Instance == LeftInst);
				TestEqual(TEXT("Action is ActionPrimary"), GRecordedInputs[0].ActionTag, ActionPrimary());
			}
			TestTrue(TEXT("Tick enabled while route has bDispatchHeld=true"), Manager->IsComponentTickEnabled());

#if WITH_GAMEPLAY_DEBUGGER
			FEquipmentDebugOptions DebugOpts;
			FEquipmentDebugRepData DebugData;
			FGameplayDebuggerCategory_Equipment::BuildEquipmentDebugData(Manager, Manager->GetOwner(), true, DebugOpts, DebugData);
			TestTrue(
				TEXT("Debugger header displays latched route and TickEnabled=true"),
				DebugData.HeaderLines.ContainsByPredicate([](const FString& Line)
				{
					return Line.Contains(TEXT("LatchedRoutes:")) && !Line.Contains(TEXT("LatchedRoutes: {white}None")) && Line.Contains(TEXT("TickEnabled: {green}true"));
				}));
#endif

			// Ticking dispatches Held locally.
			GRecordedInputs.Reset();
			Manager->TickManagerForTest(0.016f);
			TestEqual(TEXT("Tick dispatches Held once"), GRecordedInputs.Num(), 1);
			if (GRecordedInputs.Num() == 1)
			{
				TestEqual(TEXT("Event is Held"), GRecordedInputs[0].Event, EEquipmentInputEvent::Held);
			}

			// Leaving Equipped cancels latched route and disables tick when idle.
			GRecordedInputs.Reset();
			Manager->RequestUnequipSlot(SlotLeft());
			TestEqual(TEXT("Leaving Equipped emits Canceled"), GRecordedInputs.Num(), 1);
			if (GRecordedInputs.Num() == 1)
			{
				TestEqual(TEXT("Event is Canceled"), GRecordedInputs[0].Event, EEquipmentInputEvent::Canceled);
			}
			TestEqual(TEXT("ActiveInputRoutes empty after cancel"), Manager->GetActiveInputRoutes().Num(), 0);
			TestFalse(TEXT("Tick disabled when idle"), Manager->IsComponentTickEnabled());

			// SetTickRequester re-enables and disables conditional tick.
			Manager->SetTickRequester(TEXT("TestTickRequester"), true);
			TestTrue(TEXT("Tick enabled for external requester"), Manager->IsComponentTickEnabled());
			Manager->SetTickRequester(TEXT("TestTickRequester"), false);
			TestFalse(TEXT("Tick disabled when external requester clears"), Manager->IsComponentTickEnabled());
		});
	});

	Describe("Net Policy Batching and Server Validation", [this]()
	{
		It("queues a press before synchronous cancellation and stops dispatching remaining targets", [this]()
		{
			auto* Manager{ CreateTestManager() };
			auto* Def{ MakeInputDefinition<FTestInputComponent_Both>(PointRight()) };
			Def->Components[0].GetMutable<FTestInputComponent_Both>().CancelOnPress = InputPrimary();
			Def->Components.AddDefaulted_GetRef().InitializeAs<FTestInputObserver_LocalOnly>();
			Manager->AddEquipment({ Def, SlotRight(), true });
			Manager->AddEquipment({ MakeInputDefinition<FTestInputComponent_Both>(PointLeft()), SlotLeft(), true });
			Manager->SetInputRoutingPolicy(MakePrimaryPolicy({ { PointRight(), ActionPrimary() }, { PointLeft(), ActionSecondary() } }, true));
			Manager->SetSimulatePredictingClientForTest(true);
			GRecordedInputs.Reset();
			Manager->HandleRawInput(InputPrimary(), EEquipmentInputEvent::Pressed);
			TestTrue(TEXT("Press canceled inside dispatch"), Manager->GetActiveInputRoutes().IsEmpty());
			const auto Batch{ Manager->GetPendingServerInputEventsForTest() };
			Manager->TickManagerForTest(0.016f);
			TestEqual(TEXT("No observer, held or stray second target"), GRecordedInputs.Num(), 2);
			if (TestEqual(TEXT("Exactly one pair queued"), Batch.Num(), 2))
			{
				TestEqual(TEXT("First edge"), Batch[0].Event, EEquipmentInputEvent::Pressed);
				TestEqual(TEXT("Terminal edge"), Batch[1].Event, EEquipmentInputEvent::Canceled);
				Manager->SetSimulatePredictingClientForTest(false);
				Manager->SimulateServerHandleActionInputsForTest(Batch);
				TestTrue(TEXT("No orphan server press"), Manager->ServerLatchedInputs.IsEmpty());
			}
		});

		It("cancels only observers whose press has begun and skips later observers", [this]()
		{
			auto* Manager{ CreateTestManager() };
			auto* Def{ MakeInputDefinition<FTestInputComponent_Both>(PointRight()) };
			Def->Components.AddDefaulted_GetRef().InitializeAs<FTestInputObserver_LocalOnly>().CancelOnPress = InputPrimary();
			Def->Components.AddDefaulted_GetRef().InitializeAs<FTestInputObserver_ServerOnly>();
			Manager->AddEquipment({ Def, SlotRight(), true });
			Manager->SetInputRoutingPolicy(MakePrimaryPolicy({ { PointRight(), ActionPrimary() } }, false));
			GRecordedInputs.Reset();
			Manager->HandleRawInput(InputPrimary(), EEquipmentInputEvent::Pressed);
			Manager->HandleRawInput(InputPrimary(), EEquipmentInputEvent::Released);
			TestTrue(TEXT("Observer detached the route"), Manager->GetActiveInputRoutes().IsEmpty());
			if (TestEqual(TEXT("Consumer and first observer receive one pair each"), GRecordedInputs.Num(), 4))
			{
				TestEqual(TEXT("First observer entered"), GRecordedInputs[1].GlobalSystemName, FName{ TEXT("Observer_LocalOnly") });
				TestEqual(TEXT("Observer pressed first"), GRecordedInputs[1].Event, EEquipmentInputEvent::Pressed);
				TestEqual(TEXT("Same observer canceled"), GRecordedInputs[3].GlobalSystemName, GRecordedInputs[1].GlobalSystemName);
				TestEqual(TEXT("Observer canceled second"), GRecordedInputs[3].Event, EEquipmentInputEvent::Canceled);
			}
		});

		It("stops server observers when a consumer removes its item during press", [this]()
		{
			auto* Manager{ CreateTestManager() };
			auto* Def{ MakeInputDefinition<FTestInputComponent_Both>(PointRight()) };
			Def->Components[0].GetMutable<FTestInputComponent_Both>().bRemoveOnPress = true;
			Def->Components.AddDefaulted_GetRef().InitializeAs<FTestInputObserver_ServerOnly>();
			auto* Item{ Manager->AddEquipment({ Def, SlotRight(), true }) };
			GRecordedInputs.Reset();
			Manager->SimulateServerHandleActionInputsForTest({ { Item, ActionPrimary(), EEquipmentInputEvent::Pressed, InputPrimary() } });
			TestNull(TEXT("Item removed"), Manager->GetSlotInstance(SlotRight()));
			TestTrue(TEXT("Server latch detached"), Manager->ServerLatchedInputs.IsEmpty());
			if (TestEqual(TEXT("Only the consumer ran"), GRecordedInputs.Num(), 2))
			{
				TestFalse(TEXT("No observer after teardown"), GRecordedInputs.Last().bObserved);
				TestEqual(TEXT("Canceled once"), GRecordedInputs.Last().Event, EEquipmentInputEvent::Canceled);
			}
		});

		It("cancels early server presses exactly once on interruption, rollback, point change and removal", [this]()
		{
			auto* Registry{ MakeTestRegistry() };
			auto* Def{ MakeInputDefinition<FTestInputComponent_ServerOnly>(PointRight(), 1.0f) };
			Def->WieldingRule.UnequipDuration = 0.25f;
			const auto CheckExit{ [&](auto Exit)
			{
				auto* Manager{ CreateTestManager(Registry) };
				auto* Item{ Manager->AddEquipment({ Def, SlotRight(), true }) };
				Manager->SetWorldTimeOverrideForTest(100.92);
				GRecordedInputs.Reset();
				Manager->SimulateServerHandleActionInputsForTest({ { Item, ActionPrimary(), EEquipmentInputEvent::Pressed, InputPrimary() } });
				TestEqual(TEXT("Pressed within the tolerance"), Manager->ServerLatchedInputs.Num(), 1);
				Exit(*Manager, Item);
				TestTrue(TEXT("Interrupted route detached"), Manager->ServerLatchedInputs.IsEmpty());
				Manager->SimulateServerHandleActionInputsForTest({ { Item, ActionPrimary(), EEquipmentInputEvent::Released, InputPrimary() } });
				Manager->ResetControllerState();
				if (TestEqual(TEXT("One terminal event despite late release and reset"), GRecordedInputs.Num(), 2))
				{
					TestEqual(TEXT("Original press canceled"), GRecordedInputs.Last().Event, EEquipmentInputEvent::Canceled);
					TestTrue(TEXT("Original consumer"), GRecordedInputs.Last().Instance == Item);
				}
			} };
			CheckExit([this](auto& Manager, auto*) { Manager.RequestUnequipSlot(SlotRight()); });
			CheckExit([this](auto& Manager, auto* Item)
			{
				Manager.SetReplicatedSlotStateForTest(SlotRight(), { Item, EEquipmentSlotActivation::Slotted, {} });
			});
			CheckExit([this](auto& Manager, auto* Item)
			{
				Manager.SetReplicatedSlotStateForTest(SlotRight(), { Item, EEquipmentSlotActivation::Equipping, PointLeft() });
			});
			CheckExit([this](auto& Manager, auto*) { Manager.RemoveEquipment(SlotRight(), EquipmentTags::RemoveReason_Dropped); });
		});

		It("cancels local and server latches on controller loss without forwarding the old batch", [this]()
		{
			UEquipmentManagerComponent* Manager{ CreateTestManager() };
			UEquipmentDefinition* Def{ MakeInputDefinition<FTestInputComponent_Both>(PointRight()) };
			UEquipmentInstance* Inst{ Manager->AddEquipment({ Def, SlotRight(), true }) };
			Manager->SetInputRoutingPolicy(MakePrimaryPolicy({ { PointRight(), ActionPrimary() } }, true));
			Manager->SetSimulatePredictingClientForTest(true);
			GRecordedInputs.Reset();
			Manager->HandleRawInput(InputPrimary(), EEquipmentInputEvent::Pressed);
			Manager->SimulateServerHandleActionInputsForTest({ { Inst, ActionSecondary(), EEquipmentInputEvent::Pressed } });
			TestEqual(TEXT("Both presses received"), GRecordedInputs.Num(), 2);
			TestEqual(TEXT("Local press is pending"), Manager->GetPendingServerInputEventsForTest().Num(), 1);

			GRecordedInputs.Reset();
			Manager->ResetControllerState();
			TestTrue(TEXT("Local routes cleared"), Manager->GetActiveInputRoutes().IsEmpty());
			TestTrue(TEXT("Unsent batch discarded"), Manager->GetPendingServerInputEventsForTest().IsEmpty());
			TestFalse(TEXT("No held or flush tick needed"), Manager->IsComponentTickEnabled());
			TestEqual(TEXT("Each latch canceled once"), GRecordedInputs.Num(), 2);
			for (const FGameplayTag Action : { ActionPrimary(), ActionSecondary() })
			{
				TestTrue(TEXT("Original action receives cancellation"), GRecordedInputs.ContainsByPredicate([Inst, Action](const FRecordedInputAction& Input)
				{
					return Input.Instance.Get() == Inst && Input.ActionTag == Action && Input.Event == EEquipmentInputEvent::Canceled;
				}));
			}
			GRecordedInputs.Reset();
			Manager->TickManagerForTest(0.016f);
			Manager->SimulateServerHandleActionInputsForTest({ { Inst, ActionSecondary(), EEquipmentInputEvent::Released } });
			TestTrue(TEXT("No residual held or server release"), GRecordedInputs.IsEmpty());
		});

		It("retains separate server latches for two bindings of the same action", [this]()
		{
			UEquipmentManagerComponent* Manager{ CreateTestManager() };
			UEquipmentDefinition* Def{ MakeInputDefinition<FTestInputComponent_ServerOnly>(PointRight()) };
			Manager->AddEquipment({ Def, SlotRight(), true });
			UEquipmentInputRoutingPolicy* Policy{ NewObject<UEquipmentInputRoutingPolicy>(GetTransientPackage()) };
			for (const FGameplayTag Input : { InputPrimary(), InputSecondary() })
			{
				FEquipmentInputRouteRule& Rule{ Policy->Rules.AddDefaulted_GetRef() };
				Rule.InputTag = Input;
				Rule.Targets.Add({ PointRight(), ActionPrimary() });
			}
			Manager->SetInputRoutingPolicy(Policy);
			Manager->SetSimulatePredictingClientForTest(true);
			Manager->HandleRawInput(InputPrimary(), EEquipmentInputEvent::Pressed);
			Manager->HandleRawInput(InputSecondary(), EEquipmentInputEvent::Pressed);
			Manager->HandleRawInput(InputSecondary(), EEquipmentInputEvent::Released);
			Manager->HandleRawInput(InputPrimary(), EEquipmentInputEvent::Canceled);
			const TArray<FEquipmentNetInputEvent> Batch{ Manager->GetPendingServerInputEventsForTest() };
			Manager->TickManagerForTest(0.016f);
			Manager->SetSimulatePredictingClientForTest(false);
			if (!TestEqual(TEXT("Both bindings send both edges"), Batch.Num(), 4))
			{
				return;
			}
			GRecordedInputs.Reset();
			Manager->SimulateServerHandleActionInputsForTest({ Batch[0], Batch[1], Batch[2], Batch[2] });
			TestEqual(TEXT("Duplicate release ignored"), GRecordedInputs.Num(), 3);
			TestEqual(TEXT("Primary stays latched"), Manager->ServerLatchedInputs.Num(), 1);
			Manager->SimulateServerHandleActionInputsForTest({ Batch[3] });
			if (TestEqual(TEXT("Both terminal edges delivered"), GRecordedInputs.Num(), 4))
			{
				TestEqual(TEXT("Secondary release"), GRecordedInputs[2].Event, EEquipmentInputEvent::Released);
				TestEqual(TEXT("Primary cancellation"), GRecordedInputs[3].Event, EEquipmentInputEvent::Canceled);
			}
			TestTrue(TEXT("All routes drained"), Manager->ServerLatchedInputs.IsEmpty());
		});

		It("excludes Held from server batch, batches Pressed/Released on predicting client, and validates readiness on server", [this]()
		{
			GRecordedInputs.Reset();
			auto* Registry{ MakeTestRegistry() };

			UEquipmentManagerComponent* Manager = CreateTestManager(Registry);
			UEquipmentDefinition* BothDef = MakeInputDefinition<FTestInputComponent_Both>(PointRight());
			UEquipmentDefinition* ServerOnlyDef = MakeInputDefinition<FTestInputComponent_ServerOnly>(PointLeft());

			UEquipmentInstance* BothInst = Manager->AddEquipment({ BothDef, SlotRight(), true });
			UEquipmentInstance* ServerInst = Manager->AddEquipment({ ServerOnlyDef, SlotLeft(), true });

			Manager->SetInputRoutingPolicy(MakePrimaryPolicy({ { PointRight(), ActionPrimary() }, { PointLeft(), ActionSecondary() } }, true));

			// Simulate predicting client:
			// - BothInst runs Pressed locally AND queuesPressed for server
			// - ServerInst does NOT run locally, queues Pressed for server
			// - Held runs locally for BothInst ONLY, NEVER queued for server
			Manager->SetSimulatePredictingClientForTest(true);
			GRecordedInputs.Reset();
			Manager->HandleRawInput(InputPrimary(), EEquipmentInputEvent::Pressed);
			TestEqual(TEXT("Predicting client only ran Both locally on Pressed"), GRecordedInputs.Num(), 1);
			TestEqual(TEXT("Batch queued 2 Pressed RPC events (Both + ServerOnly)"), Manager->GetPendingServerInputEventsForTest().Num(), 2);

			Manager->TickManagerForTest(0.016f);
			TestEqual(TEXT("Pending batch flushed on tick"), Manager->GetPendingServerInputEventsForTest().Num(), 0);
			TestEqual(TEXT("Held ran locally for Both only, never ServerOnly"), GRecordedInputs.Num(), 2);

			// Held call directly must also never queue to PendingServerInputEvents.
			Manager->HandleRawInput(InputPrimary(), EEquipmentInputEvent::Held);
			TestEqual(TEXT("Held never queued in PendingServerInputEvents"), Manager->GetPendingServerInputEventsForTest().Num(), 0);

			Manager->HandleRawInput(InputPrimary(), EEquipmentInputEvent::Released);
			const TArray<FEquipmentNetInputEvent> ClientBatch = Manager->GetPendingServerInputEventsForTest();
			TestEqual(TEXT("Released queued 2 events"), ClientBatch.Num(), 2);
			Manager->SetSimulatePredictingClientForTest(false);

			// Server receives Pressed then Released batch; Held if injected must be dropped.
			GRecordedInputs.Reset();
			TArray<FEquipmentNetInputEvent> ServerEvents;
			ServerEvents.Add({ BothInst, ActionPrimary(), EEquipmentInputEvent::Pressed });
			ServerEvents.Add({ BothInst, ActionPrimary(), EEquipmentInputEvent::Held });
			ServerEvents.Add({ BothInst, ActionPrimary(), EEquipmentInputEvent::Released });
			Manager->SimulateServerHandleActionInputsForTest(ServerEvents);

			TestEqual(TEXT("Server processed Pressed and Released only (Held dropped)"), GRecordedInputs.Num(), 2);
			if (GRecordedInputs.Num() == 2)
			{
				TestEqual(TEXT("First server event is Pressed"), GRecordedInputs[0].Event, EEquipmentInputEvent::Pressed);
				TestEqual(TEXT("Second server event is Released"), GRecordedInputs[1].Event, EEquipmentInputEvent::Released);
			}

			// Server rejects input for non-ready (Equipping outside ServerEquipReadyTolerance) instance.
			UEquipmentDefinition* SlowDef = MakeInputDefinition<FTestInputComponent_ServerOnly>(PointRight(), 1.0f);
			UEquipmentManagerComponent* SlowMgr = CreateTestManager(Registry);
			UEquipmentInstance* SlowInst = SlowMgr->AddEquipment({ SlowDef, SlotRight(), true });
			GRecordedInputs.Reset();
			SlowMgr->SimulateServerHandleActionInputsForTest({ { SlowInst, ActionPrimary(), EEquipmentInputEvent::Pressed } });
			TestEqual(TEXT("Unready Equipping instance outside tolerance rejected on server"), GRecordedInputs.Num(), 0);

			// Advance time within ServerEquipReadyTolerance (0.1s) -> 0.92s elapsed of 1.0s = 0.08s remaining <= 0.1s!
			SlowMgr->SetWorldTimeOverrideForTest(100.92);
			SlowMgr->SimulateServerHandleActionInputsForTest({ { SlowInst, ActionPrimary(), EEquipmentInputEvent::Pressed } });
			TestEqual(TEXT("Equipping instance inside ServerEquipReadyTolerance accepted"), GRecordedInputs.Num(), 1);
			SlowMgr->CompleteTransitionForTest(SlotRight());
			TestEqual(TEXT("Normal completion preserves the press"), SlowMgr->ServerLatchedInputs.Num(), 1);
			SlowMgr->SimulateServerHandleActionInputsForTest({ { SlowInst, ActionPrimary(), EEquipmentInputEvent::Released } });
			TestEqual(TEXT("Release after completion"), GRecordedInputs.Last().Event, EEquipmentInputEvent::Released);
			TestTrue(TEXT("Normal release drains the latch"), SlowMgr->ServerLatchedInputs.IsEmpty());
		});

		It("selects the same single consumer and notifies all observers identically on host and remote client+server", [this]()
		{
			auto* Registry{ MakeTestRegistry() };
			const auto RunScenario = [&](const TCHAR* Label, UEquipmentDefinition* Def, FName ExpectedConsumer,
				const TArray<FName>& ExpectedObservers, bool bExpectServerRpc)
			{
				PushContext(Label);
				const auto CheckRecipients = [&](const UEquipmentInstance* RemoteItem)
				{
					TArray<FName> Consumers;
					TArray<FName> Observers;
					TArray<FName> Released;
					for (const auto& Record : GRecordedInputs)
					{
						if (RemoteItem && Record.Instance.Get() != RemoteItem) { continue; }
						if (Record.Event == EEquipmentInputEvent::Pressed)
						{
							(Record.bObserved ? Observers : Consumers).Add(Record.GlobalSystemName);
						}
						else if (Record.Event == EEquipmentInputEvent::Released && !Record.bObserved)
						{
							Released.Add(Record.GlobalSystemName);
						}
					}
					if (TestEqual(TEXT("One press consumer"), Consumers.Num(), 1))
					{
						TestEqual(TEXT("Winning consumer"), Consumers[0], ExpectedConsumer);
					}
					if (RemoteItem && TestEqual(TEXT("One release consumer"), Released.Num(), 1))
					{
						TestEqual(TEXT("Release follows press winner"), Released[0], ExpectedConsumer);
					}
					TestEqual(TEXT("Observer count"), Observers.Num(), ExpectedObservers.Num());
					for (FName Expected : ExpectedObservers)
					{
						TestTrue(FString::Printf(TEXT("Notified %s"), *Expected.ToString()), Observers.Contains(Expected));
					}
				};

				for (const bool bRemote : { false, true })
				{
					PushContext(bRemote ? TEXT("Predicting client and server") : TEXT("Listen host"));
					auto* Manager{ CreateTestManager(Registry) };
					auto* Policy{ MakePrimaryPolicy({ { PointRight(), ActionPrimary() } }, true) };
					Policy->CompileRules();
					Manager->SetInputRoutingPolicy(Policy);
					auto* Item{ Manager->AddEquipment({ Def, SlotRight(), true }) };
					if (TestNotNull(TEXT("Equipped input source"), Item))
					{
						if (bRemote) { Manager->SetSimulatePredictingClientForTest(true); }
						GRecordedInputs.Reset();
						Manager->HandleRawInput(InputPrimary(), EEquipmentInputEvent::Pressed);
						const auto Pressed{ Manager->GetPendingServerInputEventsForTest() };
						Manager->TickManagerForTest(0.016f);
						Manager->HandleRawInput(InputPrimary(), EEquipmentInputEvent::Released);
						if (bRemote)
						{
							const auto Released{ Manager->GetPendingServerInputEventsForTest() };
							TestEqual(TEXT("Queue press only when the server participates"), !Pressed.IsEmpty(), bExpectServerRpc);
							Manager->SetSimulatePredictingClientForTest(false);
							if (!Pressed.IsEmpty()) { Manager->SimulateServerHandleActionInputsForTest(Pressed); }
							if (!Released.IsEmpty()) { Manager->SimulateServerHandleActionInputsForTest(Released); }
						}
						CheckRecipients(bRemote ? Item : nullptr);
					}
					PopContext();
				}
				PopContext();
			};

			using FLocal = FTestInputComponent_LocalOnly;
			using FServer = FTestInputComponent_ServerOnly;
			using FObserveLocal = FTestInputObserver_LocalOnly;
			using FObserveServer = FTestInputObserver_ServerOnly;
			RunScenario(TEXT("Local first"), MakeInputDefinition<FLocal, FServer>(PointRight()),
				TEXT("LocalOnly"), {}, false);
			RunScenario(TEXT("Server first"), MakeInputDefinition<FServer, FLocal>(PointRight()),
				TEXT("ServerOnly"), {}, true);
			RunScenario(TEXT("Server observer cannot wake losing consumer"),
				MakeInputDefinition<FLocal, FServer, FObserveServer>(PointRight()),
				TEXT("LocalOnly"), { TEXT("Observer_ServerOnly") }, true);
			RunScenario(TEXT("Both observers survive arbitration"),
				MakeInputDefinition<FObserveLocal, FServer, FLocal, FObserveServer>(PointRight()),
				TEXT("ServerOnly"), { TEXT("Observer_LocalOnly"), TEXT("Observer_ServerOnly") }, true);
		});
	});
}

BEGIN_DEFINE_SPEC(
	FEquipmentTriggerSpec,
	"Equipment.Core.Trigger",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ServerContext | EAutomationTestFlags::EngineFilter)

	FGameplayTag SlotTagA() const { return EquipmentTags::RemoveReason_Dropped.GetTag(); }
	FGameplayTag PointRight() const { return EquipmentTags::RejectReason_InvalidSlot.GetTag(); }

	UEquipmentDefinition* MakeTriggerDefinition()
	{
		UEquipmentDefinition* Def = NewObject<UEquipmentDefinition>(GetTransientPackage());
		Def->WieldingRule.bWieldable = true;
		Def->WieldingRule.PreferredWieldingPoint = PointRight();
		Def->WieldingRule.EquipDuration = 0.0f;
		Def->WieldingRule.UnequipDuration = 0.0f;

		auto& Trigger{ Def->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_TriggerMode>() };
		Trigger.SupportedModes.AddDefaulted_GetRef().InitializeAs<FTriggerMode_Safety>().BlockedEventTag = EquipmentTags::RejectReason_Blocked;
		Trigger.SupportedModes.AddDefaulted_GetRef().InitializeAs<FTriggerMode_Instant>().TriggerEventTag = EquipmentTags::RejectReason_InvalidMode;
		return Def;
	}

END_DEFINE_SPEC(FEquipmentTriggerSpec)

void FEquipmentTriggerSpec::Define()
{
	It("captures a private owner tag snapshot with hierarchical, exact and compound matching", [this]()
	{
		FEquipmentTriggerRuntimeState State;
		const FEquipmentTriggerContext Empty{ State, {}, 1.0 };
		TestTrue(TEXT("Optional tags default to empty"), Empty.GetOwnerTags().IsEmpty());

		const FGameplayTag Child{ EquipmentTags::Stat_TriggerRate };
		const FGameplayTag Parent{ Child.RequestDirectParent() };
		const FGameplayTag Excluded{ EquipmentTags::Action_Reload };
		FGameplayTagQueryExpression Condition;
		Condition.AllExprMatch()
			.AddExpr(FGameplayTagQueryExpression{}.AllTagsMatch().AddTag(Parent))
			.AddExpr(FGameplayTagQueryExpression{}.NoTagsMatch().AddTag(Excluded));
		const auto Query{ FGameplayTagQuery::BuildQuery(Condition) };
		FGameplayTagContainer Source{ Child };
		const FEquipmentTriggerContext Context{ State, {}, 2.0, 2.0f, 4.0f, Source };
		Source.AddTag(Excluded);
		TestFalse(TEXT("Exclusion changes the source query"), Query.Matches(Source));
		Source.RemoveTag(Child);
		const auto& Tags{ Context.GetOwnerTags() };
		TestTrue(TEXT("Child retained"), Tags.HasTagExact(Child));
		TestTrue(TEXT("Parent matches"), Tags.HasTag(Parent));
		TestFalse(TEXT("Parent is implicit"), Tags.HasTagExact(Parent));
		TestTrue(TEXT("Query sees the original snapshot"), Query.Matches(Tags));
		TestEqual(TEXT("Fire multiplier unchanged"), Context.ScaleRPM(300), 600.0f);
		TestEqual(TEXT("Charge multiplier unchanged"), Context.ScaleDuration(1), 0.25f);
	});

	Describe("FEquipmentTriggerScheduler", [this]()
	{
		It("remains drift-free over 100 uneven frames and enforces MaxCatchUp + pause clamping", [this]()
		{
			const double Interval = FEquipmentTriggerScheduler::RpmToInterval(600.0f); // 0.1s per shot
			TestTrue(TEXT("600 RPM == 0.1s interval"), FMath::IsNearlyEqual(Interval, 0.1, 1e-6));

			FEquipmentTriggerRuntimeState State;
			double Now = 10.0;
			FEquipmentTriggerScheduler::ResetAnchor(State, Now);

			int32 TotalShots = 0;
			// Advance 1.95s over uneven deltas (~13ms, ~19ms, ~23ms)
			const double Deltas[] = { 0.013, 0.019, 0.023, 0.017, 0.028 };
			for (int32 Frame = 0; Frame < 100; ++Frame)
			{
				TotalShots += FEquipmentTriggerScheduler::ConsumeShots(State, Now, Interval, /*MaxCatchUp=*/3);
				Now += Deltas[Frame % UE_ARRAY_COUNT(Deltas)];
			}

			// 100 frames cycling {13,19,23,17,28} ms = 20 * 100ms = 2.000s total;
			// Last ConsumeShots was at t = 10.0 + 2.000 - 0.028 = 11.972s -> 20 shots (t=10.0, 10.1, ..., 11.9).
			TestEqual(TEXT("Drift-free total shots over 100 uneven frames"), TotalShots, 20);
			TestTrue(TEXT("NextTriggerTime anchored at 12.0s"), FMath::IsNearlyEqual(State.NextTriggerTime, 12.0, 1e-5));

			// Stall by 5.0 seconds -> capped at MaxCatchUp (3) and pause-clamped to Now + Interval.
			const double AfterStall = 17.0;
			const int32 StallShots = FEquipmentTriggerScheduler::ConsumeShots(State, AfterStall, Interval, /*MaxCatchUp=*/3);
			TestEqual(TEXT("MaxCatchUp caps burst to 3"), StallShots, 3);
			TestTrue(TEXT("Pause clamp sets NextTriggerTime = AfterStall + Interval"), FMath::IsNearlyEqual(State.NextTriggerTime, 17.1, 1e-5));
		});
	});

	Describe("Safety and Instant Modes", [this]()
	{
		It("evaluates Blocking/Fire/Complete events and builds debug info safely", [this]()
		{
			FEquipmentTriggerRuntimeState Runtime;

			FTriggerMode_Safety Safety;
			Safety.BlockedEventTag = EquipmentTags::RejectReason_Blocked.GetTag();
			FEquipmentTriggerContext SafetyCtx(Runtime, FStructView(), 5.0);
			const FEquipmentTriggerEvent SafetyPress = Safety.OnPress(SafetyCtx);
			TestEqual(TEXT("Safety OnPress returns Blocked"), SafetyPress.Type, EEquipmentTriggerEventType::Blocked);
			TestEqual(TEXT("Safety returns BlockedEventTag"), SafetyPress.EventTag, EquipmentTags::RejectReason_Blocked.GetTag());
			TestTrue(TEXT("Safety sets bTriggerHeld"), Runtime.bTriggerHeld);
			TestEqual(TEXT("Safety OnRelease completes and clears hold"), Safety.OnRelease(SafetyCtx).Type, EEquipmentTriggerEventType::Complete);
			TestFalse(TEXT("Safety clears bTriggerHeld on release"), Runtime.bTriggerHeld);

			FTriggerMode_Instant Instant;
			Instant.TriggerEventTag = EquipmentTags::Action_CycleTriggerMode.GetTag();
			FEquipmentTriggerContext InstantCtx(Runtime, FStructView(), 6.0);
			const FEquipmentTriggerEvent InstantPress = Instant.OnPress(InstantCtx);
			TestEqual(TEXT("Instant OnPress fires"), InstantPress.Type, EEquipmentTriggerEventType::Trigger);
			TestEqual(TEXT("Instant requests a single shot"), InstantPress.ShotCount, 1);
			TestTrue(TEXT("Instant bypasses Cadence"), InstantPress.bBypassCadence);
			TestEqual(TEXT("Instant shots incremented"), Runtime.ShotsThisActivation, 1);
			TestEqual(TEXT("Instant OnTriggerResult returns Complete"), Instant.OnTriggerResult(InstantCtx, true).Type, EEquipmentTriggerEventType::Complete);

#if WITH_GAMEPLAY_DEBUGGER
			TestTrue(TEXT("Safety debug info non-empty"), !Safety.GetGameplayDebuggerInfo(Runtime, FConstStructView(), 6.0).IsEmpty());
			TestTrue(TEXT("Instant debug info non-empty"), !Instant.GetGameplayDebuggerInfo(Runtime, FConstStructView(), 6.0).IsEmpty());
#endif
		});
	});

	Describe("Trigger Mode Component and Switching", [this]()
	{
		It("abandons a mode switch if a veto listener removes the source", [this]()
		{
			auto* Manager{ UE::Equipment::Tests::MakeTestManager({ SlotTagA() }) };
			auto* Item{ Manager->AddEquipment({ MakeTriggerDefinition(), SlotTagA(), true }) };
			if (!TestNotNull(TEXT("Slotted item"), Item))
			{
				return;
			}
			const auto Listener{ Manager->OnTriggerModeChanging.AddLambda(
				[this, Manager](UEquipmentInstance&, int32, int32, int32, bool&)
				{
					TestTrue(TEXT("Removed during validation"), Manager->RemoveEquipment(SlotTagA(), EquipmentTags::RemoveReason_Dropped));
				}) };
			Manager->Server_RequestSetTriggerMode_Implementation(1, Item, Item->GetInstanceSerialId(), 0, 1);
			Manager->OnTriggerModeChanging.Remove(Listener);
			TestEqual(TEXT("No write after removal"), Item->GetReplicatedStateView(0).Get<FComponentState_TriggerMode>().ActiveModeIndex, 0);
			TestEqual(TEXT("Acknowledged"), Manager->GetLastAckedRequestId(), uint16{ 1 });
			TestFalse(TEXT("Detached item cannot predict"), Manager->RequestSetTriggerMode(Item, 0, 1));
		});

		It("initializes default mode, switches via Action_CycleTriggerMode, supports veto, preserves NextTriggerTime, and rolls back rejected predictions", [this]()
		{
			auto* Manager{ UE::Equipment::Tests::MakeTestManager({ SlotTagA() }) };
			Manager->SetWorldTimeOverrideForTest(50.0);

			UEquipmentDefinition* Def = MakeTriggerDefinition();
			UEquipmentInstance* Inst = Manager->AddEquipment({ Def, SlotTagA(), true });
			TestNotNull(TEXT("Trigger item equipped"), Inst);
			if (!Inst)
			{
				return;
			}

			TestEqual(TEXT("Default mode initialized to 0 (Safety)"), Manager->GetEffectiveTriggerModeIndex(Inst, 0), 0);

			// Seed runtime cadence anchor + held/buffer state to verify preservation vs reset across switch.
			FComponentLocalState_TriggerMode* LocalState = FEquipmentTestAccess::Local(*Inst, 0).GetPtr<FComponentLocalState_TriggerMode>();
			TestNotNull(TEXT("Trigger local state exists"), LocalState);
			if (LocalState)
			{
				LocalState->Runtime.NextTriggerTime = 55.25;
				LocalState->Runtime.bTriggerHeld = true;
				LocalState->Runtime.BufferedPressTime = 49.9;
				LocalState->Runtime.bReleaseBuffered = true;
				LocalState->Runtime.ShotsThisActivation = 4;
			}

			// Cycle via Pure Tag Input Router (Input -> Action_CycleTriggerMode -> UEquipmentGlobalSystem_TriggerMode).
			UEquipmentInputRoutingPolicy* Policy = NewObject<UEquipmentInputRoutingPolicy>(GetTransientPackage());
			FEquipmentInputRouteRule CycleRule;
			CycleRule.InputTag = EquipmentTags::Action_CycleTriggerMode.GetTag();
			CycleRule.Targets.Add({ PointRight(), EquipmentTags::Action_CycleTriggerMode.GetTag() });
			Policy->Rules.Add(MoveTemp(CycleRule));
			Manager->SetInputRoutingPolicy(Policy);

			Manager->HandleRawInput(EquipmentTags::Action_CycleTriggerMode.GetTag(), EEquipmentInputEvent::Pressed);
			TestEqual(TEXT("Cycled to mode 1 (Instant)"), Manager->GetEffectiveTriggerModeIndex(Inst, 0), 1);

			if (LocalState)
			{
				TestTrue(TEXT("NextTriggerTime preserved across switch"), FMath::IsNearlyEqual(LocalState->Runtime.NextTriggerTime, 55.25, 1e-6));
				TestFalse(TEXT("bTriggerHeld reset across switch"), LocalState->Runtime.bTriggerHeld);
				TestTrue(TEXT("BufferedPressTime cleared"), LocalState->Runtime.BufferedPressTime < 0.0);
				TestFalse(TEXT("bReleaseBuffered cleared"), LocalState->Runtime.bReleaseBuffered);
				TestEqual(TEXT("ShotsThisActivation cleared"), LocalState->Runtime.ShotsThisActivation, 0);
			}

			// Veto blocks switching when OnTriggerModeChanging sets bOutBlock = true.
			bool bBlockSwitch = true;
			const FDelegateHandle VetoHandle = Manager->OnTriggerModeChanging.AddLambda(
				[&bBlockSwitch](UEquipmentInstance&, int32, int32, int32, bool& bOutBlock)
				{
					if (bBlockSwitch)
					{
						bOutBlock = true;
					}
				});

			TestFalse(TEXT("Veto blocks RequestSetTriggerMode"), Manager->RequestSetTriggerMode(Inst, 0, 0));
			TestEqual(TEXT("Mode remained 1 after veto"), Manager->GetEffectiveTriggerModeIndex(Inst, 0), 1);
			Manager->OnTriggerModeChanging.Remove(VetoHandle);

			// Client prediction + rejection rollback back to authoritative mode 1.
			const uint16 ReqId = Manager->SimulatePredictedTriggerModeForTest(Inst, 0, 0);
			TestTrue(TEXT("Predicted trigger mode switch allocated RequestId"), ReqId != 0);
			TestEqual(TEXT("Effective mode is predicted 0"), Manager->GetEffectiveTriggerModeIndex(Inst, 0), 0);

#if WITH_GAMEPLAY_DEBUGGER
			FEquipmentDebugOptions DebugOpts;
			DebugOpts.bShowComponentDetails = true;
			FEquipmentDebugRepData LocalDebugData;
			FGameplayDebuggerCategory_Equipment::BuildEquipmentDebugData(Manager, Manager->GetOwner(), /*bIsServerView=*/false, DebugOpts, LocalDebugData);
			bool bSawPredictedMode = false;
			if (LocalDebugData.Slots.Num() == 1 && LocalDebugData.Slots[0].Components.Num() == 1)
			{
				bSawPredictedMode = LocalDebugData.Slots[0].Components[0].ComponentInfo.Contains(TEXT("<PREDICTED"))
					&& LocalDebugData.Slots[0].Components[0].ComponentInfo.Contains(TEXT("Safety"));
			}
			TestTrue(TEXT("Component debug info displays predicted trigger mode"), bSawPredictedMode);
#endif

			Manager->SimulateServerRejectForTest(ReqId, EquipmentTags::RejectReason_Blocked);
			TestEqual(TEXT("Rejected prediction rolled back to authoritative mode 1"), Manager->GetEffectiveTriggerModeIndex(Inst, 0), 1);
		});
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
