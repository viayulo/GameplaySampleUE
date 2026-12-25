#if WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS

#include "Tests/EquipmentAIStateTreeTest.h"
#include "Tests/EquipmentAIStateTreeTestTypes.h"
#include "Tests/EquipmentTestManager.h"
#include "Conditions/EquipmentStateTreeCondition_AimAligned.h"
#include "Conditions/EquipmentStateTreeCondition_ResourceCheck.h"
#include "Conditions/EquipmentStateTreeCondition_SlotReady.h"
#include "Conditions/EquipmentStateTreeCondition_TriggerMode.h"
#include "EquipmentAttachmentTypes.h"
#include "EquipmentDefinition.h"
#include "EquipmentGameplayTags.h"
#include "EquipmentInputRoutingPolicy.h"
#include "EquipmentInputTypes.h"
#include "EquipmentInstance.h"
#include "EquipmentLoadoutTypes.h"
#include "EquipmentManagerComponent.h"
#include "EquipmentSlotTypes.h"
#include "EquipmentTypes.h"
#include "Evaluators/EquipmentStateTreeEvaluator_SlotStatus.h"
#include "Misc/AutomationTest.h"
#include "Tasks/EquipmentStateTreeTask_EquipSlot.h"
#include "Tasks/EquipmentStateTreeTask_FocusTarget.h"
#include "Tasks/EquipmentStateTreeTask_PullTrigger.h"
#include "Tasks/EquipmentStateTreeTask_SetActiveModule.h"
#include "Tasks/EquipmentStateTreeTask_SetTriggerMode.h"
#include "Trigger/EquipmentComponent_TriggerMode.h"
#include "Trigger/TriggerMode_Instant.h"
#include "Trigger/TriggerMode_Safety.h"

namespace UE::Equipment::AI::Tests
{
	using EStatus = EStateTreeRunStatus;
	using EInput = EEquipmentInputEvent;

	struct FRig : FTestWorld
	{
		const FGameplayTag Slot{ EquipmentTags::RemoveReason_Dropped };
		const FGameplayTag Point{ EquipmentTags::RejectReason_InvalidSlot };
		const FGameplayTag Input{ EquipmentTags::RejectReason_NoAvailablePoint };
		const FGameplayTag OtherSlot{ EquipmentTags::RemoveReason_Consumed };
		const FGameplayTag OtherPoint{ EquipmentTags::RejectReason_EmptySlot };
		const FGameplayTag Mount{ EquipmentTags::AttachSlot_Underbarrel };
		APawn* Pawn{ World->SpawnActor<APawn>() };
		UEquipmentManagerComponent* Manager{ NewObject<UEquipmentManagerComponent>(Pawn) };
		UEquipmentInputRoutingPolicy* Policy{ NewObject<UEquipmentInputRoutingPolicy>() };
		UEquipmentDefinition* Rifle{};
		UEquipmentInstance* Root{};
		int32 Pressed{}, Released{}, Canceled{}, ChildPressed{};
		TFunction<void()> OnCancel;

		UEquipmentDefinition* Weapon(FGameplayTag WieldingPoint, bool bChild = false)
		{
			auto* Def{ NewObject<UEquipmentDefinition>() };
			Def->WieldingRule.PreferredWieldingPoint = WieldingPoint;
			Def->WieldingRule.EquipDuration = Def->WieldingRule.UnequipDuration = 0.f;
			auto& Trigger{ Def->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_TriggerMode>() };
			Trigger.SupportedModes.AddDefaulted_GetRef().InitializeAs<FTriggerMode_Instant>();
			Trigger.SupportedModes.AddDefaulted_GetRef().InitializeAs<FTriggerMode_Safety>();
			auto& Mock{ Def->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentAITestInput>() };
			Mock.InputPriority = bChild ? 20 : 10;
			Mock.Amount = bChild ? 1.f : 2.f;
			Mock.OnInput = [this, bChild](EInput Event)
			{
				if (Event == EInput::Pressed) { ++Pressed; ChildPressed += bChild; }
				if (Event == EInput::Released) { ++Released; }
				if (Event == EInput::Canceled)
				{
					++Canceled;
					if (auto Callback{ MoveTemp(OnCancel) }) { Callback(); }
				}
			};
			if (bChild) { Def->PartRole = EEquipmentPartRole::IndependentSubEquipment; }
			return Def;
		}

