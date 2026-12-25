#if WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS

#include "Tests/EquipmentAIStateTreeTest.h"
#include "Tests/EquipmentTestManager.h"
#include "Components/EquipmentComponent_AbilitySet.h"
#include "Components/SceneComponent.h"
#include "GameFramework/Actor.h"
#include "Components/EquipmentComponent_Resource.h"
#include "Conditions/EquipmentStateTreeCondition_AimAligned.h"
#include "EquipmentAIIntegrationTestTypes.h"
#include "EquipmentAttachmentTypes.h"
#include "EquipmentDefinition.h"
#include "EquipmentGameplayTags.h"
#include "EquipmentInputRoutingPolicy.h"
#include "EquipmentInstance.h"
#include "EquipmentLoadoutTypes.h"
#include "EquipmentManagerComponent.h"
#include "EquipmentNetworkTestTypes.h"
#include "EquipmentReloadCoordinatorComponent.h"
#include "EquipmentReloadEvents.h"
#include "EquipmentReloadHistory.h"
#include "EquipmentReloadInteraction.h"
#include "EquipmentReloadTypes.h"
#include "EquipmentResourceTypes.h"
#include "EquipmentShot.h"
#include "EquipmentSlotTypes.h"
#include "EquipmentTypes.h"
#include "GlobalSystems/EquipmentGlobalSystem_Spread.h"
#include "Misc/AutomationTest.h"
#include "Tasks/EquipmentStateTreeTask_FocusTarget.h"
#include "Tasks/EquipmentStateTreeTask_PullTrigger.h"
#include "Tasks/EquipmentStateTreeTask_Reload.h"
#include "Trigger/EquipmentComponent_TriggerMode.h"
#include "Trigger/TriggerMode_Auto.h"
#include "Trigger/TriggerMode_ChargeAndWaitForRelease.h"
#include "Trigger/TriggerMode_SemiAuto.h"

namespace EquipmentAIIntegration
{
	using namespace UE::Equipment::AI::Tests;
	using EStatus = EStateTreeRunStatus;
	using EMode = EEquipmentReloadStageCompletionMode;
	using EDispatch = EEquipmentAIReloadDispatchMode;
	using EPattern = EEquipmentAITriggerPattern;

	struct FWeapon : FTestWorld
	{
		AEquipmentNetworkTestPawn* Pawn{ World->SpawnActor<AEquipmentNetworkTestPawn>() };
		UEquipmentManagerComponent* Manager{ Pawn->Manager };
		UEquipmentReloadCoordinatorComponent* Reload{ Pawn->FindComponentByClass<UEquipmentReloadCoordinatorComponent>() };
		UEquipmentDefinition* Def{ NewObject<UEquipmentDefinition>() };
		UEquipmentInstance* Item{};
		UEquipmentInputRoutingPolicy* Policy{ NewObject<UEquipmentInputRoutingPolicy>() };
		const FGameplayTag Slot{ EquipmentNetworkTests::Slot };
		const FGameplayTag Magazine{ EquipmentNetworkTests::Magazine };
		const FGameplayTag Point{ EquipmentTags::RemoveReason_OwnerDestroyed };
		const FGameplayTag Fire{ EquipmentTags::Action_CycleTriggerMode };
		const FGameplayTag Load{ EquipmentTags::Action_Reload };
		const FGameplayTag Insert{ EquipmentTags::Interaction_Reload_InsertShell };

