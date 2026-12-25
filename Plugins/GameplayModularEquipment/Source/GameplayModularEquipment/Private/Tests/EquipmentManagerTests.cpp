#if WITH_DEV_AUTOMATION_TESTS

#include "Containers/Array.h"
#include "CoreGlobals.h"
#include "Engine/StreamableManager.h"
#include "EquipmentAttachmentTypes.h"
#include "EquipmentCoreTestTypes.h"
#include "EquipmentDefinition.h"
#include "EquipmentGameplayTags.h"
#include "EquipmentInstance.h"
#include "EquipmentLoadoutTypes.h"
#include "EquipmentManagerComponent.h"
#include "EquipmentGlobalSystemRegistry.h"
#include "EquipmentSlotTypes.h"
#include "EquipmentTypes.h"
#include "Tests/EquipmentTestManager.h"
#include "GameFramework/Pawn.h"
#include "Logging/LogVerbosity.h"
#include "Manager/EquipmentDefinitionLoad.h"
#include "Manager/EquipmentTransitionPlanner.h"
#include "Misc/AutomationTest.h"
#include "Misc/Optional.h"
#include "StructUtils/InstancedStruct.h"
#include "Templates/Function.h"
#include "Templates/SharedPointer.h"
#include "Templates/UnrealTemplate.h"
#include "UObject/Class.h"
#include "UObject/GarbageCollection.h"
#include "UObject/Package.h"
#include "UObject/SoftObjectPath.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/WeakObjectPtrTemplates.h"

#if WITH_GAMEPLAY_DEBUGGER
#include "Debug/GameplayDebuggerCategory_Equipment.h"
#endif

BEGIN_DEFINE_SPEC(
	FEquipmentManagerSpec,
	"Equipment.Core.Manager",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ServerContext | EAutomationTestFlags::EngineFilter)

	UEquipmentDefinition* MakeWieldableDefinition(
		FGameplayTag PreferredPoint,
		const TArray<FGameplayTag>& Alternates,
		const TArray<FGameplayTag>& AdditionalOccupied,
		float EquipDuration,
		float UnequipDuration,
		bool bIncludeLifecycleComponents = true)
	{
		UEquipmentDefinition* Def = NewObject<UEquipmentDefinition>(GetTransientPackage());
		Def->WieldingRule.bWieldable = true;
		Def->WieldingRule.PreferredWieldingPoint = PreferredPoint;
		for (const FGameplayTag& Alt : Alternates)
		{
			Def->WieldingRule.AlternateWieldingPoints.AddTag(Alt);
		}
		for (const FGameplayTag& Add : AdditionalOccupied)
		{
			Def->WieldingRule.AdditionalOccupiedPoints.AddTag(Add);
		}
		Def->WieldingRule.EquipDuration = EquipDuration;
		Def->WieldingRule.UnequipDuration = UnequipDuration;

		if (bIncludeLifecycleComponents)
		{
			Def->Components.AddDefaulted_GetRef().InitializeAs<FTestEquipmentComponent_LifecycleA>();
			Def->Components.AddDefaulted_GetRef().InitializeAs<FTestEquipmentComponent_LifecycleB>();
		}

		return Def;
	}

	// Uses native EquipmentTags as deterministic distinct tags so tests never depend on project ini gameplay tags.
	FGameplayTag SlotTagA() const { return EquipmentTags::RemoveReason_Dropped.GetTag(); }
	FGameplayTag SlotTagB() const { return EquipmentTags::RemoveReason_Consumed.GetTag(); }
	FGameplayTag SlotTagC() const { return EquipmentTags::RemoveReason_Replaced.GetTag(); }
	FGameplayTag SlotTagD() const { return EquipmentTags::RemoveReason_ReturnedToInventory.GetTag(); }
	FGameplayTag PointRight() const { return EquipmentTags::RejectReason_InvalidSlot.GetTag(); }
	FGameplayTag PointLeft() const { return EquipmentTags::RejectReason_EmptySlot.GetTag(); }
	FGameplayTag PointTwoHandExtra() const { return EquipmentTags::RejectReason_NotWieldable.GetTag(); }

	UEquipmentManagerComponent* MakeSwapManager() const
	{
		return UE::Equipment::Tests::MakeTestManager({ SlotTagA(), SlotTagB() });
	}

	static TSharedPtr<FStreamableHandle> MakeStalledLoad(FStreamableManager& Streamer)
	{
		FStreamableAsyncLoadParams Params;
		Params.TargetsToStream.Add(FSoftObjectPath(UEquipmentDefinition::StaticClass()));
		Params.bStartStalled = true;
		return Streamer.RequestAsyncLoad(MoveTemp(Params));
	}
END_DEFINE_SPEC(FEquipmentManagerSpec)

