#if WITH_DEV_AUTOMATION_TESTS

#include "EquipmentAttachmentTypes.h"
#include "EquipmentCoreTestTypes.h"
#include "EquipmentGlobalSystemRegistry.h"
#include "EquipmentShot.h"
#include "Tests/EquipmentTestAccess.h"
#include "Tests/EquipmentTestManager.h"
#include "EquipmentDefinition.h"
#include "EquipmentGameplayTags.h"
#include "EquipmentInstance.h"
#include "EquipmentLoadoutTypes.h"
#include "EquipmentManagerComponent.h"
#include "EquipmentSlotTypes.h"
#include "EquipmentStatTypes.h"
#include "GameFramework/Pawn.h"
#include "Misc/AutomationTest.h"
#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEquipmentTreeTest, "Equipment.Core.Attachments",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEquipmentTreeTest::RunTest(const FString& Parameters)
{
	using namespace EquipmentTags;
	const FGameplayTag TestSlot{ RemoveReason_Dropped };
	auto* Registry{ UE::Equipment::Tests::MakeTestRegistry() };
	Registry->RegisterGlobalSystem(GetDefault<UTestEquipmentTraceProvider>());
	auto* Manager{ UE::Equipment::Tests::MakeTestManager({ TestSlot }, Registry) };
	const auto MakePart{ [&](EEquipmentPartRole Role)
	{
		auto* Def{ NewObject<UEquipmentDefinition>(GetTransientPackage()) };
		Def->PartRole = Role;
		Manager->RegisterDefinitionForTest(Def);
		return Def;
	} };
	const auto Mount{ [](UEquipmentDefinition* Parent, FGameplayTag Tag, UEquipmentDefinition* Default)
	{
		auto& Config{ Parent->AttachmentSlots.AddDefaulted_GetRef() };
		Config.SlotTag = Tag;
		Config.DefaultPart = Default;
	} };
	auto* Rifle{ MakePart(EEquipmentPartRole::RootOrStandalone) };
	auto* Standard{ MakePart(EEquipmentPartRole::HostModifier) };
	auto* Long{ MakePart(EEquipmentPartRole::HostModifier) };
	auto* Suppressor{ MakePart(EEquipmentPartRole::HostModifier) };
	auto* Launcher{ MakePart(EEquipmentPartRole::IndependentSubEquipment) };
	Mount(Rifle, AttachSlot_Barrel, Standard);
	Mount(Standard, AttachSlot_Muzzle, Suppressor);
	Mount(Long, AttachSlot_Muzzle, nullptr);
	Mount(Rifle, AttachSlot_Underbarrel, Launcher);

	Rifle->Components.AddDefaulted_GetRef().InitializeAs<FTestEquipmentComponent_Base>().ConfigValue = 3;
	auto& Invalid{ Standard->Components.AddDefaulted_GetRef().InitializeAs<FTestEquipmentComponent_Derived>() };
	Invalid.bOverridesHostComponent = true;
	Invalid.OverridePriority = 10;
	Invalid.ConfigValue = -1;
	Suppressor->Components.AddDefaulted_GetRef().InitializeAs<FTestEquipmentComponent_LifecycleA>();
	auto& Valid{ Suppressor->Components.AddDefaulted_GetRef().InitializeAs<FTestEquipmentComponent_Base>() };
	Valid.bOverridesHostComponent = true;
	Valid.ConfigValue = 6;
	Long->Components.AddDefaulted_GetRef().InitializeAs<FTestEquipmentComponent_NoState>();
	Launcher->Components.AddDefaulted_GetRef().InitializeAs<FTestEquipmentComponent_Base>().ConfigValue = 9;

	auto* Replica{ NewObject<UEquipmentInstance>(Manager) };
	Replica->ResolveDefinitionForClient(Long);
	TestFalse(TEXT("An empty manifest alone is insufficient"), Replica->IsClientReady());
	bool bWarmOnReady{};
	const auto Ready{ Replica->OnReadinessChanged.AddLambda([&](UEquipmentInstance& Item, EEquipmentReadinessState)
	{
		bWarmOnReady = Item.IsClientReady() && FEquipmentTestAccess::HasPartitionCache(Item)
			&& Item.FindEffectiveComponentInPartition<FTestEquipmentComponent_NoState>() != nullptr;
	}) };
	Replica->InstanceSerialId = 101;
	Replica->TopologyManifest.bTopologyInitialized = true;
	Replica->TopologyManifest.TopologyRevision = 1;
	Replica->TopologyManifest.ExpectedNodeSerials = { 101 };
	Replica->TopologyManifest.TopologyDigest = Replica->Topology.Digest(101, Long->GetPrimaryAssetId());
	Replica->OnRep_TopologyManifest();
	Replica->OnReadinessChanged.Remove(Ready);
	TestTrue(TEXT("Delayed replica publishes readiness with its index already populated"), bWarmOnReady);
	auto* Root{ Manager->AddEquipment({ Rifle, TestSlot, false }) };
	if (!TestNotNull(TEXT("Default tree"), Root))
	{
		return false;
	}
	auto* Old{ Root->FindAttachedPart(AttachSlot_Barrel) };
	auto* Tip{ Old ? Old->FindAttachedPart(AttachSlot_Muzzle) : nullptr };
	if (!TestNotNull(TEXT("Nested muzzle"), Tip))
	{
		return false;
	}
	TestTrue(TEXT("Nested live slot"), Manager->IsInstanceAttachedToLiveSlot(Tip));
	TestTrue(TEXT("Initial tree cache is warm"), FEquipmentTestAccess::HasPartitionCache(*Root));
	const auto Walks{ FEquipmentTestAccess::TreeWalks(*Root) };
	const auto* Effective{ Root->FindEffectiveComponentInPartition<FTestEquipmentComponent_Base>() };
	TestTrue(TEXT("Base lookup selects a higher priority derived override"), Effective == &Invalid);
	const auto Candidates{ Root->GetPartitionCandidates(FTestEquipmentComponent_Base::StaticStruct()) };
	TestTrue(TEXT("Depth order includes derived components but excludes independent modules"), Candidates.Num() == 3
		&& Candidates[0].Source.Get() == Tip && Candidates[1].Source.Get() == Old && Candidates[2].Source.Get() == Root);
	FEquipmentProjectileTraceParams Trace;
	TestTrue(TEXT("Rejected high-priority provider falls back to the deeper valid provider"),
		Tip->QueryProjectileTraceParams(Trace) && Trace.ProbeRadiusCm == 6.f);
	TestEqual(TEXT("Effective component and trace lookups do not walk the tree"), FEquipmentTestAccess::TreeWalks(*Root), Walks);
	auto* Independent{ Root->FindAttachedPart(AttachSlot_Underbarrel) };
	TestTrue(TEXT("Independent partition owns a separate trace"), Independent
		&& Independent->QueryProjectileTraceParams(Trace) && Trace.ProbeRadiusCm == 9.f);
	auto* Idle{ NewObject<UEquipmentInstance>() };
	Idle->SetGlobalSystemRegistryOverride(Registry);
	Idle->InitializeFromDefinition(*Rifle);
	TestTrue(TEXT("Idle instance discovers trace provider"), Idle->QueryProjectileTraceParams(Trace));
	Registry->UnregisterGlobalSystem(GetDefault<UTestEquipmentTraceProvider>());
	TestTrue(TEXT("Live partition keeps its pinned provider"), Root->QueryProjectileTraceParams(Trace));
	TestFalse(TEXT("Idle partition refreshes capabilities"), Idle->QueryProjectileTraceParams(Trace));
	Registry->RegisterGlobalSystem(GetDefault<UTestEquipmentTraceProvider>());
	TestTrue(TEXT("Manager identity"), Root->InstanceSerialId > 0 && Root->InstanceSerialId != Tip->InstanceSerialId);
	TestTrue(TEXT("Only slot root is network-addressable"), Root->IsSupportedForNetworking()
		&& !Old->IsSupportedForNetworking() && !Tip->IsSupportedForNetworking() && !Independent->IsSupportedForNetworking());
	TestEqual(TEXT("All state rows are on root"), Root->GetReplicatedStates().Num(), 4);
	TestTrue(TEXT("Independent shot state"), Root->ChildPartitionShotStates.Items.Num() == 1);
	Independent->NotifyShotFired();
	TestEqual(TEXT("Independent shots write through"), Root->ChildPartitionShotStates.Items[0].State.Sequence, 1);
	const auto OldSerials{ Root->TopologyManifest.ExpectedNodeSerials };
	Root->TopologyManifest.ExpectedNodeSerials[0] = MAX_int32;
	Root->EvaluateReadinessGate();
	TestFalse(TEXT("Manifest first blocks"), Root->IsClientReady());
	TestFalse(TEXT("Partial topology cannot expose a stale index"), FEquipmentTestAccess::HasPartitionCache(*Root));
	TestFalse(TEXT("Independent modules cannot use partial geometry"), Independent && Independent->QueryProjectileTraceParams(Trace));
	Root->TopologyManifest.ExpectedNodeSerials = OldSerials;
	Root->EvaluateReadinessGate();
	FEquipmentAttachPartParams Replace;
	Replace.ParentInstance = Root;
	Replace.AttachSlotTag = AttachSlot_Barrel;
	Replace.Definition = Long;
	auto& Hooks{ UE::Equipment::Tests::GRecordedHooks };
	Hooks.Reset();
	auto* New{ Manager->AttachPartToEquipment(Replace) };
	if (!TestNotNull(TEXT("Replace barrel"), New))
	{
		return false;
	}
	TestTrue(TEXT("Same host only rebinds the parent"), Hooks.Num() == 1 && Hooks[0].HookName == TEXT("OnParentAttachmentChanged"));
	TestTrue(TEXT("Same suppressor retained"), Tip->GetParentInstance() == New);
	TestTrue(TEXT("Replacement drops the old override but keeps the transferred suppressor"),
		Root->FindEffectiveComponentInPartition<FTestEquipmentComponent_Base>() == &Valid);
	TestFalse(TEXT("Replaced part no longer live"), Manager->IsInstanceAttachedToLiveSlot(Old));
	const auto CurrentSerials{ Root->TopologyManifest.ExpectedNodeSerials };
	Root->TopologyManifest.ExpectedNodeSerials = OldSerials;
	Root->EvaluateReadinessGate();
	TestFalse(TEXT("FastArray first blocks"), Root->IsClientReady());
	Root->TopologyManifest.ExpectedNodeSerials = CurrentSerials;
	Root->Topology.Items.Swap(0, 1);
	Root->OnRep_TopologyManifest();
	TArray<FGameplayTag> Order;
	Root->ForEachTreeNodeCanonical([&](UEquipmentInstance& Node, int32) { Order.Add(Node.GetAttachedSlotTag()); });
	TestTrue(TEXT("Canonical barrel first"), Order.Num() == 4 && Order[1] == AttachSlot_Barrel && Order[2] == AttachSlot_Muzzle);
	const auto Snapshot{ Manager->CaptureLoadoutSnapshot() };
	Manager->ApplyLoadoutSnapshot(Snapshot);
	auto* Restored{ Manager->GetSlotInstance(TestSlot) };
	TestTrue(TEXT("Direct restore"), Restored && Restored != Root && Restored->FindAttachedPart(AttachSlot_Barrel)
		&& Restored->FindAttachedPart(AttachSlot_Barrel)->FindAttachedPart(AttachSlot_Muzzle));
	TestTrue(TEXT("Restoration compiles before the first query"), Restored && FEquipmentTestAccess::HasPartitionCache(*Restored)
		&& Restored->QueryProjectileTraceParams(Trace) && Trace.ProbeRadiusCm == 6.f);
	auto* IndependentBarrel{ MakePart(EEquipmentPartRole::IndependentSubEquipment) };
	Mount(IndependentBarrel, AttachSlot_Muzzle, nullptr);
	Hooks.Reset();
	auto* Moved{ Manager->AttachPartToEquipment({ Restored, AttachSlot_Barrel, IndependentBarrel }) };
	TestTrue(TEXT("Cross-host transfer preserves node and revalidates once"), Moved && Moved->FindAttachedPart(AttachSlot_Muzzle)
		&& Hooks.Num() == 2 && Hooks.ContainsByPredicate([](const auto& H) { return H.HookName == TEXT("OnExecutionPartitionChanged"); })
		&& Hooks.ContainsByPredicate([](const auto& H) { return H.HookName == TEXT("OnParentAttachmentChanged"); }));
	TestTrue(TEXT("Clear default"), Manager->DetachPartFromEquipment(Restored, AttachSlot_Barrel));
	TestTrue(TEXT("Detachment returns to the host trace"), Restored && Restored->QueryProjectileTraceParams(Trace)
		&& Trace.ProbeRadiusCm == 3.f);
	auto Saved{ Manager->CaptureLoadoutSnapshot() };
	if (TestTrue(TEXT("Captured tree"), Saved.Entries.Num() == 1 && Saved.Entries[0].AttachedParts.Num() == 2))
	{
		TestTrue(TEXT("Explicitly empty persisted"), Saved.Entries[0].AttachedParts[0].bExplicitlyEmpty);
		Manager->ApplyLoadoutSnapshot(Saved);
		TestNull(TEXT("Default stays empty"), Manager->GetSlotInstance(TestSlot)->FindAttachedPart(AttachSlot_Barrel));
	}
	// Simulate two packet orders with an asynchronous definition gap between revisions 11 and 12.
	for (bool bStateFirst : { true, false })
	{
		auto* Peer{ UE::Equipment::Tests::MakeTestManager({ TestSlot }, Registry) };
		Peer->RegisterDefinitionForTest(Rifle);
		Peer->RegisterDefinitionForTest(Launcher);
		Peer->SetSimulatePredictingClientForTest(true);
		auto* Client{ NewObject<UEquipmentInstance>(Peer) };
		Client->InstanceSerialId = 1;
		Client->DefinitionId = Rifle->GetPrimaryAssetId();
		Peer->SetReplicatedSlotStateForTest(TestSlot, { Client, EEquipmentSlotActivation::Slotted });
		auto& Manifest{ Client->TopologyManifest };
		auto& Rows{ Client->ReplicatedStates };
		auto& Shots{ Client->ChildPartitionShotStates };
		const auto AddState{ [&](int32 Serial, uint32 Revision)
		{
			auto& Row{ Rows.Items.AddDefaulted_GetRef() };
			Row.NodeSerialId = Serial;
			Row.IntroducedTopologyRevision = Revision;
			Row.ComponentIndex = 0;
			Row.State.InitializeAs<FTestEquipmentRepState>().Counter = Serial;
			Row.PostReplicatedAdd(Rows);
			Row.PostReplicatedChange(Rows);
		} };
		const auto AddModule{ [&](int32 Serial, uint32 Revision)
		{
			auto& T{ Client->Topology.Items.AddDefaulted_GetRef() };
			T.NodeSerialId = Serial;
			T.ParentSerialId = 1;
			T.DefinitionId = Launcher->GetPrimaryAssetId();
			T.AttachSlotTag = AttachSlot_Underbarrel;
			T.RowRevision = Revision;
			auto& Shot{ Shots.Items.AddDefaulted_GetRef() };
			Shot.NodeSerialId = Serial;
			Shot.IntroducedTopologyRevision = Revision;
			Shot.State.Sequence = Serial;
			Shot.PostReplicatedAdd(Shots);
		} };
		const auto Commit{ [&](uint32 Revision, int32 Child)
		{
			Manifest.bTopologyInitialized = true;
			Manifest.TopologyRevision = Revision;
			Manifest.TopologyDigest = Client->Topology.Digest(1, Client->DefinitionId);
			Manifest.ExpectedNodeSerials = { 1 };
			if (Child) { Manifest.ExpectedNodeSerials.Add(Child); }
			Client->OnRep_TopologyManifest();
		} };
		AddState(1, 1);
		AddState(9, 10);
		AddState(10, 12);
		Commit(11, 0);
		TestTrue(TEXT("Superseded child is finalized"), Client->FinalizedRemovedNodeSerials.Contains(9));
		AddState(8, 10);
		Client->FinishReceivingState();
		TestTrue(TEXT("Late past state needs no subsequent manifest"), Client->FinalizedRemovedNodeSerials.Contains(8)
			&& !Client->PendingClientStateNotifications.Contains({ 8, 0 }));
		TestTrue(TEXT("Future state survives older commit"), !Client->FinalizedRemovedNodeSerials.Contains(10)
			&& Client->PendingClientStateNotifications.Contains({ 10, 0 }));
		Client->CompleteDefinitionLoad(Client->LoadGeneration - 1, 11, Manifest.TopologyDigest);
		TestTrue(TEXT("Stale callback ignored"), Client->IsClientReady() && !Client->bDefinitionLoadFailed);
		AddModule(10, 12);
		Client->EvaluateReadinessGate();
		TestFalse(TEXT("New topology waits for matching manifest"), Client->IsClientReady());
		Commit(12, 10);
		auto* First{ Client->FindCommittedNodeBySerialId(10) };
		if (!TestNotNull(TEXT("Deferred child committed"), First)) { return false; }
		TestTrue(TEXT("State and shot routed before ready"), First->GetShotState().Sequence == 10
			&& First->GetReplicatedStateView(0).Get<FTestEquipmentRepState>().Counter == 10
			&& !Client->PendingClientStateNotifications.Contains({ 10, 0 }) && First->GetSlotTag() == TestSlot);
		int32 Changes{};
		const auto Observer{ Client->OnActiveModuleChanged.AddLambda([&]() { ++Changes; }) };
		TestTrue(TEXT("Predict module"), Peer->RequestSetActiveModule(Client, AttachSlot_Underbarrel.GetTag()));
		Peer->SimulateServerAckForTest(1);
		TestTrue(TEXT("Generic receipt cannot roll back a pending selection"), Changes == 1 && Client->GetEffectiveActiveModuleInstance() == First);
		Manifest.ActiveModuleSerialId = 10;
		Manifest.ActiveModuleRequestId = 1;
		Client->OnRep_TopologyManifest();
		TestEqual(TEXT("Correlated manifest does not cancel or replay"), Changes, 1);
		int32 Removed{};
		const auto Watch{ First->OnReplicatedStateChanged.AddLambda([&](UEquipmentInstance&, int32) { ++Removed; }) };
		const auto RemoveOld{ [&]()
		{
			const int32 Index{ Rows.Items.IndexOfByPredicate([](const auto& Row) { return Row.NodeSerialId == 10; }) };
			Rows.Items[Index].PreReplicatedRemove(Rows);
			Rows.Items.RemoveAtSwap(Index);
			Rows.RebuildLookup();
			Shots.Items[0].PreReplicatedRemove(Shots);
			Shots.Items.RemoveAt(0);
			Client->FinishReceivingState();
		} };
		if (bStateFirst)
		{
			RemoveOld();
			TestTrue(TEXT("Retained until tree commit"), !Removed && First->GetReplicatedStateView(0).IsValid());
		}
		Client->Topology.Items.Reset();
		AddState(20, 13);
		AddModule(20, 13);
		Manifest.ActiveModuleSerialId = 0;
		Commit(13, 20);
		if (!bStateFirst) { RemoveOld(); }
		TestTrue(TEXT("Replacement at identical path is not the selected module"), Client->GetEffectiveActiveModuleInstance() == Client
			&& Client->FindAttachedPart(AttachSlot_Underbarrel) != First && Changes == 2);
		TestTrue(TEXT("Single removal, both orders"), Removed == 1 && Client->RetainedStates.Items.IsEmpty()
			&& !Client->RetainedShotStates.Contains(10) && Client->FinalizedRemovedNodeSerials.Contains(10));
		First->OnReplicatedStateChanged.Remove(Watch);
		Client->OnActiveModuleChanged.Remove(Observer);
		TestTrue(TEXT("Predict selection before slot removal"), Peer->RequestSetActiveModule(Client, AttachSlot_Underbarrel.GetTag()));
		Peer->SetReplicatedSlotStateForTest(TestSlot, {});
		TestTrue(TEXT("Unslot retires the prediction without a receipt"), Client->GetEffectiveActiveModuleInstance() == Client);
	}
	auto* Slotted{ Manager->GetSlotInstance(TestSlot) };
	auto* OnlySlotted{ MakePart(EEquipmentPartRole::HostModifier) };
	OnlySlotted->Components.AddDefaulted_GetRef().InitializeAs<FTestEquipmentComponent_LifecycleA>();
	TestNotNull(TEXT("Slotted child"), Manager->AttachPartToEquipment({ Slotted, AttachSlot_Barrel, OnlySlotted }));
	Hooks.Reset();
	TestTrue(TEXT("Remove while slotted"), Manager->DetachPartFromEquipment(Slotted, AttachSlot_Barrel));
	TestTrue(TEXT("No synthetic unequip for slotted-only removal"), Hooks.Num() == 1 && Hooks[0].HookName == TEXT("OnUnslotted"));
	Hooks.Reset();
	Slotted->TopologyManifest.TopologyRevision = MAX_uint32;
	Slotted->FinishTopology();
	TestTrue(TEXT("Wrap restamps rows"), Slotted->TopologyManifest.TopologyRevision == 1
		&& Slotted->ReplicatedStates.Items[0].IntroducedTopologyRevision == 1
		&& Slotted->Topology.Items[0].RowRevision == 1 && Slotted->ChildPartitionShotStates.Items[0].IntroducedTopologyRevision == 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEquipmentStatTest, "Equipment.Core.StatAggregator",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEquipmentStatTest::RunTest(const FString& Parameters)
{
	using namespace EquipmentTags;
	auto* Manager{ NewObject<UEquipmentManagerComponent>(NewObject<APawn>(GetTransientPackage())) };
	Manager->SetSlotConfigsForTest({ { RemoveReason_Dropped, {} } });
	auto* Rifle{ NewObject<UEquipmentDefinition>() };
	auto* Launcher{ NewObject<UEquipmentDefinition>() };
	Launcher->PartRole = EEquipmentPartRole::IndependentSubEquipment;
	auto& MountSlot{ Rifle->AttachmentSlots.AddDefaulted_GetRef() };
	MountSlot.SlotTag = AttachSlot_Underbarrel;
	MountSlot.DefaultPart = Launcher;
	auto& Data{ Launcher->Components.AddDefaulted_GetRef() };
	Data.InitializeAs<FEquipmentComponent_StatModifiers>();
	auto& Mods{ Data.GetMutable<FEquipmentComponent_StatModifiers>().Modifiers };
	auto& Rate{ Mods.AddDefaulted_GetRef() };
	Rate.StatTag = Stat_TriggerRate;
	Rate.Operation = EEquipmentStatModOp::Multiply;
	Rate.Value = 1.25f;
	auto& Weight{ Mods.AddDefaulted_GetRef() };
	Weight.StatTag = Stat_EquipDuration;
	Weight.Scope = EEquipmentStatTargetScope::RootEquipment;
	Weight.Value = 2.0f;
	auto* Root{ Manager->AddEquipment({ Rifle, RemoveReason_Dropped, false }) };
	auto* Independent{ Root ? Root->FindAttachedPart(AttachSlot_Underbarrel) : nullptr };
	if (!TestNotNull(TEXT("Independent module"), Independent))
	{
		return false;
	}
	TestEqual(TEXT("Root isolation"), Root->EvaluateStat(Stat_TriggerRate, 600), 600.0f);
	TestEqual(TEXT("Independent rate"), Independent->EvaluateStat(Stat_TriggerRate, 600), 750.0f);
	TestEqual(TEXT("Cross-partition weight"), Root->EvaluateStat(Stat_EquipDuration, 1), 3.0f);
	return true;
}
#endif