		FWeapon()
		{
			Pawn->Abilities->InitAbilityActorInfo(Pawn, Pawn);
			Controller->Possess(Pawn);
			auto* Systems{ UE::Equipment::Tests::MakeTestRegistry() };
			Systems->RegisterGlobalSystem(GetDefault<UEquipmentAIProbeSystem>());
			Manager->SetGlobalSystemRegistryOverrideForTest(Systems);
			Manager->SetSlotConfigsForTest({ { Slot, {} } });
			Manager->SetWorldTimeOverrideForTest(10.);
			Reload->Connect(Manager);
			Reload->SetReloadControl(EEquipmentReloadControl::AuthorityAI);
			for (const auto Tag : { Fire, Load, Insert })
			{
				auto& Rule{ Policy->Rules.AddDefaulted_GetRef() };
				Rule.InputTag = Tag;
				Rule.Targets.Add({ Point, Tag });
			}
			Manager->SetInputRoutingPolicy(Policy);
			Def->WieldingRule.PreferredWieldingPoint = Point;
			Def->WieldingRule.EquipDuration = 0.f;
			auto& Trigger{ Def->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_TriggerMode>() };
			Trigger.SupportedModes.AddDefaulted_GetRef().InitializeAs<FTriggerMode_SemiAuto>();
			auto& Abilities{ Def->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_AbilitySet>() };
			Abilities.Abilities.Add({ UEquipmentNetworkTestFire::StaticClass(), 1, Fire });
			Abilities.Abilities.Add({ UEquipmentNetworkTestReload::StaticClass(), 1, Load });
			auto& Inputs{ Def->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_ReloadInput>() };
			auto& Binding{ Inputs.Bindings.AddDefaulted_GetRef() };
			Binding.ResourceIdTag = Magazine;
			Binding.EquipmentActionTag = Binding.InteractionTag = Insert;
			Binding.bAuthorityAI = true;
			auto& Ammo{ Def->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_Resource>() };
			Ammo.ResourceIdTag = Magazine;
			Ammo.InitialAmount = 2.f;
			Ammo.MaxCapacity = 4.f;
			Ammo.bInfiniteReserve = true;
			auto& Stage{ Ammo.ReloadStages[0] };
			Stage.CommitMode = EEquipmentReloadStageCommitMode::SingleUnit;
			Stage.bLoopUntilFull = true;
			Stage.Duration = 0.f;
			Stage.CompletionMode = EMode::Interaction;
			Stage.InteractionTag = Insert;
		}

		~FWeapon()
		{
			if (Item) { Manager->RemoveEquipment(Slot, EquipmentTags::RemoveReason_Dropped); }
		}

		template<class T>
		T& Part() const { return Def->Components[Def->FindComponentIndex<T>()].GetMutable<T>(); }

		bool Equip()
		{
			Item = Manager->AddEquipment({ Def, Slot, true });
			return Item && Item->IsReadyForUse();
		}

		FEquipmentResourceQuery Info() const
		{
			FEquipmentResourceQuery Result;
			if (!Item->QueryResourceInfo(Magazine, Result)) { return {}; }
			return Result;
		}

		auto& AddReload(FTree& Tree, EDispatch Dispatch = EDispatch::NativeCoordinator) const
		{
			auto& Task{ Tree.Root.AddTask<FEquipmentStateTreeTask_Reload>().GetInstanceData() };
			Task.SlotTag = Slot;
			Task.ResourceIdTag = Magazine;
			Task.ReloadInputTag = Load;
			Task.DispatchMode = Dispatch;
			Task.InteractiveStepDelaySeconds = 0.f;
			return Task;
		}

		auto& AddFire(FTree& Tree) const
		{
			auto& Task{ Tree.Root.AddTask<FEquipmentStateTreeTask_PullTrigger>().GetInstanceData() };
			Task.SlotTag = Slot;
			Task.InputTag = Fire;
			Task.ResourceIdTag = Magazine;
			Task.MinBurstDuration = Task.MaxBurstDuration = 0.5f;
			return Task;
		}
	};
}