void FEquipmentManagerSpec::Define()
{
	It("keeps shot solvers isolated across live registry overrides", [this]()
	{
		using namespace UE::Equipment::Tests;
		auto* First{ MakeTestRegistry() };
		auto* Second{ MakeTestRegistry() };
		First->RegisterShotSolver(GetDefault<UTestScopedShotSolver>());
		Second->RegisterShotSolver(GetDefault<UTestScopedShotSolver>());
		Second->RegisterShotSolver(GetDefault<UTestOtherShotSolver>());
		auto* Def{ MakeWieldableDefinition(PointRight(), {}, {}, 0.f, 0.f, false) };
		const auto Equip{ [&](UEquipmentGlobalSystemRegistry* Registry)
		{
			auto* Manager{ MakeTestManager({ SlotTagA() }, Registry) };
			return Manager->AddEquipment({ Def, SlotTagA(), true });
		} };
		auto* A{ Equip(First) };
		auto* B{ Equip(Second) };
		FEquipmentShotSolution Shot;
		TestTrue(TEXT("First solver"), A && A->QueryNextShot(Shot) && Shot.SpreadAngle == 3.f);
		TestTrue(TEXT("Highest priority in second registry"), B && B->QueryNextShot(Shot) && Shot.SpreadAngle == 7.f);
		Second->UnregisterShotSolver(GetDefault<UTestOtherShotSolver>());
		TestTrue(TEXT("Removing override restores remaining solver"), B && B->QueryNextShot(Shot) && Shot.SpreadAngle == 3.f);
		TestTrue(TEXT("First registry unchanged"), A && A->QueryNextShot(Shot) && Shot.SpreadAngle == 3.f);
	});

	It("bounds lifecycle feedback, carries the latest state into the next tick and returns to idle", [this]()
	{
		auto* Manager{ MakeSwapManager() };
		auto* Def{ MakeWieldableDefinition(PointRight(), { PointLeft() }, {}, 0.0f, 0.0f) };
		auto* Item{ Manager->AddEquipment({ Def, SlotTagA(), true }) };
		if (!TestNotNull(TEXT("Equipped"), Item))
		{
			return;
		}
		int32 Changes{ 0 };
		const auto SetPoint{ [&](const FGameplayTag Point)
		{
			Manager->SetReplicatedSlotStateForTest(SlotTagA(), { Item, EEquipmentSlotActivation::Equipped, Point });
		} };
		TGuardValue<TFunction<void()>> Hook{ Def->Components[0].GetMutable<FTestEquipmentComponent_LifecycleA>().OnUnequipBegin,
			[&]()
			{
				if (++Changes < 76)
				{
					SetPoint(Changes % 2 == 1 ? PointRight() : PointLeft());
				}
			} };
		AddExpectedMessagePlain(TEXT("Equipment lifecycle limit reached"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
		SetPoint(PointLeft());
		TestEqual(TEXT("Bounded initial pass"), Changes, 65);
		TestTrue(TEXT("Overflow requests tick"), Manager->IsComponentTickEnabled());
		Manager->TickManagerForTest(0.016f);
		TestEqual(TEXT("Remaining callbacks delivered"), Changes, 76);
		TestEqual(TEXT("Final point applied"), Manager->GetLastAppliedStates().FindChecked(SlotTagA()).ActiveWieldingPoint, PointRight());
		TestFalse(TEXT("No permanent tick"), Manager->IsComponentTickEnabled());
		SetPoint(PointLeft());
		TestEqual(TEXT("Independent change processed immediately"), Changes, 77);
		UE::Equipment::Tests::GRecordedHooks.Reset();
	});

	It("retains an outgoing item and its removal reason through slot reuse and GC at the lifecycle limit", [this]()
	{
		using namespace UE::Equipment::Tests;
		TStrongObjectPtr<UEquipmentManagerComponent> Manager{ MakeSwapManager() };
		auto* Driver{ MakeWieldableDefinition(PointRight(), {}, {}, 0.0f, 0.0f) };
		auto* Other{ MakeWieldableDefinition(PointLeft(), {}, {}, 0.0f, 0.0f) };
		TWeakObjectPtr<UEquipmentInstance> Removed{ Manager->AddEquipment({ Other, SlotTagB(), true }) };
		TestTrue(TEXT("Second slot equipped"), Removed.IsValid());
		TGuardValue<TFunction<void()>> Hook{ Driver->Components[0].GetMutable<FTestEquipmentComponent_LifecycleA>().OnSlotted,
			[&]()
			{
				for (int32 Index{}; Index < 64; ++Index)
				{
					Manager->ApplyEffectiveSlotState(SlotTagA());
				}
				TestTrue(TEXT("Remove original"), Manager->RemoveEquipment(SlotTagB(), EquipmentTags::RemoveReason_Dropped));
				TestNotNull(TEXT("Reuse slot"), Manager->AddEquipment({ Other, SlotTagB(), false }));
				TestTrue(TEXT("Remove unapplied replacement"), Manager->RemoveEquipment(SlotTagB(), EquipmentTags::RemoveReason_Consumed));
			} };
		AddExpectedMessagePlain(TEXT("Equipment lifecycle limit reached"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
		Manager->AddEquipment({ Driver, SlotTagA(), false });
		TestNull(TEXT("Slot already cleared"), Manager->GetSlotInstance(SlotTagB()));
		TestTrue(TEXT("Cleanup is pending"), Manager->IsComponentTickEnabled());
		GRecordedHooks.Reset();
		CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
		TestTrue(TEXT("Pending teardown pins the original"), Removed.IsValid());
		Manager->TickManagerForTest(0.016f);
		Manager->TickManagerForTest(0.016f);
		if (TestEqual(TEXT("Two global systems each tear down exactly once"), GRecordedHooks.Num(), 6))
		{
			TestEqual(TEXT("Teardown begins"), GRecordedHooks[0].HookName, FName{ TEXT("OnUnequipBegin") });
			TestEqual(TEXT("Teardown ends"), GRecordedHooks.Last().HookName, FName{ TEXT("OnUnslotted") });
			for (const auto& Event : GRecordedHooks)
			{
				TestEqual(TEXT("Original reason preserved"), Event.RemoveReason, EquipmentTags::RemoveReason_Dropped.GetTag());
			}
		}
		TestFalse(TEXT("Back to idle"), Manager->IsComponentTickEnabled());
		CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
		TestFalse(TEXT("Pin released after teardown"), Removed.IsValid());
		GRecordedHooks.Reset();
	});

	Describe("Definition lifetime", [this]()
	{
		It("retains the root across garbage collection while the next attachment pass is stalled", [this]()
		{
			TStrongObjectPtr<UEquipmentManagerComponent> Manager{ MakeSwapManager() };
			FStreamableManager Streamer;
			TWeakObjectPtr<UEquipmentDefinition> Root{ NewObject<UEquipmentDefinition>() };
			auto* Part{ NewObject<UEquipmentDefinition>() };
			Root->AttachmentSlots.AddDefaulted_GetRef().DefaultPart = Part;
			FStreamableAsyncLoadParams Params;
			Params.TargetsToStream.Add(FSoftObjectPath(Part));
			Params.bStartStalled = true;
			FEquipmentDefinitionLoad::TrackRetained(*Manager, Manager->PendingLoadoutAssetHandles,
				Streamer.RequestSyncLoad(FSoftObjectPath(Root.Get())), [&]()
				{
					FEquipmentDefinitionLoad::TrackRetained(*Manager, Manager->PendingLoadoutAssetHandles,
						Streamer.RequestAsyncLoad(MoveTemp(Params)), []() {});
				});
			CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
			const auto& Handles{ Manager->PendingLoadoutAssetHandles };
			TestTrue(TEXT("Parent is pinned throughout child pass"), Root.IsValid() && Handles.Num() == 2
				&& Handles[0]->IsActive() && Handles[0]->HasLoadCompleted() && Handles[1]->IsStalled());
			FEquipmentDefinitionLoad::CancelBatch(Manager->PendingLoadoutAssetHandles);
			CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
			TestFalse(TEXT("Discarded root released"), Root.IsValid());
		});

		It("holds a completed request through application and leaves a reentrant replacement intact", [this]()
		{
			auto* Manager{ MakeSwapManager() };
			FStreamableManager Streamer;
			const auto First{ Streamer.RequestSyncLoad(FSoftObjectPath(UEquipmentDefinition::StaticClass())) };
			const auto Replacement{ MakeStalledLoad(Streamer) };
			if (!TestTrue(TEXT("Native class is resident"), First && First->HasLoadCompleted())
				|| !TestTrue(TEXT("Replacement stalled"), Replacement && Replacement->IsStalled()))
			{
				return;
			}
			int32 Applied{};
			FEquipmentDefinitionLoad::TrackRetained(*Manager, Manager->PendingLoadoutAssetHandles, First, [&]()
			{
				++Applied;
				TestTrue(TEXT("Pinned during application"), First->IsActive());
				auto Held{ MoveTemp(Manager->PendingLoadoutAssetHandles) };
				TestTrue(TEXT("Completed handle retained"), Held.Contains(First));
				Held[0]->ReleaseHandle();
				FEquipmentDefinitionLoad::TrackRetained(*Manager, Manager->PendingLoadoutAssetHandles, Replacement, [&Applied]() { ++Applied; });
			});
			TestEqual(TEXT("Immediate request applied once"), Applied, 1);
			TestFalse(TEXT("First handle released after application"), First->IsActive());
			TestTrue(TEXT("New handle retained"), Manager->PendingLoadoutAssetHandles.Contains(Replacement));
			Manager->ResetAndReapplyLoadout();
			TestTrue(TEXT("Reset canceled the replacement"), Replacement->WasCanceled());
			TestFalse(TEXT("Manager no longer pins a batch"), !Manager->PendingLoadoutAssetHandles.IsEmpty());
			TestEqual(TEXT("Cancellation never applies old work"), Applied, 1);
		});

		It("cancels a displaced client's load and readiness binding without affecting another slot", [this]()
		{
			auto* Manager{ MakeSwapManager() };
			FStreamableManager Streamer;
			auto* First{ NewObject<UEquipmentInstance>(Manager) };
			auto* Other{ NewObject<UEquipmentInstance>(Manager) };
			const auto FirstLoad{ MakeStalledLoad(Streamer) };
			const auto OtherLoad{ MakeStalledLoad(Streamer) };
			if (!TestTrue(TEXT("Independent requests"), FirstLoad && OtherLoad && FirstLoad != OtherLoad))
			{
				return;
			}
			int32 Applied{};
			FEquipmentDefinitionLoad::Track(*First, First->DefinitionLoadHandle, FirstLoad, [&Applied]() { ++Applied; });
			FEquipmentDefinitionLoad::Track(*Other, Other->DefinitionLoadHandle, OtherLoad, [&Applied]() { ++Applied; });
			Manager->SetReplicatedSlotStateForTest(SlotTagA(), { First, EEquipmentSlotActivation::Slotted });
			Manager->SetReplicatedSlotStateForTest(SlotTagB(), { Other, EEquipmentSlotActivation::Slotted });
			TestEqual(TEXT("Both waiting for readiness"), Manager->BoundReadinessHandles.Num(), 2);
			Manager->SetReplicatedSlotStateForTest(SlotTagA(), {});
			TestTrue(TEXT("Removed instance released its load"), FirstLoad->WasCanceled() && !First->DefinitionLoadHandle);
			TestFalse(TEXT("Old listener detached"), Manager->BoundReadinessHandles.Contains(First));
			TestTrue(TEXT("Other handle remains active"), OtherLoad->IsActive());
			TestTrue(TEXT("Other listener still attached"), Manager->BoundReadinessHandles.Contains(Other));
			Other->InstanceSerialId = 2;
			const auto* OtherDef{ MakeWieldableDefinition(PointLeft(), {}, {}, 0.0f, 0.0f, false) };
			Other->TopologyManifest.bTopologyInitialized = true;
			Other->TopologyManifest.TopologyRevision = 1;
			Other->TopologyManifest.ExpectedNodeSerials = { 2 };
			Other->TopologyManifest.TopologyDigest = Other->Topology.Digest(2, OtherDef->GetPrimaryAssetId());
			Other->ResolveDefinitionForClient(OtherDef);
			TestTrue(TEXT("An explicit resolution supersedes the load"), OtherLoad->WasCanceled());
			TestTrue(TEXT("No stale listeners"), Manager->BoundReadinessHandles.IsEmpty());
			TestEqual(TEXT("No canceled work applied"), Applied, 0);
		});

		It("lets replaced definitions collect while another manager keeps its shared item alive", [this]()
		{
			// Use soft defaults. The explicit test registry intentionally holds strong references.
			TStrongObjectPtr<UEquipmentManagerComponent> Manager{ MakeSwapManager() };
			TStrongObjectPtr<UEquipmentManagerComponent> Other{ MakeSwapManager() };
			TArray<TWeakObjectPtr<UEquipmentDefinition>> Catalog;
			for (int32 Index{ 0 }; Index < 16; ++Index)
			{
				auto* Def{ MakeWieldableDefinition(PointRight(), {}, {}, 0.0f, 0.0f, false) };
				Catalog.Add(Def);
				FEquipmentDefaultLoadoutEntry Entry;
				Entry.SlotTag = SlotTagA();
				Entry.Definition = Def;
				Manager->SetDefaultLoadoutForTest({ Entry });
				Manager->ResetAndReapplyLoadout();
				auto* Active{ Manager->GetSlotInstance(SlotTagA()) };
				if (!TestTrue(TEXT("Default item replaced"), Active && Active->GetDefinition() == Def))
				{
					return;
				}
				if (Index == 0)
				{
					TestNotNull(TEXT("Second manager shares first definition"), Other->AddEquipment({ Def, SlotTagB(), false }));
				}
			}

			CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
			TestTrue(TEXT("Shared definition still live"), Catalog[0].IsValid());
			TestTrue(TEXT("Latest definition still live"), Catalog.Last().IsValid());
			for (int32 Index{ 1 }; Index < Catalog.Num() - 1; ++Index)
			{
				TestFalse(TEXT("No retired definition retained"), Catalog[Index].IsValid());
			}
			Manager->RemoveEquipment(SlotTagA(), EquipmentTags::RemoveReason_Dropped);
			Other->RemoveEquipment(SlotTagB(), EquipmentTags::RemoveReason_Dropped);
			CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
			TestFalse(TEXT("Shared definition released by final owner"), Catalog[0].IsValid());
			TestFalse(TEXT("Soft default does not pin last definition"), Catalog.Last().IsValid());
		});
	});

	Describe("ResolveEquipPlan", [this]()
	{
		It("uses alternate wielding point when preferred is occupied and resolves 2H multi-conflicts deterministically", [this]()
		{
			TArray<FEquipmentSlotConfig> Configs;
			Configs.Add({ SlotTagA(), FGameplayTag() });
			Configs.Add({ SlotTagB(), FGameplayTag() });
			Configs.Add({ SlotTagC(), FGameplayTag() });

			UEquipmentDefinition* PistolDef = MakeWieldableDefinition(PointRight(), { PointLeft() }, {}, 0.5f, 0.3f, false);
			UEquipmentDefinition* Rifle2HDef = MakeWieldableDefinition(PointRight(), {}, { PointLeft() }, 0.8f, 0.4f, false);

			UEquipmentInstance* InstA = NewObject<UEquipmentInstance>(GetTransientPackage());
			InstA->InitializeFromDefinition(*PistolDef, SlotTagA());
			UEquipmentInstance* InstB = NewObject<UEquipmentInstance>(GetTransientPackage());
			InstB->InitializeFromDefinition(*PistolDef, SlotTagB());
			UEquipmentInstance* InstC = NewObject<UEquipmentInstance>(GetTransientPackage());
			InstC->InitializeFromDefinition(*Rifle2HDef, SlotTagC());

			TMap<FGameplayTag, FEquipmentSlotStateSnapshot> States;
			States.Add(SlotTagA(), { InstA, EEquipmentSlotActivation::Equipped, PointRight(), 0.0f, 0.0, 1 });
			States.Add(SlotTagB(), { InstB, EEquipmentSlotActivation::Slotted, FGameplayTag(), 0.0f, 0.0, 0 });
			States.Add(SlotTagC(), { InstC, EEquipmentSlotActivation::Slotted, FGameplayTag(), 0.0f, 0.0, 0 });

			// Equipping Pistol B should pick alternate PointLeft with zero conflicts.
			FEquipmentEquipRequest ReqB{ EEquipmentRequestKind::Equip, SlotTagB(), FGameplayTag(), EEquipmentSwapPolicy::Sequential, 10.0 };
			FGameplayTag RejectReason;
			TOptional<FEquipmentTransitionPlan> PlanB = UEquipmentManagerComponent::ResolveEquipPlan(Configs, States, ReqB, RejectReason);
			TestTrue(TEXT("PlanB succeeds"), PlanB.IsSet());
			if (PlanB.IsSet())
			{
				TestEqual(TEXT("PlanB resolves to alternate PointLeft"), PlanB->ResolvedWieldingPoint, PointLeft());
				TestEqual(TEXT("PlanB has no conflict unequips"), PlanB->Steps.Num(), 1);
				TestEqual(TEXT("PlanB incoming step is Phase 0"), PlanB->Steps[0].PhaseIndex, 0);
			}

			// Now both A (Right, seq 1) and B (Left, seq 2) are Equipped. Equipping 2H Rifle C (Right + Left) conflicts with both.
			States[SlotTagB()] = { InstB, EEquipmentSlotActivation::Equipped, PointLeft(), 0.0f, 0.0, 2 };
			FEquipmentEquipRequest ReqC_Seq{ EEquipmentRequestKind::Equip, SlotTagC(), FGameplayTag(), EEquipmentSwapPolicy::Sequential, 10.0 };
			TOptional<FEquipmentTransitionPlan> PlanC_Seq = UEquipmentManagerComponent::ResolveEquipPlan(Configs, States, ReqC_Seq, RejectReason);
			TestTrue(TEXT("PlanC Sequential succeeds"), PlanC_Seq.IsSet());
			if (PlanC_Seq.IsSet())
			{
				TestEqual(TEXT("PlanC has 2 unequip conflicts + 1 incoming"), PlanC_Seq->Steps.Num(), 3);
				TestEqual(TEXT("Most recently equipped (B, seq 2) unequips first"), PlanC_Seq->Steps[0].SlotTag, SlotTagB());
				TestEqual(TEXT("Older equipped (A, seq 1) unequips second"), PlanC_Seq->Steps[1].SlotTag, SlotTagA());
				TestEqual(TEXT("Conflict 0 is Phase 0"), PlanC_Seq->Steps[0].PhaseIndex, 0);
				TestEqual(TEXT("Conflict 1 is Phase 0"), PlanC_Seq->Steps[1].PhaseIndex, 0);
				TestEqual(TEXT("Incoming 2H rifle is Phase 1 under Sequential"), PlanC_Seq->Steps[2].PhaseIndex, 1);
			}

			// Concurrent policy places incoming in Phase 0 as well.
			FEquipmentEquipRequest ReqC_Conc{ EEquipmentRequestKind::Equip, SlotTagC(), FGameplayTag(), EEquipmentSwapPolicy::Concurrent, 10.0 };
			TOptional<FEquipmentTransitionPlan> PlanC_Conc = UEquipmentManagerComponent::ResolveEquipPlan(Configs, States, ReqC_Conc, RejectReason);
			TestTrue(TEXT("PlanC Concurrent succeeds"), PlanC_Conc.IsSet());
			if (PlanC_Conc.IsSet())
			{
				TestEqual(TEXT("Incoming 2H rifle is Phase 0 under Concurrent"), PlanC_Conc->Steps.Last().PhaseIndex, 0);
			}
		});

		It("computes deterministic interruption durations for Equipping->Unequipping and Unequipping->Equipping", [this]()
		{
			TArray<FEquipmentSlotConfig> Configs;
			Configs.Add({ SlotTagA(), FGameplayTag() });

			UEquipmentDefinition* Def = MakeWieldableDefinition(PointRight(), {}, {}, 1.0f, 0.5f, false);
			UEquipmentInstance* InstA = NewObject<UEquipmentInstance>(GetTransientPackage());
			InstA->InitializeFromDefinition(*Def, SlotTagA());

			// Equipping started at t=10.0 with duration 1.0s; interrupted at t=10.4 -> 40% of 0.5s = 0.2s.
			TMap<FGameplayTag, FEquipmentSlotStateSnapshot> States;
			States.Add(SlotTagA(), { InstA, EEquipmentSlotActivation::Equipping, PointRight(), 1.0f, 10.0, 1 });

			FEquipmentEquipRequest UnequipReq{ EEquipmentRequestKind::Unequip, SlotTagA(), FGameplayTag(), EEquipmentSwapPolicy::Sequential, 10.4 };
			FGameplayTag RejectReason;
			TOptional<FEquipmentTransitionPlan> UnequipPlan = UEquipmentManagerComponent::ResolveEquipPlan(Configs, States, UnequipReq, RejectReason);
			TestTrue(TEXT("Interrupting Equipping succeeds"), UnequipPlan.IsSet());
			if (UnequipPlan.IsSet())
			{
				TestTrue(TEXT("Unequip marked interrupted"), UnequipPlan->Steps[0].bInterrupted);
				TestTrue(TEXT("Unequip duration scaled to 0.2s"), FMath::IsNearlyEqual(UnequipPlan->Steps[0].Duration, 0.2f, 0.001f));
			}

			// Unequipping started at t=20.0 with duration 0.5s; re-equipped at t=20.3 -> 60% of 1.0s = 0.6s.
			States[SlotTagA()] = { InstA, EEquipmentSlotActivation::Unequipping, PointRight(), 0.5f, 20.0, 1 };
			FEquipmentEquipRequest ReequipReq{ EEquipmentRequestKind::Equip, SlotTagA(), FGameplayTag(), EEquipmentSwapPolicy::Sequential, 20.3 };
			TOptional<FEquipmentTransitionPlan> ReequipPlan = UEquipmentManagerComponent::ResolveEquipPlan(Configs, States, ReequipReq, RejectReason);
			TestTrue(TEXT("Re-equipping during Unequipping succeeds"), ReequipPlan.IsSet());
			if (ReequipPlan.IsSet())
			{
				TestTrue(TEXT("Re-equip marked interrupted"), ReequipPlan->Steps[0].bInterrupted);
				TestTrue(TEXT("Re-equip duration scaled to 0.6s"), FMath::IsNearlyEqual(ReequipPlan->Steps[0].Duration, 0.6f, 0.001f));
			}
		});
	});

	Describe("Request identity", [this]()
	{
		It("keeps the shared acknowledgement monotonic across wrap and stale trigger or slot requests", [this]()
		{
			auto* Manager{ MakeSwapManager() };
			auto* Def{ MakeWieldableDefinition(PointRight(), {}, {}, 0.0f, 0.0f, false) };
			auto* Item{ Manager->AddEquipment({ Def, SlotTagA(), false }) };
			Manager->Server_RequestEquip_Implementation(65535, SlotTagA(), Item, {});
			TestEqual(TEXT("Initial high ID accepted"), Manager->GetLastAckedRequestId(), uint16{ 65535 });
			Manager->Server_RequestSetTriggerMode_Implementation(1, Item, Item->GetInstanceSerialId(), 0, 0);
			TestEqual(TEXT("Rejected mode still advances through wrap"), Manager->GetLastAckedRequestId(), uint16{ 1 });
			Manager->Server_RequestUnequip_Implementation(65535, SlotTagA(), Item);
			Manager->Server_RequestSetTriggerMode_Implementation(65534, Item, Item->GetInstanceSerialId(), 0, 0);
			TestEqual(TEXT("Older acknowledgements ignored"), Manager->GetLastAckedRequestId(), uint16{ 1 });
			FEquipmentSlotStateSnapshot State;
			TestTrue(TEXT("Slot state resolves"), Manager->GetEffectiveSlotState(SlotTagA(), State));
			TestEqual(TEXT("Stale unequip ignored"), State.ActivationState, EEquipmentSlotActivation::Equipped);
		});

		It("rejects stale or unresolved client commands without acting on a replacement of the same definition", [this]()
		{
			auto* Manager{ MakeSwapManager() };
			auto* Def{ MakeWieldableDefinition(PointRight(), {}, {}, 0.0f, 0.0f, false) };
			auto* Old{ Manager->AddEquipment({ Def, SlotTagA(), false }) };
			Manager->RemoveEquipment(SlotTagA(), EquipmentTags::RemoveReason_Replaced);
			auto* Current{ Manager->AddEquipment({ Def, SlotTagA(), false }) };
			TestTrue(TEXT("Distinct occupants"), Old && Current && Old != Current);

			Manager->Server_RequestEquip_Implementation(1, SlotTagA(), Old, {});
			TestEqual(TEXT("Stale equip acknowledged"), Manager->GetLastAckedRequestId(), uint16{ 1 });
			Manager->Server_RequestSwapToSlot_Implementation(2, SlotTagA(), Old, {});
			TestEqual(TEXT("Stale swap acknowledged"), Manager->GetLastAckedRequestId(), uint16{ 2 });
			Manager->Server_RequestEquip_Implementation(3, SlotTagA(), nullptr, {});
			TestEqual(TEXT("Unmapped equip acknowledged"), Manager->GetLastAckedRequestId(), uint16{ 3 });
			FEquipmentSlotStateSnapshot State;
			TestTrue(TEXT("Slot state resolves"), Manager->GetEffectiveSlotState(SlotTagA(), State));
			TestEqual(TEXT("No stale equip"), State.ActivationState, EEquipmentSlotActivation::Slotted);
			Manager->Server_RequestEquip_Implementation(4, SlotTagA(), Current, {});
			Manager->Server_RequestUnequip_Implementation(5, SlotTagA(), Old);
			TestEqual(TEXT("Stale unequip acknowledged"), Manager->GetLastAckedRequestId(), uint16{ 5 });
			TestTrue(TEXT("Slot state resolves"), Manager->GetEffectiveSlotState(SlotTagA(), State));
			TestEqual(TEXT("Valid equip survives stale unequip"), State.ActivationState, EEquipmentSlotActivation::Equipped);
			Manager->Server_RequestRemoveEquipment_Implementation(SlotTagA(), Old, EquipmentTags::RemoveReason_Dropped);
			Manager->Server_RequestRemoveEquipment_Implementation(SlotTagA(), nullptr, EquipmentTags::RemoveReason_Dropped);
			TestTrue(TEXT("Replacement survives both removals"), Manager->GetSlotInstance(SlotTagA()) == Current);
			Manager->Server_RequestRemoveEquipment_Implementation(SlotTagA(), Current, EquipmentTags::RemoveReason_Dropped);
			TestNull(TEXT("Matching removal succeeds"), Manager->GetSlotInstance(SlotTagA()));
		});
	});

	Describe("Sequential swap identity", [this]()
	{
		It("keeps independent left and right swaps pending until their own blockers finish", [this]()
		{
			for (const bool bPredicted : { false, true })
			{
				auto* Manager{ UE::Equipment::Tests::MakeTestManager({ SlotTagA(), SlotTagB(), SlotTagC(), SlotTagD() }) };
				auto* Right{ MakeWieldableDefinition(PointRight(), {}, {}, 0.0f, 1.0f, false) };
				auto* Left{ MakeWieldableDefinition(PointLeft(), {}, {}, 0.0f, 1.0f, false) };
				Manager->AddEquipment({ Right, SlotTagA(), true });
				Manager->AddEquipment({ Left, SlotTagB(), true });
				Manager->AddEquipment({ Right, SlotTagC(), false });
				Manager->AddEquipment({ Left, SlotTagD(), false });
				for (const FGameplayTag Slot : { SlotTagC(), SlotTagD() })
				{
					if (bPredicted)
					{
						Manager->SimulatePredictedRequestForTest(EEquipmentRequestKind::Swap, Slot);
					}
					else
					{
						Manager->RequestSwapToSlot(Slot);
					}
				}
				FEquipmentSlotStateSnapshot State;
				Manager->CompleteTransitionForTest(SlotTagA());
				TestTrue(TEXT("Slot state resolves"), Manager->GetEffectiveSlotState(SlotTagC(), State));
				TestEqual(TEXT("First request retained"), State.ActivationState, EEquipmentSlotActivation::Equipped);
				TestTrue(TEXT("Slot state resolves"), Manager->GetEffectiveSlotState(SlotTagD(), State));
				TestEqual(TEXT("Left hand still waiting"), State.ActivationState, EEquipmentSlotActivation::Slotted);
				Manager->CompleteTransitionForTest(SlotTagB());
				TestTrue(TEXT("Slot state resolves"), Manager->GetEffectiveSlotState(SlotTagD(), State));
				TestEqual(TEXT("Second request retained"), State.ActivationState, EEquipmentSlotActivation::Equipped);
			}
		});

		It("lets a nested swap supersede an overlapping two handed request before stow hooks return", [this]()
		{
			for (const bool bPredicted : { false, true })
			{
				for (const auto Policy : { EEquipmentSwapPolicy::Sequential, EEquipmentSwapPolicy::Concurrent })
				{
					auto* Manager{ UE::Equipment::Tests::MakeTestManager({ SlotTagA(), SlotTagB(), SlotTagC() }) };
					Manager->SetSwapPolicyForTest(Policy);
					auto* Outgoing{ MakeWieldableDefinition(PointRight(), {}, {}, 0.0f, 1.0f) };
					auto* Both{ MakeWieldableDefinition(PointLeft(), {}, { PointRight() }, 0.0f, 0.0f, false) };
					auto* Right{ MakeWieldableDefinition(PointRight(), {}, {}, 0.0f, 0.0f, false) };
					Manager->AddEquipment({ Outgoing, SlotTagA(), true });
					Manager->AddEquipment({ Both, SlotTagB(), false });
					Manager->AddEquipment({ Right, SlotTagC(), false });
					const auto Swap{ [&](const FGameplayTag Slot)
					{
						if (bPredicted)
						{
							Manager->SimulatePredictedRequestForTest(EEquipmentRequestKind::Swap, Slot);
						}
						else
						{
							Manager->RequestSwapToSlot(Slot);
						}
					} };
					int32 Reentries{};
					TGuardValue<TFunction<void()>> Hook(Outgoing->Components[0].GetMutable<FTestEquipmentComponent_LifecycleA>().OnUnequipBegin,
						[&]() { ++Reentries; Swap(SlotTagC()); });
					Swap(SlotTagB());
					TestEqual(TEXT("Stow hook ran once"), Reentries, 1);
					FEquipmentSlotStateSnapshot State;
					TestTrue(TEXT("Slot state resolves"), Manager->GetEffectiveSlotState(SlotTagC(), State));
					TestEqual(TEXT("Nested swap respects policy"), State.ActivationState, Policy == EEquipmentSwapPolicy::Sequential
						? EEquipmentSlotActivation::Slotted : EEquipmentSlotActivation::Equipped);
					Manager->CompleteTransitionForTest(SlotTagA());
					TestTrue(TEXT("Slot state resolves"), Manager->GetEffectiveSlotState(SlotTagB(), State));
					TestEqual(TEXT("Superseded target stays stowed"), State.ActivationState, EEquipmentSlotActivation::Slotted);
					TestTrue(TEXT("Slot state resolves"), Manager->GetEffectiveSlotState(SlotTagC(), State));
					TestEqual(TEXT("New target owns the point"), State.ActivationState, EEquipmentSlotActivation::Equipped);
				}
			}
		});

		It("advances a newer queued swap when acknowledgement reveals an already replicated stow", [this]()
		{
			auto* Manager{ MakeSwapManager() };
			auto* Def{ MakeWieldableDefinition(PointRight(), {}, {}, 0.0f, 1.0f, false) };
			auto* Outgoing{ Manager->AddEquipment({ Def, SlotTagA(), true }) };
			Manager->AddEquipment({ Def, SlotTagB(), false });
			const uint16 Stow{ Manager->SimulatePredictedRequestForTest(EEquipmentRequestKind::Unequip, SlotTagA()) };
			const uint16 Swap{ Manager->SimulatePredictedRequestForTest(EEquipmentRequestKind::Swap, SlotTagB()) };
			Manager->SetReplicatedSlotStateForTest(SlotTagA(), { Outgoing, EEquipmentSlotActivation::Slotted });
			TestEqual(TEXT("Waiting on stow overlay"), Manager->QueuedPredictedPhases.Num(), 1);
			Manager->SimulateServerAckForTest(Stow);
			FEquipmentSlotStateSnapshot State;
			uint16 ActiveId{};
			TestTrue(TEXT("Slot state resolves"), Manager->GetEffectiveSlotState(SlotTagB(), State, &ActiveId));
			TestEqual(TEXT("No timer needed"), State.ActivationState, EEquipmentSlotActivation::Equipped);
			TestEqual(TEXT("Newer request retained"), ActiveId, Swap);
			TestTrue(TEXT("Queue drained"), Manager->QueuedPredictedPhases.IsEmpty());
		});

		It("drops a queued prediction when another replicated item takes an additional point", [this]()
		{
			auto* Manager{ UE::Equipment::Tests::MakeTestManager({ SlotTagA(), SlotTagB(), SlotTagC() }) };
			auto* Right{ MakeWieldableDefinition(PointRight(), {}, {}, 0.0f, 1.0f, false) };
			auto* Both{ MakeWieldableDefinition(PointRight(), {}, { PointLeft() }, 0.0f, 0.0f, false) };
			auto* Left{ MakeWieldableDefinition(PointLeft(), {}, {}, 0.0f, 0.0f, false) };
			Manager->AddEquipment({ Right, SlotTagA(), true });
			Manager->AddEquipment({ Both, SlotTagB(), false });
			auto* NewOccupant{ Manager->AddEquipment({ Left, SlotTagC(), false }) };
			Manager->SimulatePredictedRequestForTest(EEquipmentRequestKind::Swap, SlotTagB());
			TestEqual(TEXT("Waiting for right hand"), Manager->QueuedPredictedPhases.Num(), 1);
			Manager->SetReplicatedSlotStateForTest(SlotTagC(), { NewOccupant, EEquipmentSlotActivation::Equipped, PointLeft() });
			Manager->CompleteTransitionForTest(SlotTagA());
			TestTrue(TEXT("No stale phase left"), Manager->QueuedPredictedPhases.IsEmpty());
			TestFalse(TEXT("No overlapping predicted target"), Manager->GetPredictedOverlay().Contains(SlotTagB()));
		});

		It("uses the same two-blocker plan and advancement rules on authority and the predicting owner", [this]()
		{
			for (const bool bPredicted : { false, true })
			{
				auto* Manager{ UE::Equipment::Tests::MakeTestManager({ SlotTagA(), SlotTagB(), SlotTagC() }) };
				auto* Right{ MakeWieldableDefinition(PointRight(), {}, {}, 0.0f, 1.0f, false) };
				auto* Left{ MakeWieldableDefinition(PointLeft(), {}, {}, 0.0f, 1.0f, false) };
				auto* Both{ MakeWieldableDefinition(PointRight(), {}, { PointLeft() }, 0.0f, 0.0f, false) };
				Manager->AddEquipment({ Right, SlotTagA(), true });
				Manager->AddEquipment({ Left, SlotTagB(), true });
				auto* Incoming{ Manager->AddEquipment({ Both, SlotTagC(), false }) };

				FEquipmentEquipRequest Request;
				Request.Kind = EEquipmentRequestKind::Swap;
				Request.SlotTag = SlotTagC();
				Request.SwapPolicy = EEquipmentSwapPolicy::Sequential;
				FGameplayTag Reason;
				const auto Plan{ FEquipmentTransitionPlanner::Resolve(Manager->GetSlotConfigs(),
					Manager->BuildCurrentStateMap(bPredicted), Request, Reason) };
				if (!TestTrue(TEXT("Two stows followed by equip"), Plan.IsSet() && Plan->Steps.Num() == 3))
				{
					return;
				}
				TestTrue(TEXT("Planner preserves target identity"), Plan->Steps.Last().ExpectedInstance.Get() == Incoming);
				TestTrue(TEXT("Equip waits for stows"), Plan->Steps.Last().PhaseIndex == 1);
				uint16 RequestId{};
				if (bPredicted)
				{
					RequestId = Manager->SimulatePredictedRequestForTest(EEquipmentRequestKind::Swap, SlotTagC());
					TestTrue(TEXT("Predicted request issued"), RequestId != 0);
				}
				else
				{
					Manager->RequestSwapToSlot(SlotTagC());
				}
				FEquipmentSlotStateSnapshot State;
				Manager->CompleteTransitionForTest(SlotTagB());
				TestTrue(TEXT("Slot state resolves"), Manager->GetEffectiveSlotState(SlotTagC(), State));
				TestEqual(TEXT("First completion still blocked"), State.ActivationState, EEquipmentSlotActivation::Slotted);
				Manager->CompleteTransitionForTest(SlotTagA());
				TestTrue(TEXT("Slot state resolves"), Manager->GetEffectiveSlotState(SlotTagC(), State));
				TestEqual(TEXT("Last completion immediately equips"), State.ActivationState, EEquipmentSlotActivation::Equipped);
				if (bPredicted)
				{
					Manager->SimulateServerAckForTest(RequestId);
					TestTrue(TEXT("Acknowledgement clears all three overlays"), Manager->GetPredictedOverlay().IsEmpty());
					TestTrue(TEXT("Slot state resolves"), Manager->GetEffectiveSlotState(SlotTagC(), State));
					TestEqual(TEXT("Replication remains authoritative"), State.ActivationState, EEquipmentSlotActivation::Slotted);
				}
			}
		});

		It("ignores stale timer callbacks while a replacement is equipping", [this]()
		{
			UEquipmentManagerComponent* Manager{ MakeSwapManager() };
			UEquipmentDefinition* Def{ MakeWieldableDefinition(PointRight(), {}, {}, 1.0f, 0.0f, false) };
			UEquipmentInstance* First{ Manager->AddEquipment({ Def, SlotTagA(), true }) };
			TestTrue(TEXT("Remove original during equip"), Manager->UnslotInstanceInternal(SlotTagA(), EquipmentTags::RemoveReason_Replaced));
			TestNotNull(TEXT("Replacement equipping"), Manager->AddEquipment({ Def, SlotTagA(), true }));
			Manager->OnAuthorityTransitionTimerExpired(SlotTagA(), First);
			FEquipmentSlotStateSnapshot State;
			TestTrue(TEXT("Slot state resolves"), Manager->GetEffectiveSlotState(SlotTagA(), State));
			TestEqual(TEXT("Stale authority timer ignored"), State.ActivationState, EEquipmentSlotActivation::Equipping);

			Manager->CompleteTransitionForTest(SlotTagA());
			Manager->RequestUnequipSlot(SlotTagA());
			const uint16 RequestId{ Manager->SimulatePredictedRequestForTest(EEquipmentRequestKind::Equip, SlotTagA()) };
			TestTrue(TEXT("Replacement predicted"), RequestId != 0);
			Manager->OnPredictedTransitionTimerExpired(SlotTagA(), First, RequestId);
			TestTrue(TEXT("Slot state resolves"), Manager->GetEffectiveSlotState(SlotTagA(), State));
			TestEqual(TEXT("Even a matching request ID cannot bypass identity"), State.ActivationState, EEquipmentSlotActivation::Equipping);
			Manager->CompleteTransitionForTest(SlotTagA());
			TestTrue(TEXT("Slot state resolves"), Manager->GetEffectiveSlotState(SlotTagA(), State));
			TestEqual(TEXT("Valid completion still works"), State.ActivationState, EEquipmentSlotActivation::Equipped);
		});

		It("drops queued equips when the authority removes or replaces the target", [this]()
		{
			for (const bool bReplace : { false, true })
			{
				UEquipmentManagerComponent* Manager{ MakeSwapManager() };
				UEquipmentDefinition* Def{ MakeWieldableDefinition(PointRight(), {}, {}, 0.0f, 1.0f, false) };
				TestNotNull(TEXT("Outgoing equipped"), Manager->AddEquipment({ Def, SlotTagA(), true }));
				TestNotNull(TEXT("Incoming slotted"), Manager->AddEquipment({ Def, SlotTagB(), false }));
				Manager->RequestSwapToSlot(SlotTagB());
				FEquipmentSlotStateSnapshot State;
				TestTrue(TEXT("Slot state resolves"), Manager->GetEffectiveSlotState(SlotTagA(), State));
				TestEqual(TEXT("Swap waiting on outgoing item"), State.ActivationState, EEquipmentSlotActivation::Unequipping);

				TestTrue(TEXT("Remove queued target"), Manager->UnslotInstanceInternal(SlotTagB(), EquipmentTags::RemoveReason_Replaced));
				if (bReplace)
				{
					TestNotNull(TEXT("Replacement slotted"), Manager->AddEquipment({ Def, SlotTagB(), false }));
				}
				Manager->CompleteTransitionForTest(SlotTagA());
				TestTrue(TEXT("Slot state resolves"), Manager->GetEffectiveSlotState(SlotTagB(), State));
				TestEqual(TEXT("Old swap does not activate this slot"), State.ActivationState,
					bReplace ? EEquipmentSlotActivation::Slotted : EEquipmentSlotActivation::Empty);
				TestFalse(TEXT("No point claimed"), State.ActiveWieldingPoint.IsValid());
			}
		});

		It("honors the original target but discards queued and active predictions on replicated replacement", [this]()
		{
			UEquipmentManagerComponent* Manager{ MakeSwapManager() };
			UEquipmentDefinition* Def{ MakeWieldableDefinition(PointRight(), {}, {}, 0.5f, 1.0f, false) };
			Manager->AddEquipment({ Def, SlotTagA(), true });
			Manager->CompleteTransitionForTest(SlotTagA());
			UEquipmentInstance* Original{ Manager->AddEquipment({ Def, SlotTagB(), false }) };
			UEquipmentInstance* Replacement{ NewObject<UEquipmentInstance>(Manager) };
			Replacement->InitializeFromDefinition(*Def, SlotTagB());
			const uint16 First{ Manager->SimulatePredictedRequestForTest(EEquipmentRequestKind::Swap, SlotTagB()) };
			TestTrue(TEXT("Predicted swap started"), First != 0);
			Manager->SetReplicatedSlotStateForTest(SlotTagB(), { Replacement, EEquipmentSlotActivation::Slotted });
			Manager->CompleteTransitionForTest(SlotTagA());
			TestFalse(TEXT("Replacement inherits no queued equip"), Manager->GetPredictedOverlay().Contains(SlotTagB()));

			Manager->SimulateServerAckForTest(First);
			TestTrue(TEXT("Fresh swap requested"), Manager->SimulatePredictedRequestForTest(EEquipmentRequestKind::Swap, SlotTagB()) != 0);
			Manager->CompleteTransitionForTest(SlotTagA());
			FEquipmentSlotStateSnapshot State;
			TestTrue(TEXT("Slot state resolves"), Manager->GetEffectiveSlotState(SlotTagB(), State));
			TestEqual(TEXT("Unchanged target starts equipping"), State.ActivationState, EEquipmentSlotActivation::Equipping);
			Manager->SetReplicatedSlotStateForTest(SlotTagB(), { Original, EEquipmentSlotActivation::Slotted });
			TestFalse(TEXT("No stale overlay before acknowledgement"), Manager->GetPredictedOverlay().Contains(SlotTagB()));
			TestEqual(TEXT("New replicated occupant is visible"), Manager->GetSlotInstance(SlotTagB()), Original);
		});
	});

	Describe("ApplyEffectiveSlotState", [this]()
	{
		It("keeps the original global system through teardown and refreshes before the next slot", [this]()
		{
			auto* Registry{ UE::Equipment::Tests::MakeTestRegistry() };
			auto* Manager{ UE::Equipment::Tests::MakeTestManager({ SlotTagA() }, Registry) };
			auto* Def{ MakeWieldableDefinition(PointRight(), {}, {}, 0.0f, 0.0f) };
			auto* Item{ NewObject<UEquipmentInstance>(Manager) };
			Item->SetGlobalSystemRegistryOverride(Registry);
			Item->InitializeFromDefinition(*Def, SlotTagA());
			const auto* Original{ GetDefault<UTestEquipmentGlobalSystem_LifecycleA>() };
			const auto* Replacement{ GetDefault<UTestEquipmentGlobalSystem_Manual>() };
			TestTrue(TEXT("Manual-only global system excluded"), Item->GetResolvedGlobalSystem(0) == Original);
			TestTrue(TEXT("Slot original"), Manager->SlotInstanceInternal(SlotTagA(), Item));
			Registry->RegisterGlobalSystem(Replacement);
			Registry->RebuildRegistry();
			TestTrue(TEXT("New lookups prefer manual candidate"),
				Registry->FindGlobalSystemFor(FTestEquipmentComponent_LifecycleA::StaticStruct()) == Replacement);
			TestTrue(TEXT("Live slot stays bound"), Item->GetResolvedGlobalSystem(0) == Original);
			auto& Hooks{ UE::Equipment::Tests::GRecordedHooks };
			Hooks.Reset();
			TestTrue(TEXT("Unslot original"), Manager->UnslotInstanceInternal(SlotTagA(), EquipmentTags::RemoveReason_Dropped));
			TestTrue(TEXT("Original global system received reverse teardown"), Hooks.Num() == 2
				&& Hooks.Last().ComponentIndex == 0 && Hooks.Last().HookName == FName(TEXT("OnUnslotted")));
			TestTrue(TEXT("Idle cache refreshes"), Item->GetResolvedGlobalSystem(0) == Replacement);
			TestTrue(TEXT("Slot replacement"), Manager->SlotInstanceInternal(SlotTagA(), Item));
			Registry->UnregisterGlobalSystem(Replacement);
			TestTrue(TEXT("Removal preserves active manual global system"), Item->GetResolvedGlobalSystem(0) == Replacement);
			Manager->UnslotInstanceInternal(SlotTagA(), EquipmentTags::RemoveReason_Dropped);
			TestTrue(TEXT("Restores discovered candidate"), Item->GetResolvedGlobalSystem(0) == Original);
			Hooks.Reset();
		});

		It("dispatches forward/reverse component hooks, handles synthesis, zero-duration collapse, and prediction rollback", [this]()
		{
			UE::Equipment::Tests::GRecordedHooks.Reset();

			auto* Registry{ UE::Equipment::Tests::MakeTestRegistry() };
			auto* Manager{ UE::Equipment::Tests::MakeTestManager({ SlotTagA() }, Registry) };
			Manager->SetWorldTimeOverrideForTest(100.0);

			// Zero-duration definition collapses instantly while dispatching both OnEquipBegin and OnEquipped.
			UEquipmentDefinition* InstantDef = MakeWieldableDefinition(PointRight(), {}, {}, 0.0f, 0.0f, true);
			UEquipmentInstance* Inst = NewObject<UEquipmentInstance>(Manager);
			Inst->SetGlobalSystemRegistryOverride(Registry);
			Inst->InitializeFromDefinition(*InstantDef, SlotTagA());

			TestTrue(TEXT("SlotInstanceInternal succeeds"), Manager->SlotInstanceInternal(SlotTagA(), Inst));
			TestEqual(TEXT("Slotted fires forward: 0 then 1"), UE::Equipment::Tests::GRecordedHooks.Num(), 2);
			if (UE::Equipment::Tests::GRecordedHooks.Num() == 2)
			{
				TestEqual(TEXT("First OnSlotted comp 0"), UE::Equipment::Tests::GRecordedHooks[0].ComponentIndex, 0);
				TestEqual(TEXT("Second OnSlotted comp 1"), UE::Equipment::Tests::GRecordedHooks[1].ComponentIndex, 1);
			}

			UE::Equipment::Tests::GRecordedHooks.Reset();
			Manager->RequestEquipSlot(SlotTagA());

			// Zero-duration equip should fire OnEquipBegin (0,1) then OnEquipped (0,1) and end at Equipped.
			TestEqual(TEXT("Instant equip fires 4 hooks"), UE::Equipment::Tests::GRecordedHooks.Num(), 4);
			if (UE::Equipment::Tests::GRecordedHooks.Num() == 4)
			{
				TestEqual(TEXT("Hook 0"), UE::Equipment::Tests::GRecordedHooks[0].HookName, FName(TEXT("OnEquipBegin")));
				TestEqual(TEXT("Hook 2"), UE::Equipment::Tests::GRecordedHooks[2].HookName, FName(TEXT("OnEquipped")));
			}
			TestTrue(TEXT("Instance is ready for use"), Inst->IsReadyForUse(0.0f));

			// Unslot reverses component order (1 then 0).
			UE::Equipment::Tests::GRecordedHooks.Reset();
			TestTrue(TEXT("Unslot succeeds"), Manager->UnslotInstanceInternal(SlotTagA(), EquipmentTags::RemoveReason_Dropped));
			TestEqual(TEXT("Unslot teardown fires 6 hooks (UnequipBegin, Unequipped, Unslotted x2)"), UE::Equipment::Tests::GRecordedHooks.Num(), 6);
			if (UE::Equipment::Tests::GRecordedHooks.Num() == 6)
			{
				TestEqual(TEXT("Reverse order starts at comp 1"), UE::Equipment::Tests::GRecordedHooks[0].ComponentIndex, 1);
				TestEqual(TEXT("Reverse order then comp 0"), UE::Equipment::Tests::GRecordedHooks[1].ComponentIndex, 0);
				TestEqual(TEXT("RemoveReason propagated"), UE::Equipment::Tests::GRecordedHooks[4].RemoveReason, EquipmentTags::RemoveReason_Dropped.GetTag());
				TestTrue(TEXT("Synthesized flag set on direct teardown"), EnumHasAnyFlags(UE::Equipment::Tests::GRecordedHooks[0].Flags, EEquipmentTransitionFlags::Synthesized));
			}

			// Test client prediction + rejection rollback on a non-zero-duration item.
			UE::Equipment::Tests::GRecordedHooks.Reset();
			UEquipmentDefinition* TimedDef = MakeWieldableDefinition(PointRight(), {}, {}, 0.5f, 0.5f, true);
			UEquipmentInstance* TimedInst = NewObject<UEquipmentInstance>(Manager);
			TimedInst->SetGlobalSystemRegistryOverride(Registry);
			TimedInst->InitializeFromDefinition(*TimedDef, SlotTagA());
			Manager->SetReplicatedSlotStateForTest(SlotTagA(), { TimedInst, EEquipmentSlotActivation::Slotted, FGameplayTag(), 0.0f, 0.0, 0 });

			UE::Equipment::Tests::GRecordedHooks.Reset();
			const uint16 ReqId = Manager->SimulatePredictedRequestForTest(EEquipmentRequestKind::Equip, SlotTagA());
			TestTrue(TEXT("Predicted request allocated non-zero RequestId"), ReqId != 0);
			TestEqual(TEXT("Predicted OnEquipBegin fired"), UE::Equipment::Tests::GRecordedHooks.Num(), 2);
			if (UE::Equipment::Tests::GRecordedHooks.Num() == 2)
			{
				TestTrue(TEXT("Predicted flag present"), EnumHasAnyFlags(UE::Equipment::Tests::GRecordedHooks[0].Flags, EEquipmentTransitionFlags::Predicted));
			}

			// Server rejects -> rolls back Equipping -> Slotted in reverse order with Rollback flag.
			UE::Equipment::Tests::GRecordedHooks.Reset();
			Manager->SimulateServerRejectForTest(ReqId, EquipmentTags::RejectReason_Blocked);
			TestTrue(TEXT("LastRejection recorded"), Manager->GetLastRejection().IsSet());
			TestEqual(TEXT("Rollback fires OnUnequipBegin + OnUnequipped in reverse"), UE::Equipment::Tests::GRecordedHooks.Num(), 4);
			if (UE::Equipment::Tests::GRecordedHooks.Num() == 4)
			{
				TestEqual(TEXT("Rollback 0"), UE::Equipment::Tests::GRecordedHooks[0].HookName, FName(TEXT("OnUnequipBegin")));
				TestTrue(TEXT("Rollback flag set"), EnumHasAnyFlags(UE::Equipment::Tests::GRecordedHooks[0].Flags, EEquipmentTransitionFlags::Rollback));
				TestEqual(TEXT("Rollback reverse order comp 1 first"), UE::Equipment::Tests::GRecordedHooks[0].ComponentIndex, 1);
			}
		});
	});

#if WITH_GAMEPLAY_DEBUGGER
	Describe("DebugData", [this]()
	{
		It("builds missing manager, empty slots, closed readiness gate, and truncated component info", [this]()
		{
			APawn* Pawn = NewObject<APawn>(GetTransientPackage());
			FEquipmentDebugOptions Options;
			FEquipmentDebugRepData OutData;

			// 1. Missing manager
			FGameplayDebuggerCategory_Equipment::BuildEquipmentDebugData(nullptr, Pawn, /*bIsServerView=*/true, Options, OutData);
			TestFalse(TEXT("Missing manager flagged"), OutData.bHasManager);
			TestEqual(TEXT("Actor name recorded"), OutData.MissingManagerActorName, Pawn->GetName());

			// 2. Empty slot + readiness gate closed + truncation
			UEquipmentManagerComponent* Manager = NewObject<UEquipmentManagerComponent>(Pawn);
			Manager->SetSlotConfigsForTest({ { SlotTagA(), FGameplayTag() }, { SlotTagB(), FGameplayTag() } });

			UEquipmentInstance* UnreadyInst = NewObject<UEquipmentInstance>(Manager);
			Manager->SetReplicatedSlotStateForTest(SlotTagA(), { UnreadyInst, EEquipmentSlotActivation::Slotted, FGameplayTag(), 0.0f, 0.0, 0 });

			UEquipmentDefinition* LongDebugDef = NewObject<UEquipmentDefinition>(GetTransientPackage());
			LongDebugDef->Components.AddDefaulted_GetRef().InitializeAs<FTestEquipmentComponent_LongDebug>();

			UEquipmentInstance* ReadyInst = NewObject<UEquipmentInstance>(Manager);
			ReadyInst->InitializeFromDefinition(*LongDebugDef, SlotTagB());
			Manager->SetReplicatedSlotStateForTest(SlotTagB(), { ReadyInst, EEquipmentSlotActivation::Equipped, PointRight(), 0.0f, 0.0, 1 });

			Options.bShowComponentDetails = true;
			Options.MaxComponentInfoChars = 64;
			FGameplayDebuggerCategory_Equipment::BuildEquipmentDebugData(Manager, Pawn, /*bIsServerView=*/false, Options, OutData);

			TestTrue(TEXT("Manager found"), OutData.bHasManager);
			TestEqual(TEXT("Both slots included"), OutData.Slots.Num(), 2);
			if (OutData.Slots.Num() == 2)
			{
				TestTrue(TEXT("Slot A has instance"), OutData.Slots[0].bHasInstance);
				TestFalse(TEXT("Slot A readiness gate closed"), OutData.Slots[0].bReadinessGateOpen);

				TestTrue(TEXT("Slot B readiness gate open"), OutData.Slots[1].bReadinessGateOpen);
				TestEqual(TEXT("Slot B has 1 component debug entry"), OutData.Slots[1].Components.Num(), 1);
				if (OutData.Slots[1].Components.Num() == 1)
				{
					const FEquipmentComponentDebugData& Details{ OutData.Slots[1].Components[0] };
					TestFalse(TEXT("No registered handler for data-only component"), Details.bHasGlobalSystem);
					TestFalse(TEXT("Debugger distinguishes data-only from a missing handler"), Details.bRequiresGlobalSystem);
					const FString& Info{ Details.ComponentInfo };
					TestTrue(TEXT("Truncated info ends with ellipsis tag"), Info.EndsWith(TEXT("{grey}…")));
					TestTrue(TEXT("Truncated info respects limit"), Info.Len() <= 64 + 10);
				}
			}
		});
	});
#endif // WITH_GAMEPLAY_DEBUGGER
}

#endif // WITH_DEV_AUTOMATION_TESTS