		FRig()
		{
			Controller->Possess(Pawn);
			Manager->RegisterComponent();
			auto* Systems{ UE::Equipment::Tests::MakeTestRegistry() };
			Systems->RegisterGlobalSystem(GetDefault<UEquipmentAITestSystem>());
			Manager->SetGlobalSystemRegistryOverrideForTest(Systems);
			Manager->SetSlotConfigsForTest({ { Slot, {} }, { OtherSlot, {} } });
			Manager->SetWorldTimeOverrideForTest(10.);
			auto& Rule{ Policy->Rules.AddDefaulted_GetRef() };
			Rule.InputTag = Input;
			Rule.Targets.Add({ Point, EquipmentTags::Action_Reload });
			Manager->SetInputRoutingPolicy(Policy);
			Rifle = Weapon(Point);
			auto& Socket{ Rifle->AttachmentSlots.AddDefaulted_GetRef() };
			Socket.SlotTag = Mount;
			Socket.DefaultPart = Weapon({}, true);
			Root = Manager->AddEquipment({ Rifle, Slot, true });
		}

		~FRig() { Manager->HandleRawInput(Input, EInput::Canceled); }

		auto& AddPull(FTree& Tree) const
		{
			auto& Pull{ Tree.Root.AddTask<FEquipmentStateTreeTask_PullTrigger>().GetInstanceData() };
			Pull.SlotTag = Slot;
			Pull.InputTag = Input;
			Pull.MinBurstDuration = Pull.MaxBurstDuration = 0.5f;
			return Pull;
		}
	};
}