using namespace EquipmentAIIntegration;

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEquipmentAIReloadIntegration, "GameplaySampleNet.Equipment.AI.ShellReload",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEquipmentAIReloadIntegration::RunTest(const FString&)
{
	for (const auto Dispatch : { EDispatch::NativeCoordinator, EDispatch::InputRouting })
	{
		FWeapon Gun;
		if (!TestTrue(TEXT("Equipped"), Gun.Equip())) { return false; }
		FTree Tree{ *Gun.Pawn, true };
		Gun.AddReload(Tree, Dispatch);
		if (!TestTrue(TEXT("Start shell reload"), Tree.Start())) { return false; }
		TestTrue(TEXT("Reload in progress"), Gun.Info().bIsReloading);
		TestTrue(TEXT("No held reload input"), Gun.Manager->GetActiveInputRoutes().IsEmpty());
		TestEqual(TEXT("Insert first shell"), Tree.Tick(), EStatus::Running);
		const auto First{ Gun.Info() };
		TestEqual(TEXT("Shell committed"), First.CurrentAmount, 3.f);
		TestTrue(TEXT("Interrupt second entry"), Gun.Item->InterruptReload(Gun.Magazine, First.ReloadEntry.Run));
		TestEqual(TEXT("Partial credit is still interrupted"), Tree.Tick(), EStatus::Failed);
		TestEqual(TEXT("Preserve inserted shell"), Gun.Info().CurrentAmount, 3.f);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEquipmentAIReloadOwnership, "GameplaySampleNet.Equipment.AI.ReloadOwnership",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEquipmentAIReloadOwnership::RunTest(const FString&)
{
	FWeapon Gun;
	if (!TestTrue(TEXT("Equip"), Gun.Equip())) { return false; }
	FEquipmentReloadHandle Existing;
	if (!TestTrue(TEXT("Start external reload"), Gun.Reload->StartNativeReload(Gun.Item, Gun.Magazine, false, false, Existing))) { return false; }
	{
		FTree Tree{ *Gun.Pawn };
		auto& Join{ Gun.AddReload(Tree) };
		Join.JoinPolicy = EEquipmentAIReloadJoinPolicy::JoinOnly;
		Join.bInterruptOwnedReloadOnExit = true;
		TestTrue(TEXT("Join"), Tree.Start());
		Tree.Stop();
		TestTrue(TEXT("Join does not interrupt"), Existing == Gun.Info().ReloadEntry.Run);
	}
	Gun.Item->InterruptReload(Gun.Magazine, Existing);
	for (const bool bAbort : { false, true })
	{
		Gun.Reload->SetReloadControl(EEquipmentReloadControl::Logical);
		FTree Tree{ *Gun.Pawn };
		Gun.AddReload(Tree).bInterruptOwnedReloadOnExit = bAbort;
		if (!TestTrue(TEXT("Compile mandatory interaction"), Tree.Start())) { return false; }
		auto* Runtime{ Tree.Runtime<FEquipmentStateTreeTask_ReloadInstanceData>() };
		if (!TestNotNull(TEXT("Live task"), Runtime)) { return false; }
		Runtime->ResourceIdTag = Gun.Fire;
		TestTrue(TEXT("Task acquired run"), Gun.Info().bIsReloading);
		if (bAbort) { Tree.Stop(); }
		else { TestEqual(TEXT("Cannot satisfy logical step"), Tree.Tick(), EStatus::Failed); }
		TestFalse(TEXT("No blocked pool after cleanup"), Gun.Info().bIsReloading);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEquipmentAIHybrid, "GameplaySampleNet.Equipment.AI.ReloadWindows",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEquipmentAIHybrid::RunTest(const FString&)
{
	for (const bool bFinish : { false, true })
	{
		FWeapon Gun;
		auto& Stage{ Gun.Part<FEquipmentComponent_Resource>().ReloadStages[0] };
		Stage.CompletionMode = EMode::TimedOrInteraction;
		Stage.Duration = 1.f;
		Stage.EarliestInteractionFraction = 0.5f;
		Stage.FinishLoopTag = EquipmentTags::Interaction_Reload_Finish;
		if (bFinish)
		{
			auto& Finish{ Gun.Part<FEquipmentComponent_ReloadInput>().Bindings.AddDefaulted_GetRef() };
			Finish.ResourceIdTag = Gun.Magazine;
			Finish.EquipmentActionTag = Finish.InteractionTag = Stage.FinishLoopTag;
			Finish.bAuthorityAI = true;
		}
		auto& Close{ Gun.Part<FEquipmentComponent_Resource>().ReloadStages.AddDefaulted_GetRef() };
		Close.StageTag = Gun.Load;
		Close.Duration = 0.f;
		if (!TestTrue(TEXT("Equip"), Gun.Equip())) { return false; }
		int32 Receipts{};
		auto Listener{ Gun.Reload->OnReloadReceipt.AddLambda([&](const FEquipmentReloadReceipt&) { ++Receipts; }) };
		FTree Tree{ *Gun.Pawn };
		auto& Task{ Gun.AddReload(Tree) };
		Task.MaxInteractionRetriesPerEntry = 0;
		Task.EarlyFinishFillRatio = 0.5f;
		if (!TestTrue(TEXT("Compile hybrid"), Tree.Start())) { return false; }
		if (bFinish)
		{
			TestEqual(TEXT("Finish before insertion window"), Tree.Tick(), EStatus::Succeeded);
			TestEqual(TEXT("No shell spent"), Gun.Info().CurrentAmount, 2.f);
		}
		else
		{
			TestEqual(TEXT("Closed window waits"), Tree.Tick(), EStatus::Running);
			TestEqual(TEXT("No premature submission"), Receipts, 0);
			Gun.Manager->SetWorldTimeOverrideForTest(10.6);
			TestEqual(TEXT("Insert once window opens"), Tree.Tick(), EStatus::Running);
			TestEqual(TEXT("One new shell"), Gun.Info().CurrentAmount, 3.f);
		}
		TestEqual(TEXT("Exactly one receipt"), Receipts, 1);
		Gun.Reload->OnReloadReceipt.Remove(Listener);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEquipmentAITriggerIntegration, "GameplaySampleNet.Equipment.AI.TriggerAndAim",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEquipmentAITriggerIntegration::RunTest(const FString&)
{
	for (int32 Mode{}; Mode < 4; ++Mode)
	{
		FWeapon Gun;
		auto& Trigger{ Gun.Part<FEquipmentComponent_TriggerMode>().SupportedModes[0] };
		if (Mode == 1) { Trigger.InitializeAs<FTriggerMode_Auto>(); }
		if (Mode >= 2) { Trigger.InitializeAs<FTriggerMode_ChargeAndWaitForRelease>().ChargeDuration = 0.2f; }
		if (!TestTrue(TEXT("Equip"), Gun.Equip())) { return false; }

		auto* Target{ Gun.World->SpawnActor<AEquipmentNetworkTestPawn>() };
		Target->SetActorLocation(FVector{ 800., 0., 500. });
		FTree Focus{ *Gun.Pawn, true };
		Focus.BindTarget(Focus.Root.AddTask<FEquipmentStateTreeTask_FocusTarget>(), Target);
		if (!TestTrue(TEXT("Compile focus"), Focus.Start())) { return false; }
		Gun.Controller->UpdateControlRotation(0.01f, true);
		FEquipmentShotSolution Shot;
		GetDefault<UEquipmentShotSolver_Common>()->ResolveShot(*Gun.Item, {}, Shot);
		const auto Direction{ (Target->GetActorLocation() - Gun.Pawn->GetPawnViewLocation()).GetSafeNormal() };
		TestTrue(TEXT("Elevated shot is aligned"), Shot.bValid && FVector::DotProduct(Shot.Direction, Direction) > 0.999);
		FTree Tree{ *Gun.Pawn, true };
		Tree.BindTarget(Tree.Root.AddEnterCondition<FEquipmentStateTreeCondition_AimAligned>(), Target);
		Gun.AddFire(Tree);
		if (!TestTrue(TEXT("Compile fire"), Tree.Start())) { return false; }
		TestTrue(TEXT("Press active"), Gun.Manager->GetActiveInputRoutes().Contains(Gun.Fire));
		if (Mode >= 2)
		{
			TestEqual(TEXT("Charge has no upfront debit"), Gun.Info().CurrentAmount, 2.f);
			Gun.Manager->SetWorldTimeOverrideForTest(10.6);
		}
		if (Mode == 2) { Tree.Stop(); }
		else { TestEqual(TEXT("Normal release"), Tree.Tick(0.5f), EStatus::Succeeded); }
		TestEqual(TEXT("Only valid shots debit"), Gun.Info().CurrentAmount, Mode == 2 ? 2.f : 1.f);
		TestTrue(TEXT("No lingering press"), Gun.Manager->GetActiveInputRoutes().IsEmpty());
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEquipmentAIStartup, "GameplaySampleNet.Equipment.AI.StartupCorrelation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEquipmentAIStartup::RunTest(const FString&)
{
	for (const bool bNative : { false, true })
	{
		FWeapon Gun;
		auto& Stage{ Gun.Part<FEquipmentComponent_Resource>().ReloadStages[0] };
		Stage.bLoopUntilFull = false;
		Stage.CompletionMode = EMode::Timed;
		Stage.InteractionTag = {};
		if (!TestTrue(TEXT("Equipped"), Gun.Equip())) { return false; }

		// The first shell completes synchronously. A listener starts a second run on
		// the same pool before the original caller receives its handle.
		FEquipmentReloadHandle Next;
		bool bStartedNext{};
		const auto OnChange{ Gun.Item->OnResourceStateChanged.AddLambda([&](UEquipmentInstance&, int32)
		{
			const auto Balance{ Gun.Info() };
			if (Balance.bIsReloading || Balance.CurrentAmount != 3.f || bStartedNext) { return; }
			// The first driver still holds its registration until the callback returns.
			FEquipmentReloadStepResult Replacement;
			bStartedNext = Gun.Item->BeginReload(Gun.Magazine, Gun.Item->AllocateReloadRequest(Gun.Item->GetInstanceSerialId()), Replacement);
			Next = Replacement.Handle;
		}) };
		FTree Tree{ *Gun.Pawn };
		Gun.AddReload(Tree, bNative ? EDispatch::NativeCoordinator : EDispatch::InputRouting).bInterruptOwnedReloadOnExit = true;
		bool bCompiled{};
		// Queue reload events behind an outer dispatch. Reconciliation must use history.
		const auto OnOuter{ Gun.Item->OnEquipmentEventNative.AddLambda([&](UEquipmentInstance&, const FEquipmentEvent& Event)
		{
			if (Event.EventTag == Gun.Fire) { bCompiled = Tree.Start(); }
		}) };
		FEquipmentEvent Outer;
		Outer.EventTag = Gun.Fire;
		Gun.Item->BroadcastEquipmentEvent(Outer);
		Gun.Item->OnEquipmentEventNative.Remove(OnOuter);
		Gun.Item->OnResourceStateChanged.Remove(OnChange);
		TestTrue(TEXT("Compiled"), bCompiled);
		TestTrue(TEXT("Reentrant second run"), bStartedNext);
		TestEqual(TEXT("Native exact handle wins, ambiguous routed history fails"), Tree.Tick(),
			bNative ? EStatus::Succeeded : EStatus::Failed);
		TestTrue(TEXT("Replacement still live"), Gun.Info().bIsReloading && Gun.Info().ReloadEntry.Run == Next);
	}
	FWeapon Rejected;
	Rejected.Part<FEquipmentComponent_AbilitySet>().Abilities[1].AbilityClass = UEquipmentAIDeniedReload::StaticClass();
	if (!TestTrue(TEXT("Equipped rejected case"), Rejected.Equip())) { return false; }
	FTree Tree{ *Rejected.Pawn };
	Rejected.AddReload(Tree, EDispatch::InputRouting);
	TestTrue(TEXT("Compile rejection"), Tree.Start());
	TestEqual(TEXT("Rejected request does not count as a run"), Tree.Tick(), EStatus::Failed);
	const auto* History{ Rejected.Item->FindReloadHistory(Rejected.Info().ResourceComponentIndex) };
	TestTrue(TEXT("GAS commit refusal produced rejection history"), History && !History->RecentTransitions.IsEmpty()
		&& History->RecentTransitions.Last().EventType == EEquipmentReloadEventType::Rejected);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEquipmentAIReentrantReload, "GameplaySampleNet.Equipment.AI.ReentrantReload",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEquipmentAIReentrantReload::RunTest(const FString&)
{
	for (const bool bDuringCancel : { false, true })
	{
		FWeapon Gun;
		auto& Probe{ Gun.Def->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentAIInputProbe>() };
		Probe.Action = Gun.Load;
		int32 Presses{};
		FEquipmentReloadHandle Other;
		Probe.Handle = [&](EEquipmentInputEvent Event)
		{
			if (Event == EEquipmentInputEvent::Pressed) { ++Presses; }
			if (Event == EEquipmentInputEvent::Canceled && bDuringCancel && !Other.Request.ActivationId)
			{
				TestTrue(TEXT("Foreign reload starts"), Gun.Reload->StartNativeReload(Gun.Item, Gun.Magazine, false, false, Other));
			}
		};
		if (!TestTrue(TEXT("Equip"), Gun.Equip())) { return false; }
		Gun.Manager->HandleRawInput(Gun.Load, EEquipmentInputEvent::Pressed);
		FTree Tree{ *Gun.Pawn };
		auto& Task{ Gun.AddReload(Tree, EDispatch::InputRouting) };
		Task.ConflictPolicy = EEquipmentAIInputConflictPolicy::ReplaceExisting;
		Task.bInterruptOwnedReloadOnExit = true;
		if (!bDuringCancel)
		{
			// Start a foreign run in the pre-dispatch hook and veto the press.
			FEquipmentInputPressFilter Filter;
			Filter.bFailIfRouteActive = false;
			Filter.OnBeforeDispatchPress = [&]()
			{
				TestTrue(TEXT("Foreign reload starts"), Gun.Reload->StartNativeReload(Gun.Item, Gun.Magazine, false, false, Other));
				return false;
			};
			TestFalse(TEXT("Veto returns no id"), Gun.Manager->TryBeginInputPress(Gun.Load, Filter) != 0);
			Task.JoinPolicy = EEquipmentAIReloadJoinPolicy::StartOnly;
		}
		TestTrue(TEXT("Start"), Tree.Start());
		TestEqual(TEXT("Other run vetoes startup"), Tree.Tick(), EStatus::Failed);
		TestEqual(TEXT("No additional dispatch"), Presses, 1);
		TestTrue(TEXT("Same-source run remains untouched"), Gun.Info().bIsReloading && Gun.Info().ReloadEntry.Run == Other);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEquipmentAIReloadDenial, "GameplaySampleNet.Equipment.AI.InteractionDenial",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEquipmentAIReloadDenial::RunTest(const FString&)
{
	for (const bool bTimer : { false, true })
	{
		FWeapon Gun;
		if (bTimer)
		{
			auto& Stage{ Gun.Part<FEquipmentComponent_Resource>().ReloadStages[0] };
			Stage.CompletionMode = EMode::TimedOrInteraction;
			Stage.Duration = 1.f;
		}
		if (!TestTrue(TEXT("Equip"), Gun.Equip())) { return false; }
		FTree Tree{ *Gun.Pawn };
		auto& Task{ Gun.AddReload(Tree) };
		Task.MaxInteractionRetriesPerEntry = 1;
		Task.InteractiveRetryCooldownSeconds = 0.2f;
		if (!TestTrue(TEXT("Start"), Tree.Start())) { return false; }
		// Fill the coordinator's server-side rate limit without advancing this entry.
		FEquipmentReloadInteractionRequest Request;
		Request.Root = Gun.Item->GetRootInstance();
		Request.Entry = Gun.Info().ReloadEntry;
		Request.Action = Gun.Insert;
		for (int32 Index{ 1 }; Index <= 32; ++Index)
		{
			Request.Attempt = Index;
			(void)Gun.Reload->TestReloadRequest(Request);
		}
		int32 Denials{};
		auto Listener{ Gun.Reload->OnReloadReceipt.AddLambda([&](const FEquipmentReloadReceipt& Receipt)
		{
			if (Receipt.Reason == EEquipmentReloadDenial::RateLimit) { ++Denials; }
		}) };
		TestEqual(TEXT("First denial waits"), Tree.Tick(), EStatus::Running);
		TestEqual(TEXT("Cooldown waits"), Tree.Tick(), EStatus::Running);
		TestEqual(TEXT("Single submission"), Denials, 1);
		TestEqual(TEXT("Bounded retry"), Tree.Tick(0.25f), bTimer ? EStatus::Running : EStatus::Failed);
		TestEqual(TEXT("Retry counted once"), Denials, 2);
		TestEqual(TEXT("Timer fallback survives"), Gun.Info().bIsReloading, bTimer);
		Gun.Reload->OnReloadReceipt.Remove(Listener);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEquipmentAIForeignRun, "GameplaySampleNet.Equipment.AI.ForeignChild",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEquipmentAIForeignRun::RunTest(const FString&)
{
	for (const bool bJoin : { false, true })
	{
		FWeapon Gun;
		auto* ChildDef{ NewObject<UEquipmentDefinition>() };
		ChildDef->PartRole = EEquipmentPartRole::IndependentSubEquipment;
		auto& Inputs{ ChildDef->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_ReloadInput>() };
		Inputs.ModuleInputFilter = EEquipmentModuleInputFilter::AlwaysEligible;
		auto& Insert{ Inputs.Bindings.AddDefaulted_GetRef() };
		Insert.ResourceIdTag = Gun.Magazine;
		Insert.EquipmentActionTag = Insert.InteractionTag = Gun.Insert;
		Insert.bRootHost = Insert.bAuthorityAI = true;
		auto& Mount{ Gun.Def->AttachmentSlots.AddDefaulted_GetRef() };
		Mount.SlotTag = EquipmentTags::AttachSlot_Underbarrel;
		Mount.DefaultPart = ChildDef;
		FEquipmentReloadHandle Other;
		auto StartChild{ [&]()
		{
			if (!Gun.Manager->RequestSetActiveModule(Gun.Item, Mount.SlotTag)) { return false; }
			auto* Child{ Gun.Item->FindAttachedPart(Mount.SlotTag) };
			return Gun.Reload->StartNativeReload(Child, Gun.Magazine, true, false, Other);
		} };
		if (!bJoin)
		{
			auto& Probe{ Gun.Def->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentAIInputProbe>() };
			Probe.Action = Gun.Load;
			Probe.Handle = [&](EEquipmentInputEvent Event) { if (Event == EEquipmentInputEvent::Pressed) { StartChild(); } };
		}
		if (!TestTrue(TEXT("Equip"), Gun.Equip())) { return false; }
		if (bJoin) { TestTrue(TEXT("Child starts root run"), StartChild()); }
		FTree Tree{ *Gun.Pawn };
		auto& Task{ Gun.AddReload(Tree, EDispatch::InputRouting) };
		Task.TargetScope = EEquipmentAITargetScope::SlotRoot;
		Task.bInterruptOwnedReloadOnExit = true;
		TestTrue(TEXT("Compile"), Tree.Start());
		TestEqual(TEXT("No control of foreign mandatory interaction"), Tree.Tick(), EStatus::Failed);
		TestTrue(TEXT("Do not claim or interrupt child run"), Gun.Info().bIsReloading && Gun.Info().ReloadEntry.Run == Other);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEquipmentAIChamber, "GameplaySampleNet.Equipment.AI.ResumeChamber",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEquipmentAIChamber::RunTest(const FString&)
{
	FWeapon Gun;
	auto& Pool{ Gun.Part<FEquipmentComponent_Resource>() };
	auto& First{ Pool.ReloadStages[0] };
	First.CommitMode = EEquipmentReloadStageCommitMode::FullMagazine;
	First.bLoopUntilFull = false;
	First.bBlocksTriggerAfterCompletion = true;
	auto& Chamber{ Pool.ReloadStages.AddDefaulted_GetRef() };
	Chamber.StageTag = Gun.Load;
	Chamber.CompletionMode = EMode::Interaction;
	Chamber.InteractionTag = Gun.Insert;
	Chamber.Duration = 0.f;
	if (!TestTrue(TEXT("Equipped"), Gun.Equip())) { return false; }
	{
		FTree Tree{ *Gun.Pawn };
		Gun.AddReload(Tree).bInterruptOwnedReloadOnExit = true;
		TestTrue(TEXT("Start"), Tree.Start());
		TestEqual(TEXT("Transfer before chamber"), Tree.Tick(), EStatus::Running);
		Tree.Stop();
	}
	TestTrue(TEXT("Full and mechanically locked"), Gun.Info().CurrentAmount == 4.f && Gun.Info().bReloadBlocksTrigger);
	FTree Resume{ *Gun.Pawn };
	Gun.AddReload(Resume);
	TestTrue(TEXT("Resume"), Resume.Start());
	TestEqual(TEXT("Chamber succeeds without transfer"), Resume.Tick(), EStatus::Succeeded);
	TestTrue(TEXT("Ready"), !Gun.Info().bReloadBlocksTrigger && Gun.Info().CurrentAmount == 4.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEquipmentAIPoolIsolation, "GameplaySampleNet.Equipment.AI.SimultaneousPools",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEquipmentAIPoolIsolation::RunTest(const FString&)
{
	FWeapon Gun;
	auto& Inputs{ Gun.Part<FEquipmentComponent_ReloadInput>() };
	auto Secondary{ Inputs.Bindings[0] };
	Secondary.ResourceIdTag = Gun.Fire;
	Secondary.EquipmentActionTag = Gun.Fire;
	Inputs.Bindings.Add(Secondary);
	auto Pool{ Gun.Part<FEquipmentComponent_Resource>() };
	Pool.ResourceIdTag = Gun.Fire;
	Gun.Def->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_Resource>() = Pool;
	if (!TestTrue(TEXT("Equipped"), Gun.Equip())) { return false; }
	FTree A{ *Gun.Pawn }, B{ *Gun.Pawn };
	Gun.AddReload(A);
	Gun.AddReload(B).ResourceIdTag = Gun.Fire;
	if (!TestTrue(TEXT("Start independent reloads"), A.Start() && B.Start())) { return false; }
	TestEqual(TEXT("First pool"), A.Tick(), EStatus::Running);
	TestEqual(TEXT("Second pool"), B.Tick(), EStatus::Running);
	FEquipmentResourceQuery Other;
	TestTrue(TEXT("Resource pool resolves"), Gun.Item->QueryResourceInfo(Gun.Fire, Other));
	TestTrue(TEXT("One insert each"), Other.CurrentAmount == 3.f && Gun.Info().CurrentAmount == 3.f);
	TestEqual(TEXT("Second completes"), B.Tick(), EStatus::Succeeded);
	TestEqual(TEXT("First completes"), A.Tick(), EStatus::Succeeded);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEquipmentAIProtectedPress, "GameplaySampleNet.Equipment.AI.RouteSideEffects",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEquipmentAIProtectedPress::RunTest(const FString&)
{
	FWeapon Gun;
	if (!TestTrue(TEXT("Equipped"), Gun.Equip())) { return false; }
	FEquipmentInputPressFilter Filter;
	Filter.bRequireSingleTarget = true;
	Filter.RequiredRoot = Filter.RequiredConsumer = Gun.Item;
	for (int32 Index{}; Index < 2; ++Index)
	{
		auto& Rule{ Gun.Policy->Rules[Index] };
		Rule.Targets.Add({ Gun.Point, Gun.Fire });
		TestFalse(TEXT("Refuse multi-target"), Gun.Manager->TryBeginInputPress(Rule.InputTag, Filter) != 0);
		Rule.Targets.Pop();
	}
	TestTrue(TEXT("No shots, debits or reloads"), Gun.Item->GetShotState().Sequence == 0 && Gun.Info().CurrentAmount == 2.f
		&& Gun.Item->FindReloadHistory(Gun.Info().ResourceComponentIndex) == nullptr);
	Gun.Reload->SetReloadControl(EEquipmentReloadControl::Logical);
	if (!TestTrue(TEXT("Logical reload"), Gun.Reload->StartNativeReload(Gun.Item, Gun.Magazine))) { return false; }
	Gun.Manager->HandleRawInput(Gun.Insert, EEquipmentInputEvent::Pressed);
	const auto* Existing{ Gun.Manager->GetActiveInputRoutes().Find(Gun.Insert) };
	if (!TestNotNull(TEXT("Contextual route"), Existing)) { return false; }
	const uint64 Id{ Existing->PressId };
	FTree Tree{ *Gun.Pawn };
	auto& Task{ Gun.AddFire(Tree) };
	Task.InputTag = Gun.Insert;
	Task.ConflictPolicy = EEquipmentAIInputConflictPolicy::ReplaceExisting;
	TestTrue(TEXT("Attempt takeover"), Tree.Start());
	TestEqual(TEXT("Contextual route protected"), Tree.Tick(), EStatus::Failed);
	Existing = Gun.Manager->GetActiveInputRoutes().Find(Gun.Insert);
	TestTrue(TEXT("Original identity retained"), Existing && Existing->PressId == Id);
	Gun.Manager->HandleRawInput(Gun.Insert, EEquipmentInputEvent::Released);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEquipmentAINonPawn, "GameplaySampleNet.Equipment.AI.NonPawnPitch",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEquipmentAINonPawn::RunTest(const FString&)
{
	FWeapon Gun;
	auto* Target{ Gun.World->SpawnActor<AActor>() };
	auto* Scene{ NewObject<USceneComponent>(Target) };
	Target->SetRootComponent(Scene);
	Scene->RegisterComponent();
	Target->SetActorLocation(FVector{ 0., 800., 500. });
	FTree Focus{ *Gun.Pawn, true };
	Focus.BindTarget(Focus.Root.AddTask<FEquipmentStateTreeTask_FocusTarget>(), Target);
	if (!TestTrue(TEXT("Compile focus"), Focus.Start())) { return false; }
	Gun.Controller->UpdateControlRotation(0.01f, true);
	for (const bool bIgnorePitch : { false, true })
	{
		FTree Test{ *Gun.Pawn, true };
		auto& Condition{ Test.Root.AddEnterCondition<FEquipmentStateTreeCondition_AimAligned>() };
		Condition.GetInstanceData().bIgnorePitch = bIgnorePitch;
		Condition.GetInstanceData().bInvert = !bIgnorePitch;
		Test.BindTarget(Condition, Target);
		Test.Root.AddTask<FEquipmentStateTreeTask_FocusTarget>().GetInstanceData().FocalPoint = Target->GetActorLocation();
		TestTrue(TEXT("Aim gate"), Test.Start());
		TestEqual(TEXT("Default controller aligns yaw alone"), Test.Tick(), EStatus::Running);
	}
	return true;
}

#endif