using namespace UE::Equipment::AI::Tests;

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEquipmentAIFilter, "Equipment.AI.FilteredPress",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEquipmentAIFilter::RunTest(const FString&)
{
	FRig Rig;
	if (!TestNotNull(TEXT("Rifle equipped"), Rig.Root)) { return false; }
	auto* Other{ Rig.Manager->AddEquipment({ Rig.Weapon(Rig.OtherPoint), Rig.OtherSlot, true }) };
	FEquipmentInputPressFilter Filter;
	Filter.RequiredRoot = Rig.Root;
	Filter.RequiredConsumer = Other;
	Filter.bRequireSingleTarget = true;
	auto Press{ [&]() { return Rig.Manager->TryBeginInputPress(Rig.Input, Filter); } };
	TestFalse(TEXT("Wrong consumer"), Press() != 0);
	Filter.RequiredConsumer = Rig.Root;
	auto& Targets{ Rig.Policy->Rules[0].Targets };
	Targets.Add({ Rig.OtherPoint, EquipmentTags::Action_Reload });
	TestFalse(TEXT("Multiple consumers"), Press() != 0);
	Targets.Pop();
	Filter.OnBeforeDispatchPress = []() { return false; };
	TestFalse(TEXT("Veto"), Press() != 0);
	Filter.OnBeforeDispatchPress = [&]() { return Rig.Manager->RequestSetActiveModule(Rig.Root, Rig.Mount); };
	TestFalse(TEXT("Changed consumer inside hook"), Press() != 0);
	TestEqual(TEXT("No consumer side effects"), Rig.Pressed, 0);
	Rig.Manager->RequestSetActiveModule(Rig.Root, FGameplayTag{});
	Filter.OnBeforeDispatchPress = [&]() { Rig.Manager->HandleRawInput(Rig.Input, EInput::Pressed); return true; };
	TestFalse(TEXT("Hook route wins"), Press() != 0);
	TestEqual(TEXT("Only nested press"), Rig.Pressed, 1);
	Filter.OnBeforeDispatchPress = {};
	TestFalse(TEXT("Fail if active"), Press() != 0);
	Filter.bFailIfRouteActive = false;
	Rig.OnCancel = [&]() { Rig.Manager->HandleRawInput(Rig.Input, EInput::Pressed); };
	TestFalse(TEXT("Cancellation route wins"), Press() != 0);
	TestEqual(TEXT("No duplicate dispatch"), Rig.Pressed, 2);
	Rig.OnCancel = [&]() { Rig.Manager->RequestSetActiveModule(Rig.Root, Rig.Mount); };
	TestFalse(TEXT("Re-resolve after cancel"), Press() != 0);
	TestEqual(TEXT("No shot from new module"), Rig.ChildPressed, 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEquipmentAITrigger, "Equipment.AI.TriggerOwnership",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEquipmentAITrigger::RunTest(const FString&)
{
	FRig Rig;
	if (!TestNotNull(TEXT("Rifle"), Rig.Root)) { return false; }
	for (const bool bController : { false, true })
	{
		FTree Tree{ *Rig.Pawn, bController };
		Tree.Root.AddEnterCondition<FEquipmentStateTreeCondition_SlotReady>().GetInstanceData().SlotTag = Rig.Slot;
		Tree.Root.AddEnterCondition<FEquipmentStateTreeCondition_TriggerMode>().GetInstanceData().SlotTag = Rig.Slot;
		auto& Pull{ Rig.AddPull(Tree) };
		Pull.Pattern = EEquipmentAITriggerPattern::TapRepeat;
		Pull.TapIntervalSeconds = 0.25f;
		const int32 Before{ Rig.Pressed };
		if (!TestTrue(TEXT("Compile and start"), Tree.Start())) { return false; }
		auto* Bound{ Tree.Runtime<FEquipmentStateTreeTask_PullTriggerInstanceData>() };
		if (!TestNotNull(TEXT("Mutable bound values"), Bound)) { return false; }
		Bound->InputTag = Rig.OtherPoint;
		TestEqual(TEXT("Tap again"), Tree.Tick(0.25f), EStatus::Running);
		TestEqual(TEXT("Complete at boundary"), Tree.Tick(0.25f), EStatus::Succeeded);
		TestEqual(TEXT("No boundary shot"), Rig.Pressed - Before, 2);
		TestTrue(TEXT("No route remains"), Rig.Manager->GetActiveInputRoutes().IsEmpty());
	}
	Rig.Manager->HandleRawInput(Rig.Input, EInput::Pressed);
	{
		FTree Tree{ *Rig.Pawn };
		Rig.AddPull(Tree);
		TestTrue(TEXT("Compile conflict"), Tree.Start());
		TestEqual(TEXT("Refuse existing route"), Tree.Tick(), EStatus::Failed);
	}
	{
		FTree Tree{ *Rig.Pawn };
		Rig.AddPull(Tree).ConflictPolicy = EEquipmentAIInputConflictPolicy::ReplaceExisting;
		TestTrue(TEXT("Compile takeover"), Tree.Start());
		TestEqual(TEXT("Own replacement"), Tree.Tick(), EStatus::Running);
		Rig.Manager->HandleRawInput(Rig.Input, EInput::Pressed);
		Tree.Stop();
		TestTrue(TEXT("Exit preserves the newer press"), Rig.Manager->GetActiveInputRoutes().Contains(Rig.Input));
		Rig.Manager->HandleRawInput(Rig.Input, EInput::Canceled);
	}
	FTree Tree{ *Rig.Pawn };
	Rig.AddPull(Tree);
	TestTrue(TEXT("Start with controller"), Tree.Start());
	TestTrue(TEXT("Hold"), Rig.Manager->GetActiveInputRoutes().Contains(Rig.Input));
	Rig.Controller->UnPossess();
	TestTrue(TEXT("Unpossess immediately cancels"), Rig.Manager->GetActiveInputRoutes().IsEmpty());
	TestEqual(TEXT("Lost possession"), Tree.Tick(), EStatus::Failed);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEquipmentAIEvents, "Equipment.AI.SleepingPawn",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEquipmentAIEvents::RunTest(const FString&)
{
	FRig Rig;
	if (!TestNotNull(TEXT("Rifle"), Rig.Root)) { return false; }
	FTree Tree{ *Rig.Pawn };
	auto& Status{ Tree.Data->AddEvaluator<FEquipmentStateTreeEvaluator_SlotStatus>().GetInstanceData() };
	Status.SlotTag = Rig.Slot;
	Status.ForwardedEventTags.AddTag(Rig.Input);
	Tree.Root.AddTask<FEquipmentAITestWait>();
	Tree.Root.AddTransition(EStateTreeTransitionTrigger::OnEvent, Rig.Input, EStateTreeTransitionType::Succeeded);
	if (!TestTrue(TEXT("Compile"), Tree.Start())) { return false; }
	TestEqual(TEXT("Waiting"), Tree.Tick(), EStatus::Running);
	FEquipmentEvent Event;
	Event.EventTag = Rig.Input;
	Rig.Controller->UnPossess();
	Rig.Root->OnEquipmentEventNative.Broadcast(*Rig.Root, Event);
	TestFalse(TEXT("No queued wake during loss"), Tree.Component->IsComponentTickEnabled());
	Rig.Controller = Rig.World->SpawnActor<AAIController>();
	Rig.Controller->Possess(Rig.Pawn);
	Rig.Manager->RequestSetActiveModule(Rig.Root, Rig.Mount);
	auto* Child{ Rig.Root->FindAttachedPart(Rig.Mount) };
	if (!TestNotNull(TEXT("Underbarrel"), Child)) { return false; }
	Child->OnEquipmentEventNative.Broadcast(*Child, Event);
	TestTrue(TEXT("New controller restores forwarding without ticking"), Tree.Component->IsComponentTickEnabled());
	TestEqual(TEXT("Forwarded tag satisfies transition"), Tree.Tick(), EStatus::Succeeded);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEquipmentAIModules, "Equipment.AI.ModuleSelection",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEquipmentAIModules::RunTest(const FString&)
{
	FRig Rig;
	if (!TestNotNull(TEXT("Rifle"), Rig.Root)) { return false; }
	{
		FTree Select{ *Rig.Pawn };
		auto& Task{ Select.Root.AddTask<FEquipmentStateTreeTask_SetActiveModule>().GetInstanceData() };
		Task.SlotTag = Rig.Slot;
		Task.ModuleSlotPath.Add(Rig.Mount);
		TestTrue(TEXT("Compile module selector"), Select.Start());
		TestEqual(TEXT("Select launcher"), Select.Tick(), EStatus::Succeeded);
	}
	{
		FTree Select{ *Rig.Pawn };
		auto& Task{ Select.Root.AddTask<FEquipmentStateTreeTask_SetTriggerMode>().GetInstanceData() };
		Task.SlotTag = Rig.Slot;
		Task.TargetModeIndex = 1;
		TestTrue(TEXT("Compile mode selector"), Select.Start());
		TestEqual(TEXT("Set launcher mode"), Select.Tick(), EStatus::Succeeded);
	}
	{
		FTree Tree{ *Rig.Pawn };
		Tree.Data->AddEvaluator<FEquipmentStateTreeEvaluator_SlotStatus>().GetInstanceData().SlotTag = Rig.Slot;
		auto& Mode{ Tree.Root.AddEnterCondition<FEquipmentStateTreeCondition_TriggerMode>().GetInstanceData() };
		Mode.SlotTag = Rig.Slot;
		Mode.ExpectedModeIndex = 1;
		auto& Resource{ Tree.Root.AddEnterCondition<FEquipmentStateTreeCondition_ResourceCheck>().GetInstanceData() };
		Resource.SlotTag = Rig.Slot;
		Resource.Mode = EEquipmentAIResourceCheck::BelowOrEqualAmount;
		Rig.AddPull(Tree);
		if (!TestTrue(TEXT("Compile launcher"), Tree.Start())) { return false; }
		auto* Status{ Tree.Runtime<FEquipmentStateTreeEvaluator_SlotStatusInstanceData>() };
		if (!TestNotNull(TEXT("Status"), Status)) { return false; }
		TestTrue(TEXT("Independent source"), Status->GrantingSource == Rig.Root->FindAttachedPart(Rig.Mount));
		TestEqual(TEXT("Launcher ammunition"), Status->CurrentResource, 1.f);
		TestEqual(TEXT("Launcher mode"), Status->ActiveTriggerModeIndex, 1);
		TestEqual(TEXT("Only launcher received press"), Rig.ChildPressed, 1);
		TestFalse(TEXT("No coordinator"), Status->bCanReload);
		Rig.Manager->RequestSetActiveModule(Rig.Root, FGameplayTag{});
		TestEqual(TEXT("Switch aborts old route"), Tree.Tick(), EStatus::Failed);
	}
	FTree Wait{ *Rig.Pawn };
	auto& Explicit{ Wait.Data->AddEvaluator<FEquipmentStateTreeEvaluator_SlotStatus>().GetInstanceData() };
	Explicit.SlotTag = Rig.Slot;
	Explicit.TargetScope = EEquipmentAITargetScope::ExplicitModulePath;
	Explicit.ModuleSlotPath.Add(Rig.Mount);
	Explicit.ForwardedEventTags.AddTag(Rig.Input);
	Wait.Root.AddTask<FEquipmentAITestWait>();
	Wait.Root.AddTransition(EStateTreeTransitionTrigger::OnEvent, Rig.Input, EStateTreeTransitionType::Succeeded);
	if (!TestTrue(TEXT("Observe explicit attachment"), Wait.Start())) { return false; }
	auto* Old{ Rig.Root->FindAttachedPart(Rig.Mount) };
	TestTrue(TEXT("Detach inactive module"), Rig.Manager->DetachPartFromEquipment(Rig.Root, Rig.Mount));
	auto* New{ Rig.Manager->AttachPartToEquipment({ Rig.Root, Rig.Mount, Rig.Weapon({}, true) }) };
	if (!TestNotNull(TEXT("New launcher"), New)) { return false; }
	FEquipmentEvent Event;
	Event.EventTag = Rig.Input;
	Old->OnEquipmentEventNative.Broadcast(*Old, Event);
	TestFalse(TEXT("Old launcher cannot wake tree"), Wait.Component->IsComponentTickEnabled());
	New->OnEquipmentEventNative.Broadcast(*New, Event);
	TestEqual(TEXT("Replacement forwarded before evaluator tick"), Wait.Tick(), EStatus::Succeeded);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEquipmentAIPools, "Equipment.AI.ResourceEdges",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEquipmentAIPools::RunTest(const FString&)
{
	FRig Rig;
	auto& Pool{ Rig.Rifle->Components[Rig.Rifle->FindComponentIndex<FEquipmentAITestInput>()].GetMutable<FEquipmentAITestInput>() };
	Pool.Amount = Pool.Capacity = 0.f;
	for (int32 Scenario{}; Scenario < 3; ++Scenario)
	{
		Pool.bInfinite = Scenario == 1;
		FTree Tree{ *Rig.Pawn };
		auto& Status{ Tree.Data->AddEvaluator<FEquipmentStateTreeEvaluator_SlotStatus>().GetInstanceData() };
		Status.SlotTag = Rig.Slot;
		if (Scenario == 2) { Status.ResourceIdTag = Rig.OtherSlot; }
		auto& Test{ Tree.Root.AddEnterCondition<FEquipmentStateTreeCondition_ResourceCheck>().GetInstanceData() };
		Test.SlotTag = Rig.Slot;
		Test.ResourceIdTag = Status.ResourceIdTag;
		Test.Mode = EEquipmentAIResourceCheck::HasAtLeastRatio;
		Test.bInvert = !Pool.bInfinite;
		Tree.Root.AddTask<FEquipmentAITestWait>();
		if (!TestTrue(TEXT("Compile balance"), Tree.Start())) { return false; }
		auto* Result{ Tree.Runtime<FEquipmentStateTreeEvaluator_SlotStatusInstanceData>() };
		if (!TestNotNull(TEXT("Live evaluator"), Result)) { return false; }
		TestEqual(TEXT("Has pool"), Result->bHasResource, Scenario != 2);
		TestEqual(TEXT("Zero, infinite, missing ratio"), Result->NormalizedResource, Pool.bInfinite ? 1.f : 0.f);
		TestEqual(TEXT("Only finite zero is empty"), Result->bIsEmpty, Scenario == 0);
		TestFalse(TEXT("Reload unavailable"), Result->bCanReload);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEquipmentAIEquip, "Equipment.AI.EquipSlot",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEquipmentAIEquip::RunTest(const FString&)
{
	FRig Rig;
	for (const bool bWrongPoint : { false, true })
	{
		FTree Tree{ *Rig.Pawn };
		auto& Task{ Tree.Root.AddTask<FEquipmentStateTreeTask_EquipSlot>().GetInstanceData() };
		Task.SlotTag = Rig.Slot;
		if (bWrongPoint) { Task.PreferredPoint = Rig.OtherPoint; }
		TestTrue(TEXT("Compile equip"), Tree.Start());
		TestEqual(TEXT("Preflight or already equipped"), Tree.Tick(), bWrongPoint ? EStatus::Failed : EStatus::Succeeded);
	}
	for (const bool bReplace : { false, true })
	{
		Rig.Manager->RequestUnequipSlot(Rig.Slot);
		Rig.Rifle->WieldingRule.AlternateWieldingPoints.AddTag(Rig.OtherPoint);
		FTree Tree{ *Rig.Pawn };
		auto& Task{ Tree.Root.AddTask<FEquipmentStateTreeTask_EquipSlot>().GetInstanceData() };
		Task.SlotTag = Rig.Slot;
		Task.PreferredPoint = Rig.Point;
		TestTrue(TEXT("Start equip"), Tree.Start());
		if (bReplace)
		{
			Rig.Manager->RemoveEquipment(Rig.Slot, EquipmentTags::RemoveReason_Dropped);
			Rig.Manager->AddEquipment({ Rig.Rifle, Rig.Slot, true });
			TestEqual(TEXT("Replacement cannot satisfy equip"), Tree.Tick(), EStatus::Failed);
		}
		else
		{
			Rig.Manager->RequestUnequipSlot(Rig.Slot);
			Rig.Manager->RequestEquipSlot(Rig.Slot, Rig.OtherPoint);
			TestEqual(TEXT("Wrong wielding point waits"), Tree.Tick(), EStatus::Running);
			TestEqual(TEXT("Timeout"), Tree.Tick(6.f), EStatus::Failed);
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEquipmentAIFocus, "Equipment.AI.FocusOwnership",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEquipmentAIFocus::RunTest(const FString&)
{
	FRig Rig;
	auto* Target{ Rig.World->SpawnActor<APawn>() };
	for (const bool bClear : { true, false })
	{
		FTree First{ *Rig.Pawn, true }, Second{ *Rig.Pawn, true };
		First.BindTarget(First.Root.AddTask<FEquipmentStateTreeTask_FocusTarget>(), Target);
		auto& Later{ Second.Root.AddTask<FEquipmentStateTreeTask_FocusTarget>() };
		Later.GetInstanceData().bClearFocusOnExit = bClear;
		Second.BindTarget(Later, Target);
		if (!TestTrue(TEXT("Compile both"), First.Start() && Second.Start())) { return false; }
		First.Stop();
		TestTrue(TEXT("Later focus survives overlapping exit"), Rig.Controller->GetFocusActor() == Target);
		Second.Stop();
		TestEqual(TEXT("Later task owns cleanup"), Rig.Controller->GetFocusActor() == Target, !bClear);
	}
	return true;
}

#endif
