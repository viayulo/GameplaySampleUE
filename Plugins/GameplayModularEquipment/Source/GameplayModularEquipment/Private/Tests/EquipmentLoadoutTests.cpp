#if WITH_DEV_AUTOMATION_TESTS

#include "Tests/EquipmentTestAccess.h"
#include "Containers/Array.h"
#include "EquipmentAttachmentTypes.h"
#include "EquipmentComponent.h"
#include "EquipmentCoreTestTypes.h"
#include "EquipmentDefinition.h"
#include "EquipmentGameplayTags.h"
#include "EquipmentInstance.h"
#include "EquipmentLoadoutTestTypes.h"
#include "EquipmentLoadoutTypes.h"
#include "EquipmentManagerComponent.h"
#include "EquipmentGlobalSystemRegistry.h"
#include "EquipmentSlotTypes.h"
#include "EquipmentTypes.h"
#include "Tests/EquipmentTestManager.h"
#include "Kismet/GameplayStatics.h"
#include "Logging/LogVerbosity.h"
#include "Misc/AutomationTest.h"
#include "StructUtils/InstancedStruct.h"
#include "StructUtils/StructView.h"
#include "Templates/Casts.h"
#include "Templates/Function.h"
#include "Templates/UnrealTemplate.h"
#include "UObject/Class.h"
#include "UObject/NameTypes.h"
#include "UObject/Package.h"
#include "UObject/SoftObjectPath.h"
#include "UObject/UObjectGlobals.h"

#if WITH_EDITOR
#include "Misc/DataValidation.h"
#endif
#if WITH_GAMEPLAY_DEBUGGER
#include "Debug/GameplayDebuggerCategory_Equipment.h"
#endif

BEGIN_DEFINE_SPEC(
	FEquipmentLoadoutSpec,
	"Equipment.Core.Loadout",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ServerContext | EAutomationTestFlags::EngineFilter)

	FGameplayTag SlotTagA() const { return EquipmentTags::RemoveReason_Dropped.GetTag(); }
	FGameplayTag SlotTagB() const { return EquipmentTags::RemoveReason_Consumed.GetTag(); }
	FGameplayTag PointRight() const { return EquipmentTags::RejectReason_InvalidSlot.GetTag(); }

	UEquipmentDefinition* MakePersistentDef(const FGameplayTag AllowedSlot, const bool bIncludeLifecycle = false)
	{
		UEquipmentDefinition* Def = NewObject<UEquipmentDefinition>(GetTransientPackage());
		if (AllowedSlot.IsValid())
		{
			Def->AllowedSlotTags.AddTag(AllowedSlot);
		}
		Def->WieldingRule.bWieldable = true;
		Def->WieldingRule.PreferredWieldingPoint = PointRight();
		Def->WieldingRule.EquipDuration = 0.5f;
		Def->WieldingRule.UnequipDuration = 0.5f;

		Def->Components.AddDefaulted_GetRef().InitializeAs<FTestEquipmentComponent_Persistent>();
		Def->Components.AddDefaulted_GetRef().InitializeAs<FTestEquipmentComponent_NonPersistent>();
		if (bIncludeLifecycle)
		{
			Def->Components.AddDefaulted_GetRef().InitializeAs<FTestEquipmentComponent_LifecycleA>();
		}
		return Def;
	}

	UEquipmentManagerComponent* CreateTestManager(UEquipmentGlobalSystemRegistry* Registry = nullptr)
	{
		auto* Manager{ UE::Equipment::Tests::MakeTestManager({ SlotTagA(), SlotTagB() }, Registry) };
		Manager->SetWorldTimeOverrideForTest(100.0);
		return Manager;
	}

END_DEFINE_SPEC(FEquipmentLoadoutSpec)

void FEquipmentLoadoutSpec::Define()
{
	Describe("Snapshots and Mismatch Handling", [this]()
	{
		It("reports skipped entries, rejected equips and corrupt states while retaining valid items", [this]()
		{
			auto* Manager{ CreateTestManager() };
			auto* Def{ MakePersistentDef(SlotTagA()) };
			Def->WieldingRule.bWieldable = false;
			Manager->RegisterDefinitionForTest(Def);
			auto* Provider{ NewObject<UTestEquipmentLoadoutProvider>(Manager) };
			Provider->ResultToReturn = EEquipmentLoadoutResult::Provided;
			auto& Entries{ Provider->SnapshotToReturn.Entries };
			Entries.Add({ {}, Def->GetPrimaryAssetId() });
			Entries.Add({ SlotTagB(), {} });
			Entries.Add({ SlotTagB(), Def->GetPrimaryAssetId() });
			Entries.Add({ SlotTagA(), Def->GetPrimaryAssetId(), EEquipmentSnapshotActivation::Equipped });
			Entries.Last().States.AddDefaulted();
			Manager->SetLoadoutProvidersForTest({ Provider });
			int32 Completed{ 0 };
			const auto Handle{ Manager->OnLoadoutAppliedNative.AddLambda([&](const FEquipmentLoadoutStatus& Summary)
			{
				++Completed;
				TestEqual(TEXT("Partial status in callback"), Summary.Phase, EEquipmentLoadoutPhase::Partial);
				TestEqual(TEXT("Report visible before callback"), Manager->GetLastLoadoutApplyReport().Diagnostics.Num(), 5);
			}) };
			for (const TCHAR* Warning : { TEXT("is not configured"), TEXT("Could not resolve Definition"),
				TEXT("is not allowed in slot"), TEXT("Missing persistence ID"), TEXT("Failed to equip slot") })
			{
				AddExpectedMessagePlain(Warning, ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
			}
			Manager->ApplyLoadout();
			Manager->OnLoadoutAppliedNative.Remove(Handle);
			TestEqual(TEXT("Exactly one completion"), Completed, 1);
			const auto& Status{ Manager->GetLoadoutStatus() };
			TestEqual(TEXT("All requested entries counted"), Status.RequestedEntries, 4);
			TestEqual(TEXT("Valid entry retained"), Status.AppliedEntries, 1);
			TestEqual(TEXT("Equip failure counted separately"), Status.FailedEquips, 1);
			TestEqual(TEXT("Invalid state counted"), Status.SkippedStates, 1);
			const auto& Issues{ Manager->GetLastLoadoutApplyReport().Diagnostics };
			if (TestEqual(TEXT("Five diagnostics"), Issues.Num(), 5))
			{
				TestEqual(TEXT("Invalid slot"), Issues[0].Reason, EEquipmentLoadoutIssue::InvalidSlot);
				TestEqual(TEXT("Missing definition"), Issues[1].Reason, EEquipmentLoadoutIssue::MissingDefinition);
				TestEqual(TEXT("Slot policy"), Issues[2].Reason, EEquipmentLoadoutIssue::SlotNotAllowed);
				TestEqual(TEXT("Bad persistence key"), Issues[3].Reason, EEquipmentLoadoutIssue::InvalidPersistenceId);
				TestEqual(TEXT("State index"), Issues[3].StateIndex, 0);
				TestEqual(TEXT("Original entry index"), Issues[4].EntryIndex, 3);
				TestEqual(TEXT("Equip failure"), Issues[4].Reason, EEquipmentLoadoutIssue::EquipRejected);
				TestEqual(TEXT("Planner reason retained"), Issues[4].EquipRejectReason, EquipmentTags::RejectReason_NotWieldable.GetTag());
			}
#if WITH_GAMEPLAY_DEBUGGER
			FEquipmentDebugRepData Data;
			FGameplayDebuggerCategory_Equipment::BuildEquipmentDebugData(Manager, Manager->GetOwner(), true, {}, Data);
			TestTrue(TEXT("Debugger shows partial counts"), Data.HeaderLines.ContainsByPredicate([](const FString& Line)
			{
				return Line.Contains(TEXT("Partial")) && Line.Contains(TEXT("1/4 slotted"));
			}));
#endif
			Provider->SnapshotToReturn.Entries.Reset();
			Manager->ResetAndReapplyLoadout();
			TestEqual(TEXT("Empty snapshot succeeds"), Manager->GetLoadoutStatus().Phase, EEquipmentLoadoutPhase::Applied);
			TestEqual(TEXT("No stale counts"), Manager->GetLoadoutStatus().RequestedEntries, 0);
			TestTrue(TEXT("No stale details"), Manager->GetLastLoadoutApplyReport().Diagnostics.IsEmpty());
		});

		It("preserves missing defaults and detects an earlier equip displaced by a later entry", [this]()
		{
			auto* Manager{ CreateTestManager() };
			auto* A{ MakePersistentDef(SlotTagA()) };
			auto* B{ MakePersistentDef(SlotTagB()) };
			Manager->SetDefaultLoadoutForTest({ { SlotTagA(), nullptr }, { SlotTagA(), A, true }, { SlotTagB(), B, true } });
			AddExpectedMessagePlain(TEXT("Could not resolve Definition"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
			Manager->ApplyLoadout();
			const auto& Report{ Manager->GetLastLoadoutApplyReport() };
			TestEqual(TEXT("Unresolved default counted"), Report.Status.RequestedEntries, 3);
			TestEqual(TEXT("Both real defaults retained"), Report.Status.AppliedEntries, 2);
			TestEqual(TEXT("One point, two equip requests"), Report.Status.FailedEquips, 1);
			TestTrue(TEXT("Displaced item identified"), Report.Diagnostics.ContainsByPredicate([](const auto& Issue)
			{
				return Issue.EntryIndex == 1 && Issue.Reason == EEquipmentLoadoutIssue::EquipInterrupted;
			}));
		});

		It("captures opted-in persistent states, skips non-persistent components, and restores equipped state with SkipTransition | Synthesized", [this]()
		{
			UE::Equipment::Tests::GRecordedHooks.Reset();
			auto* Registry{ UE::Equipment::Tests::MakeTestRegistry() };
			UEquipmentManagerComponent* SourceMgr = CreateTestManager(Registry);
			UEquipmentDefinition* DefA = MakePersistentDef(SlotTagA(), /*bIncludeLifecycle=*/true);
			UEquipmentDefinition* DefB = MakePersistentDef(SlotTagB(), /*bIncludeLifecycle=*/false);

			FEquipmentAddParams AddA;
			AddA.Definition = DefA;
			AddA.SlotTag = SlotTagA();
			AddA.bEquipImmediately = true;
			UEquipmentInstance* InstA = SourceMgr->AddEquipment(AddA);
			TestNotNull(TEXT("InstA created"), InstA);
			SourceMgr->CompleteTransitionForTest(SlotTagA());

			FEquipmentAddParams AddB;
			AddB.Definition = DefB;
			AddB.SlotTag = SlotTagB();
			AddB.bEquipImmediately = false;
			UEquipmentInstance* InstB = SourceMgr->AddEquipment(AddB);
			TestNotNull(TEXT("InstB created"), InstB);

			// Mutate persistent (index 0) and non-persistent (index 1) states on InstA.
			FEquipmentTestAccess::Replicated(*InstA, 0).Get<FTestPersistentRepState>().Ammo = 17;
			FEquipmentTestAccess::Local(*InstA, 0).Get<FTestPersistentLocalState>().Wear = 0.42f;
			FEquipmentTestAccess::Replicated(*InstA, 1).Get<FTestPersistentRepState>().Ammo = 999;

			const FEquipmentLoadoutSnapshot Snapshot = SourceMgr->CaptureLoadoutSnapshot();
			TestEqual(TEXT("Snapshot captures 2 slots"), Snapshot.Entries.Num(), 2);
			TestEqual(TEXT("Entry 0 is Equipped"), Snapshot.Entries[0].Activation, EEquipmentSnapshotActivation::Equipped);
			TestEqual(TEXT("Entry 1 is Slotted"), Snapshot.Entries[1].Activation, EEquipmentSnapshotActivation::Slotted);
			TestEqual(TEXT("Entry 0 captures only persistent records (Rep + Local)"), Snapshot.Entries[0].States.Num(), 2);

			// Restore into a second manager.
			UEquipmentManagerComponent* DestMgr = CreateTestManager(Registry);
			DestMgr->RegisterDefinitionForTest(DefA);
			DestMgr->RegisterDefinitionForTest(DefB);

			UE::Equipment::Tests::GRecordedHooks.Reset();
			DestMgr->ApplyLoadoutSnapshot(Snapshot);

			UEquipmentInstance* RestoredA = DestMgr->GetSlotInstance(SlotTagA());
			TestNotNull(TEXT("RestoredA slotted"), RestoredA);
			if (RestoredA)
			{
				TestTrue(TEXT("RestoredA is a distinct instance"), RestoredA != InstA);
				TestTrue(TEXT("RestoredA owned by DestMgr"), RestoredA->GetOuter() == DestMgr);
				TestTrue(TEXT("RestoredA is ready immediately (Equipped)"), RestoredA->IsReadyForUse(0.0f));
				TestEqual(TEXT("Persistent Rep Ammo restored"), RestoredA->GetReplicatedStateView(0).Get<FTestPersistentRepState>().Ammo, 17);
				TestTrue(TEXT("Persistent Local Wear restored"), FMath::IsNearlyEqual(RestoredA->GetLocalStateView(0).Get<FTestPersistentLocalState>().Wear, 0.42f, 0.001f));
				TestEqual(TEXT("Non-persistent state stays default"), RestoredA->GetReplicatedStateView(1).Get<FTestPersistentRepState>().Ammo, 0);
			}

			// Verify OnEquipBegin & OnEquipped fired with SkipTransition | Synthesized.
			bool bSawSynthesizedEquip = false;
			for (const UE::Equipment::Tests::FRecordedLifecycleHook& Hook : UE::Equipment::Tests::GRecordedHooks)
			{
				if (Hook.HookName == FName(TEXT("OnEquipped"))
					&& EnumHasAnyFlags(Hook.Flags, EEquipmentTransitionFlags::SkipTransition)
					&& EnumHasAnyFlags(Hook.Flags, EEquipmentTransitionFlags::Synthesized))
				{
					bSawSynthesizedEquip = true;
				}
			}
			TestTrue(TEXT("Snapshot Equip uses SkipTransition | Synthesized"), bSawSynthesizedEquip);
		});

		It("matches both scopes by stable ID across same-type reordering and removal", [this]()
		{
			auto* Registry{ UE::Equipment::Tests::MakeTestRegistry() };
			auto* Source{ CreateTestManager(Registry) };
			auto* Def{ MakePersistentDef(SlotTagA()) };
			Def->Components[0].GetMutable<FTestEquipmentComponent_Persistent>().ComponentId = FName(TEXT("Primary"));
			Def->Components.AddDefaulted_GetRef().InitializeAs<FTestEquipmentComponent_Persistent>().ComponentId = FName(TEXT("Secondary"));
			auto* Instance{ Source->AddEquipment({ Def, SlotTagA(), false }) };
			if (!TestNotNull(TEXT("Source created"), Instance))
			{
				return;
			}
			FEquipmentTestAccess::Replicated(*Instance, 0).Get<FTestPersistentRepState>().Ammo = 12;
			FEquipmentTestAccess::Local(*Instance, 0).Get<FTestPersistentLocalState>().Wear = 0.25f;
			FEquipmentTestAccess::Replicated(*Instance, 2).Get<FTestPersistentRepState>().Ammo = 3;
			FEquipmentTestAccess::Local(*Instance, 2).Get<FTestPersistentLocalState>().Wear = 0.75f;
			const FName Key{ TEXT("Loadout") };
			auto* Save{ NewObject<UTestEquipmentSaveGameObject>() };
			Save->StoredLoadouts.Add(Key, Source->CaptureLoadoutSnapshot());
			TArray<uint8> Bytes;
			if (!TestTrue(TEXT("Serialize loadout"), UGameplayStatics::SaveGameToMemory(Save, Bytes)))
			{
				return;
			}
			auto* Loaded{ Cast<UTestEquipmentSaveGameObject>(UGameplayStatics::LoadGameFromMemory(Bytes)) };
			const auto* Snapshot{ Loaded ? Loaded->StoredLoadouts.Find(Key) : nullptr };
			if (!TestNotNull(TEXT("Deserialize loadout"), Snapshot))
			{
				return;
			}
			TestEqual(TEXT("Current schema"), Snapshot->SchemaVersion, FEquipmentLoadoutSnapshot::CurrentSchemaVersion);
			Source->RemoveEquipment(SlotTagA(), EquipmentTags::RemoveReason_Dropped);

			Def->Components.Swap(0, 2);
			auto* Destination{ CreateTestManager(Registry) };
			Destination->RegisterDefinitionForTest(Def);
			Destination->ApplyLoadoutSnapshot(*Snapshot);
			auto* Reordered{ Destination->GetSlotInstance(SlotTagA()) };
			if (!TestNotNull(TEXT("Restored after reorder"), Reordered))
			{
				return;
			}
			TestEqual(TEXT("Secondary ammo"), Reordered->GetReplicatedStateView(0).Get<FTestPersistentRepState>().Ammo, 3);
			TestEqual(TEXT("Secondary wear"), Reordered->GetLocalStateView(0).Get<FTestPersistentLocalState>().Wear, 0.75f);
			TestEqual(TEXT("Primary ammo"), Reordered->GetReplicatedStateView(2).Get<FTestPersistentRepState>().Ammo, 12);
			TestEqual(TEXT("Primary wear"), Reordered->GetLocalStateView(2).Get<FTestPersistentLocalState>().Wear, 0.25f);

			Destination->RemoveEquipment(SlotTagA(), EquipmentTags::RemoveReason_Dropped);
			Def->Components.RemoveAt(2);
			AddExpectedError(TEXT("Missing or ambiguous persistent state"), EAutomationExpectedErrorFlags::Contains, 2);
			Destination->ApplyLoadoutSnapshot(*Snapshot);
			if (auto* Remaining{ Destination->GetSlotInstance(SlotTagA()) })
			{
				TestEqual(TEXT("Remaining key survives removal"), Remaining->GetReplicatedStateView(0).Get<FTestPersistentRepState>().Ammo, 3);
			}
			else
			{
				AddError(TEXT("Expected remaining item to restore"));
			}
		});

		It("separates unnamed repeatable components from explicit and inherited selector collisions", [this]()
		{
			auto* Def{ MakePersistentDef(SlotTagA()) };
			Def->Components.AddDefaulted_GetRef().InitializeAs<FTestEquipmentComponent_NonPersistent>();
			const auto* Type{ FTestEquipmentComponent_NonPersistent::StaticStruct() };
			const FName Shared{ TEXT("Shared") };
			TestEqual(TEXT("Second unnamed component"), Def->ResolveComponentIndex(Type, { NAME_None, 1 }), 2);
			TestEqual(TEXT("Missing name does not fall back"), Def->ResolveComponentIndex(Type, { Shared, 1 }), INDEX_NONE);
			const auto* PersistentType{ FTestEquipmentComponent_Persistent::StaticStruct() };
			TestEqual(TEXT("Struct name supplies the default save key"), Def->GetComponentPersistenceId(0), PersistentType->GetFName());
			TestEqual(TEXT("Save key does not name an unnamed component"),
				Def->ResolveComponentIndex(PersistentType, { PersistentType->GetFName(), 0 }), INDEX_NONE);
			TestTrue(TEXT("Nonpersistent components have no save key"), Def->GetComponentPersistenceId(1).IsNone());
#if WITH_EDITOR
			FDataValidationContext Unnamed;
			TestTrue(TEXT("Unnamed repeats are valid"), Def->IsDataValid(Unnamed) == EDataValidationResult::Valid);
#endif
			auto& First{ Def->Components[1].GetMutable<FTestEquipmentComponent_NonPersistent>() };
			auto& Second{ Def->Components[2].GetMutable<FTestEquipmentComponent_NonPersistent>() };
			First.ComponentId = Shared;
			Second.ComponentId = Shared;
			TestEqual(TEXT("Repeated name cannot select by order"), Def->ResolveComponentIndex(Type, { Shared, 1 }), INDEX_NONE);
#if WITH_EDITOR
			FDataValidationContext Duplicate;
			TestTrue(TEXT("Duplicate explicit IDs rejected"), Def->IsDataValid(Duplicate) == EDataValidationResult::Invalid);
#endif
			Second.ComponentId = NAME_None;
			Def->Components[0].GetMutable<FTestEquipmentComponent_Persistent>().ComponentId = Shared;
			TestEqual(TEXT("Exact selector still resolves"), Def->ResolveComponentIndex(Type, { Shared, 1 }), 1);
			TestEqual(TEXT("A base selector cannot choose between derived types"),
				Def->ResolveComponentIndex(FEquipmentComponent::StaticStruct(), { Shared, 0 }), INDEX_NONE);
#if WITH_EDITOR
			FDataValidationContext SeparateTypes;
			TestTrue(TEXT("Different exact types may share a name"), Def->IsDataValid(SeparateTypes) == EDataValidationResult::Valid);
#endif
		});

		It("skips conflicting IDs, duplicate records, missing keys and invalid scopes", [this]()
		{
			auto* Manager{ CreateTestManager() };
			auto* Def{ MakePersistentDef(SlotTagA()) };
			auto* Instance{ Manager->AddEquipment({ Def, SlotTagA(), false }) };
			if (!TestNotNull(TEXT("Instance created"), Instance))
			{
				return;
			}
			TArray<FEquipmentPersistentStateRecord> Records;
			Instance->CapturePersistentStates(Records);
			if (!TestEqual(TEXT("Two scopes"), Records.Num(), 2))
			{
				return;
			}
			Records[0].State.GetMutable<FTestPersistentRepState>().Ammo = 42;
			Records[1].State.GetMutable<FTestPersistentLocalState>().Wear = 0.5f;
			const FEquipmentPersistentStateRecord Duplicate{ Records[0] };
			Records.Add(Duplicate);
			AddExpectedError(TEXT("Missing or ambiguous persistent state"), EAutomationExpectedErrorFlags::Contains, 3);
			Instance->ApplyPersistentStates(Records);
			TestEqual(TEXT("Neither duplicate wins"), Instance->GetReplicatedStateView(0).Get<FTestPersistentRepState>().Ammo, 0);
			TestEqual(TEXT("Independent scope restores"), Instance->GetLocalStateView(0).Get<FTestPersistentLocalState>().Wear, 0.5f);
			Records.RemoveAt(2);
			Records[0].PersistenceId = NAME_None;
			Records[1].Scope = static_cast<EEquipmentStateScope>(255);
			FEquipmentTestAccess::Local(*Instance, 0).Get<FTestPersistentLocalState>().Wear = 0.0f;
			AddExpectedError(TEXT("Missing persistence ID"), EAutomationExpectedErrorFlags::Contains, 1);
			AddExpectedError(TEXT("Invalid persistence scope"), EAutomationExpectedErrorFlags::Contains, 1);
			Instance->ApplyPersistentStates(Records);
			TestEqual(TEXT("Missing ID leaves ammo unchanged"), Instance->GetReplicatedStateView(0).Get<FTestPersistentRepState>().Ammo, 0);
			TestEqual(TEXT("Invalid scope cannot write local state"), Instance->GetLocalStateView(0).Get<FTestPersistentLocalState>().Wear, 0.0f);

			Manager->RemoveEquipment(SlotTagA(), EquipmentTags::RemoveReason_Dropped);
			Def->Components.AddDefaulted_GetRef().InitializeAs<FTestEquipmentComponent_Persistent>();
			Instance = Manager->AddEquipment({ Def, SlotTagA(), false });
			if (!TestNotNull(TEXT("Repeated components created"), Instance))
			{
				return;
			}
			AddExpectedError(TEXT("Skipping duplicate persistence ID"), EAutomationExpectedErrorFlags::Contains, 2);
			TArray<FEquipmentPersistentStateRecord> Ambiguous;
			Instance->CapturePersistentStates(Ambiguous);
			TestTrue(TEXT("No ambiguous records emitted"), Ambiguous.IsEmpty());
			Instance->ApplyPersistentStates({ Duplicate });
			TestEqual(TEXT("No match by array order"), Instance->GetReplicatedStateView(0).Get<FTestPersistentRepState>().Ammo, 0);
		});

		It("skips mismatched component and state types while restoring valid records", [this]()
		{
			auto* Manager{ CreateTestManager() };
			auto* Def{ MakePersistentDef(SlotTagA()) };
			Manager->RegisterDefinitionForTest(Def);
			FEquipmentLoadoutSnapshot Snapshot;
			auto& Entry{ Snapshot.Entries.AddDefaulted_GetRef() };
			Entry.SlotTag = SlotTagA();
			Entry.DefinitionId = Def->GetPrimaryAssetId();

			auto& WrongType{ Entry.States.AddDefaulted_GetRef() };
			WrongType.ComponentType = FSoftObjectPath{ FTestEquipmentComponent_PersistentAlt::StaticStruct() };
			WrongType.PersistenceId = Def->GetComponentPersistenceId(0);
			WrongType.Scope = EEquipmentStateScope::Replicated;
			WrongType.State.InitializeAs<FTestPersistentRepState>().Ammo = 55;

			auto& WrongState{ Entry.States.AddDefaulted_GetRef() };
			WrongState.ComponentType = FSoftObjectPath{ FTestEquipmentComponent_Persistent::StaticStruct() };
			WrongState.PersistenceId = Def->GetComponentPersistenceId(0);
			WrongState.Scope = EEquipmentStateScope::Replicated;
			WrongState.State.InitializeAs<FTestEquipmentRepState>();

			auto& Valid{ Entry.States.AddDefaulted_GetRef() };
			Valid.ComponentType = FSoftObjectPath{ FTestEquipmentComponent_Persistent::StaticStruct() };
			Valid.PersistenceId = Def->GetComponentPersistenceId(0);
			Valid.Scope = EEquipmentStateScope::Local;
			Valid.State.InitializeAs<FTestPersistentLocalState>().Wear = 0.25f;

			AddExpectedError(TEXT("Missing or ambiguous persistent state"), EAutomationExpectedErrorFlags::Contains, 1);
			AddExpectedError(TEXT("State struct mismatch"), EAutomationExpectedErrorFlags::Contains, 1);
			Manager->ApplyLoadoutSnapshot(Snapshot);
			const auto& Report{ Manager->GetLastLoadoutApplyReport() };
			TestEqual(TEXT("Direct partial report"), Report.Status.Phase, EEquipmentLoadoutPhase::Partial);
			TestEqual(TEXT("Only incompatible records skipped"), Report.Status.SkippedStates, 2);
			if (TestEqual(TEXT("One diagnostic per skipped record"), Report.Diagnostics.Num(), 2))
			{
				TestEqual(TEXT("Component type is part of the key"), Report.Diagnostics[0].Reason, EEquipmentLoadoutIssue::MissingOrAmbiguousState);
				TestEqual(TEXT("State struct must match"), Report.Diagnostics[1].Reason, EEquipmentLoadoutIssue::StateTypeMismatch);
			}
			TestEqual(TEXT("Standalone restore leaves cycle unchanged"), Manager->GetLoadoutStatus().Phase, EEquipmentLoadoutPhase::Pending);
			auto* Item{ Manager->GetSlotInstance(SlotTagA()) };
			if (TestNotNull(TEXT("Item restored"), Item))
			{
				TestEqual(TEXT("Invalid records leave ammo unchanged"), Item->GetReplicatedStateView(0).Get<FTestPersistentRepState>().Ammo, 0);
				TestEqual(TEXT("Valid local state restored"), Item->GetLocalStateView(0).Get<FTestPersistentLocalState>().Wear, 0.25f);
			}
		});
	});

	Describe("Loadout Provider Chain", [this]()
	{
		It("stops an older snapshot when the first slot starts a new loadout", [this]()
		{
			auto* Registry{ UE::Equipment::Tests::MakeTestRegistry() };
			for (const bool bDirect : { false, true })
			{
				auto* Manager{ CreateTestManager(Registry) };
				auto* First{ MakePersistentDef(SlotTagA(), true) };
				auto* OldSecond{ MakePersistentDef(SlotTagB()) };
				auto* NewSecond{ MakePersistentDef(SlotTagB()) };
				Manager->RegisterDefinitionForTest(First);
				Manager->RegisterDefinitionForTest(OldSecond);
				auto* Provider{ NewObject<UTestEquipmentLoadoutProvider>(Manager) };
				Provider->ResultToReturn = EEquipmentLoadoutResult::Provided;
				Provider->SnapshotToReturn.Entries.Add({ SlotTagA(), First->GetPrimaryAssetId(), EEquipmentSnapshotActivation::Equipped });
				Provider->SnapshotToReturn.Entries.Add({ SlotTagB(), OldSecond->GetPrimaryAssetId() });
				Manager->SetLoadoutProvidersForTest({ Provider }, false);
				int32 Applied{};
				Manager->OnLoadoutAppliedNative.AddLambda([&Applied](const FEquipmentLoadoutStatus&) { ++Applied; });
				TGuardValue<TFunction<void()>> Hook(First->Components[2].GetMutable<FTestEquipmentComponent_LifecycleA>().OnSlotted, [&]()
				{
					Manager->SetLoadoutProvidersForTest({}, false);
					Manager->SetDefaultLoadoutForTest({ { SlotTagB(), NewSecond, true } });
					Manager->ResetAndReapplyLoadout();
				});
				if (bDirect)
				{
					Manager->ApplyLoadoutSnapshot(Provider->SnapshotToReturn);
				}
				else
				{
					Manager->ApplyLoadout();
				}
				TestEqual(TEXT("Only the new loadout completes"), Applied, 1);
				TestEqual(TEXT("New source survives"), Manager->GetLoadoutStatus().Source, FName(TEXT("DefaultLoadout")));
				TestEqual(TEXT("Superseded report cannot overwrite latest result"), Manager->GetLastLoadoutApplyReport().Status.RequestedEntries, 1);
				TestNull(TEXT("First item cleared"), Manager->GetSlotInstance(SlotTagA()));
				FEquipmentSlotStateSnapshot State;
				TestTrue(TEXT("Slot state resolves"), Manager->GetEffectiveSlotState(SlotTagB(), State));
				TestTrue(TEXT("Old entry never overwrites the new one"), State.Instance.IsValid() && State.Instance->GetDefinition() == NewSecond);
				TestEqual(TEXT("New activation retained"), State.ActivationState, EEquipmentSlotActivation::Equipped);
			}
		});

		It("preserves a nested direct snapshot during reset teardown and stops the old provider", [this]()
		{
			auto* Manager{ CreateTestManager() };
			auto* Old{ MakePersistentDef(SlotTagB(), true) };
			auto* New{ MakePersistentDef(SlotTagA()) };
			Manager->RegisterDefinitionForTest(New);
			Manager->AddEquipment({ Old, SlotTagB(), false });
			auto* Provider{ NewObject<UTestEquipmentLoadoutProvider>(Manager) };
			Provider->bDeferCallback = true;
			Manager->SetLoadoutProvidersForTest({ Provider }, false);
			Manager->ApplyLoadout();
			FEquipmentLoadoutSnapshot Snapshot;
			Snapshot.Entries.Add({ SlotTagA(), New->GetPrimaryAssetId() });
			TGuardValue<TFunction<void()>> Hook(Old->Components[2].GetMutable<FTestEquipmentComponent_LifecycleA>().OnUnslotted,
				[&]() { Manager->ApplyLoadoutSnapshot(Snapshot); });
			Manager->ResetAndReapplyLoadout();
			Provider->CompleteDeferred(EEquipmentLoadoutResult::Failed, {});
			TestEqual(TEXT("No second provider request"), Provider->RequestCount, 1);
			TestNotNull(TEXT("Outer teardown stopped before slot A"), Manager->GetSlotInstance(SlotTagA()));
			TestEqual(TEXT("Nested application completes pending status"), Manager->GetLoadoutStatus().Phase, EEquipmentLoadoutPhase::Applied);
			TestEqual(TEXT("Direct source survives"), Manager->GetLoadoutStatus().Source, FName(TEXT("DirectSnapshot")));
		});

		It("never transfers an earlier pending equip to a later occupant of the same slot", [this]()
		{
			auto* Manager{ CreateTestManager() };
			auto* Def{ MakePersistentDef(SlotTagA()) };
			Manager->RegisterDefinitionForTest(Def);
			FEquipmentLoadoutSnapshot Snapshot;
			Snapshot.Entries.Add({ SlotTagA(), Def->GetPrimaryAssetId(), EEquipmentSnapshotActivation::Equipped });
			Snapshot.Entries.Add({ SlotTagA(), Def->GetPrimaryAssetId(), EEquipmentSnapshotActivation::Slotted });
			Manager->ApplyLoadoutSnapshot(Snapshot);
			FEquipmentSlotStateSnapshot State;
			TestTrue(TEXT("Slot state resolves"), Manager->GetEffectiveSlotState(SlotTagA(), State));
			TestEqual(TEXT("Last occupant retains its own activation"), State.ActivationState, EEquipmentSlotActivation::Slotted);
			const auto& Report{ Manager->GetLastLoadoutApplyReport() };
			TestEqual(TEXT("Only retained occupant counted"), Report.Status.AppliedEntries, 1);
			TestTrue(TEXT("Earlier entry recorded as replaced"), Report.Diagnostics.Num() == 1
				&& Report.Diagnostics[0].EntryIndex == 0 && Report.Diagnostics[0].Reason == EEquipmentLoadoutIssue::Replaced);
		});

		It("stops direct equipping if a conflict hook starts a newer snapshot that retains the target", [this]()
		{
			auto* Manager{ CreateTestManager() };
			auto* Outgoing{ MakePersistentDef(SlotTagA(), true) };
			auto* Target{ MakePersistentDef(SlotTagB()) };
			auto* New{ MakePersistentDef(SlotTagA()) };
			Manager->RegisterDefinitionForTest(Target);
			Manager->RegisterDefinitionForTest(New);
			Manager->AddEquipment({ Outgoing, SlotTagA(), true });
			Manager->CompleteTransitionForTest(SlotTagA());
			FEquipmentLoadoutSnapshot Outer;
			Outer.Entries.Add({ SlotTagB(), Target->GetPrimaryAssetId(), EEquipmentSnapshotActivation::Equipped });
			FEquipmentLoadoutSnapshot Inner;
			Inner.Entries.Add({ SlotTagA(), New->GetPrimaryAssetId() });
			TGuardValue<TFunction<void()>> Hook(Outgoing->Components[2].GetMutable<FTestEquipmentComponent_LifecycleA>().OnUnequipBegin,
				[&]() { Manager->ApplyLoadoutSnapshot(Inner); });
			Manager->ApplyLoadoutSnapshot(Outer);
			auto* Current{ Manager->GetSlotInstance(SlotTagA()) };
			TestTrue(TEXT("Conflict hook applied the newer snapshot"), Current && Current->GetDefinition() == New);
			FEquipmentSlotStateSnapshot State;
			TestTrue(TEXT("Slot state resolves"), Manager->GetEffectiveSlotState(SlotTagB(), State));
			TestEqual(TEXT("Still present target was not equipped by older work"), State.ActivationState, EEquipmentSlotActivation::Slotted);
		});

		It("isolates late Blueprint completions after reset and timeout on the same provider", [this]()
		{
			UEquipmentManagerComponent* Manager{ CreateTestManager() };
			UTestBlueprintLoadoutProvider* Provider{ NewObject<UTestBlueprintLoadoutProvider>(Manager) };
			Provider->ConfigValue = 42;
			Manager->SetLoadoutProvidersForTest({ Provider });
			int32 Applied{ 0 };
			Manager->OnLoadoutAppliedNative.AddLambda([&Applied](const FEquipmentLoadoutStatus&) { ++Applied; });

			Manager->ApplyLoadout();
			UTestBlueprintLoadoutProvider* First{ Provider->LastRequest.Get() };
			Manager->ResetAndReapplyLoadout();
			UTestBlueprintLoadoutProvider* Second{ Provider->LastRequest.Get() };
			if (!TestNotNull(TEXT("First request created"), First) || !TestNotNull(TEXT("Second request created"), Second))
			{
				return;
			}
			TestTrue(TEXT("Each call gets its own Self"), First != Second && Second != Provider);
			TestEqual(TEXT("Provider configuration retained"), Second->ConfigValue, 42);
			First->Complete(EEquipmentLoadoutResult::Provided);
			TestEqual(TEXT("Old success cannot consume current callback"), Manager->GetLoadoutStatus().Phase, EEquipmentLoadoutPhase::Pending);

			AddExpectedError(TEXT("timed out"), EAutomationExpectedErrorFlags::Contains, 1);
			Manager->SimulateProviderTimeoutForTest();
			TestEqual(TEXT("Timeout still reaches second request"), Manager->GetLoadoutStatus().Phase, EEquipmentLoadoutPhase::Failed);
			Manager->ResetAndReapplyLoadout();
			UTestBlueprintLoadoutProvider* Third{ Provider->LastRequest.Get() };
			if (!TestNotNull(TEXT("Third request created"), Third))
			{
				return;
			}
			Second->Complete(EEquipmentLoadoutResult::Failed);
			TestEqual(TEXT("Late failure ignored"), Manager->GetLoadoutStatus().Phase, EEquipmentLoadoutPhase::Pending);
			Third->Complete(EEquipmentLoadoutResult::Provided);
			Third->Complete(EEquipmentLoadoutResult::Failed);
			TestEqual(TEXT("Current request applied exactly once"), Applied, 1);
			TestEqual(TEXT("Duplicate completion ignored"), Manager->GetLoadoutStatus().Phase, EEquipmentLoadoutPhase::Applied);
		});

		It("honors empty Provided snapshots, chains NotAvailable to DefaultLoadout, and handles failure/timeout rules", [this]()
		{
			auto* Registry{ UE::Equipment::Tests::MakeTestRegistry() };
			UEquipmentDefinition* DefA = MakePersistentDef(SlotTagA());
			FEquipmentDefaultLoadoutEntry DefaultEntry;
			DefaultEntry.SlotTag = SlotTagA();
			DefaultEntry.Definition = DefA;
			DefaultEntry.bEquipOnSpawn = false;

			// 1. Provided with empty snapshot must NOT spawn DefaultLoadout.
			{
				UEquipmentManagerComponent* Manager = CreateTestManager(Registry);
				Manager->SetDefaultLoadoutForTest({ DefaultEntry });

				UTestEquipmentLoadoutProvider* Provider = NewObject<UTestEquipmentLoadoutProvider>(Manager);
				Provider->ResultToReturn = EEquipmentLoadoutResult::Provided;
				Provider->SnapshotToReturn = FEquipmentLoadoutSnapshot();

				Manager->SetLoadoutProvidersForTest({ Provider });
				Manager->ApplyLoadout();

				TestNull(TEXT("Empty Provided snapshot does not spawn DefaultLoadout"), Manager->GetSlotInstance(SlotTagA()));
				TestEqual(TEXT("Phase is Applied"), Manager->GetLoadoutStatus().Phase, EEquipmentLoadoutPhase::Applied);
				TestEqual(TEXT("Second ApplyLoadout does not re-query provider"), Provider->RequestCount, 1);
				Manager->ApplyLoadout();
				TestEqual(TEXT("Provider RequestCount remains 1"), Provider->RequestCount, 1);
			}

			// 2. All NotAvailable falls back to DefaultLoadout.
			{
				UEquipmentManagerComponent* Manager = CreateTestManager(Registry);
				Manager->SetDefaultLoadoutForTest({ DefaultEntry });

				UTestEquipmentLoadoutProvider* P1 = NewObject<UTestEquipmentLoadoutProvider>(Manager);
				P1->ResultToReturn = EEquipmentLoadoutResult::NotAvailable;
				UTestEquipmentLoadoutProvider* P2 = NewObject<UTestEquipmentLoadoutProvider>(Manager);
				P2->ResultToReturn = EEquipmentLoadoutResult::NotAvailable;

				Manager->SetLoadoutProvidersForTest({ P1, P2 });
				Manager->ApplyLoadout();

				TestEqual(TEXT("Both providers queried"), P1->RequestCount + P2->RequestCount, 2);
				TestNotNull(TEXT("DefaultLoadout spawned"), Manager->GetSlotInstance(SlotTagA()));
				TestEqual(TEXT("Source is DefaultLoadout"), Manager->GetLoadoutStatus().Source, FName(TEXT("DefaultLoadout")));
			}

			// 3. Failed without bFallbackToDefaultOnProviderFailure fails cleanly without defaults.
			{
				UEquipmentManagerComponent* Manager = CreateTestManager(Registry);
				Manager->SetDefaultLoadoutForTest({ DefaultEntry });

				UTestEquipmentLoadoutProvider* FailProvider = NewObject<UTestEquipmentLoadoutProvider>(Manager);
				FailProvider->ResultToReturn = EEquipmentLoadoutResult::Failed;

				int32 FailCallbacks = 0;
				Manager->OnLoadoutFailedNative.AddLambda([&FailCallbacks](const FEquipmentLoadoutStatus&) { ++FailCallbacks; });

				Manager->SetLoadoutProvidersForTest({ FailProvider }, /*bInFallbackOnFailure=*/false);
				Manager->ApplyLoadout();

				TestEqual(TEXT("OnLoadoutFailed fired once"), FailCallbacks, 1);
				TestNull(TEXT("Defaults NOT applied when bFallback=false"), Manager->GetSlotInstance(SlotTagA()));
				TestEqual(TEXT("Phase is Failed"), Manager->GetLoadoutStatus().Phase, EEquipmentLoadoutPhase::Failed);
			}

			// 4. Timeout ignores late provider completion and applies fallback when enabled, then ResetAndReapplyLoadout works.
			{
				UEquipmentManagerComponent* Manager = CreateTestManager(Registry);
				Manager->SetDefaultLoadoutForTest({ DefaultEntry });

				UTestEquipmentLoadoutProvider* SlowProvider = NewObject<UTestEquipmentLoadoutProvider>(Manager);
				SlowProvider->bDeferCallback = true;

				int32 FailCallbacks = 0;
				int32 AppliedCallbacks = 0;
				Manager->OnLoadoutFailedNative.AddLambda([&FailCallbacks](const FEquipmentLoadoutStatus&) { ++FailCallbacks; });
				Manager->OnLoadoutAppliedNative.AddLambda([&AppliedCallbacks](const FEquipmentLoadoutStatus&) { ++AppliedCallbacks; });

				Manager->SetLoadoutProvidersForTest({ SlowProvider }, /*bInFallbackOnFailure=*/true);
				Manager->ApplyLoadout();
				TestEqual(TEXT("Pending before timeout"), Manager->GetLoadoutStatus().Phase, EEquipmentLoadoutPhase::Pending);

				AddExpectedError(TEXT("timed out"), EAutomationExpectedErrorFlags::Contains, 1);
				Manager->SimulateProviderTimeoutForTest();
				TestEqual(TEXT("OnLoadoutFailed fired on timeout"), FailCallbacks, 1);
				TestEqual(TEXT("Fallback applied DefaultLoadout"), AppliedCallbacks, 1);
				TestNotNull(TEXT("SlotA populated by fallback"), Manager->GetSlotInstance(SlotTagA()));

				// Late completion of timed-out provider must be ignored.
				SlowProvider->CompleteDeferred(EEquipmentLoadoutResult::Provided, FEquipmentLoadoutSnapshot());
				TestEqual(TEXT("Late callback ignored"), AppliedCallbacks, 1);
				TestNotNull(TEXT("SlotA untouched by late empty snapshot"), Manager->GetSlotInstance(SlotTagA()));

				// ResetAndReapplyLoadout clears existing items with LoadoutReset and re-runs chain.
				SlowProvider->bDeferCallback = false;
				SlowProvider->ResultToReturn = EEquipmentLoadoutResult::Provided;
				SlowProvider->SnapshotToReturn = FEquipmentLoadoutSnapshot();
				Manager->ResetAndReapplyLoadout();
				TestNull(TEXT("ResetAndReapplyLoadout clears SlotA and applies new empty Provided snapshot"), Manager->GetSlotInstance(SlotTagA()));
			}
		});
	});

	Describe("Add Remove Transfer and SaveGame Interface", [this]()
	{
		It("leaves a replacement alone when add listeners or removal validation reuse the slot", [this]()
		{
			auto* Manager{ CreateTestManager() };
			auto* Def{ MakePersistentDef(SlotTagA()) };
			bool bReplaced{};
			const auto Handle{ Manager->OnEquipmentAddedNative.AddLambda([&](UEquipmentInstance*, FGameplayTag Slot, AActor*)
			{
				if (!bReplaced)
				{
					bReplaced = true;
					Manager->RemoveEquipment(Slot, EquipmentTags::RemoveReason_Replaced);
					Manager->AddEquipment({ Def, Slot, false });
				}
			}) };
			auto* First{ Manager->AddEquipment({ Def, SlotTagA(), true }) };
			Manager->OnEquipmentAddedNative.Remove(Handle);
			FEquipmentSlotStateSnapshot State;
			TestTrue(TEXT("Slot state resolves"), Manager->GetEffectiveSlotState(SlotTagA(), State));
			TestTrue(TEXT("Add listener installed replacement"), First && State.Instance.IsValid() && State.Instance.Get() != First);
			TestEqual(TEXT("Replacement did not inherit immediate equip"), State.ActivationState, EEquipmentSlotActivation::Slotted);

			auto* Handler{ NewObject<UTestEquipmentTransferHandler>(Manager) };
			Manager->SetTransferHandlerForTest(Handler);
			UEquipmentInstance* Replacement{};
			TGuardValue<TFunction<void()>> Hook(Handler->OnCanRemove, [&]()
			{
				Manager->UnslotInstanceInternal(SlotTagA(), EquipmentTags::RemoveReason_Replaced);
				Replacement = Manager->AddEquipment({ Def, SlotTagA(), false });
			});
			FEquipmentSnapshotEntry Out;
			Out.SlotTag = SlotTagB();
			TestFalse(TEXT("Original removal aborted"), Manager->RemoveEquipment(SlotTagA(), EquipmentTags::RemoveReason_Dropped, &Out));
			TestTrue(TEXT("New item survives"), Replacement && Manager->GetSlotInstance(SlotTagA()) == Replacement);
			TestEqual(TEXT("No transfer notification for aborted removal"), Handler->RemovedCallCount, 0);
			TestEqual(TEXT("Output untouched"), Out.SlotTag, SlotTagB());
		});

		It("supports TransferHandler vetoes, auto slot selection, transfer via snapshot, and SaveGame interface", [this]()
		{
			auto* Registry{ UE::Equipment::Tests::MakeTestRegistry() };
			UEquipmentManagerComponent* MgrA = CreateTestManager(Registry);
			UEquipmentManagerComponent* MgrB = CreateTestManager(Registry);
			UEquipmentDefinition* DefB = MakePersistentDef(SlotTagB());

			UTestEquipmentTransferHandler* Handler = NewObject<UTestEquipmentTransferHandler>(MgrA);
			Handler->bAllowAdd = false;
			MgrA->SetTransferHandlerForTest(Handler);

			// Add vetoed when bAllowAdd == false.
			FEquipmentAddParams Params;
			Params.Definition = DefB; // SlotTag left empty -> auto-select SlotTagB via AllowedSlotTags
			TestNull(TEXT("AddEquipment vetoed by handler"), MgrA->AddEquipment(Params));

			Handler->bAllowAdd = true;
			UEquipmentInstance* Added = MgrA->AddEquipment(Params);
			TestNotNull(TEXT("AddEquipment succeeds and auto-selects SlotTagB"), Added);
			TestEqual(TEXT("Added to SlotTagB"), Added ? Added->GetSlotTag() : FGameplayTag(), SlotTagB());
			TestEqual(TEXT("Handler OnEquipmentAdded called"), Handler->AddedCallCount, 1);

			FEquipmentTestAccess::Replicated(*Added, 0).Get<FTestPersistentRepState>().Ammo = 33;

			// Remove vetoed when bAllowRemove == false.
			Handler->bAllowRemove = false;
			FEquipmentSnapshotEntry RemovedSnap;
			TestFalse(TEXT("RemoveEquipment vetoed"), MgrA->RemoveEquipment(SlotTagB(), EquipmentTags::RemoveReason_ReturnedToInventory, &RemovedSnap));
			TestNotNull(TEXT("Item remains after veto"), MgrA->GetSlotInstance(SlotTagB()));

			// Remove succeeds and transfers cleanly to MgrB.
			Handler->bAllowRemove = true;
			TestTrue(TEXT("RemoveEquipment succeeds"), MgrA->RemoveEquipment(SlotTagB(), EquipmentTags::RemoveReason_ReturnedToInventory, &RemovedSnap));
			TestNull(TEXT("SlotTagB now empty on MgrA"), MgrA->GetSlotInstance(SlotTagB()));
			TestEqual(TEXT("Handler OnEquipmentRemoved called"), Handler->RemovedCallCount, 1);
			TestEqual(TEXT("Remove reason forwarded"), Handler->LastRemovedReason, EquipmentTags::RemoveReason_ReturnedToInventory.GetTag());

			FEquipmentAddParams TransferParams;
			TransferParams.Definition = MakePersistentDef(SlotTagB());
			TransferParams.bHasInitialState = true;
			TransferParams.InitialState = RemovedSnap;
			AddExpectedError(TEXT("initial state for a different definition"), EAutomationExpectedErrorFlags::Contains, 1);
			TestNull(TEXT("Different definition rejected before slotting"), MgrB->AddEquipment(TransferParams));
			TransferParams.Definition = DefB;
			UEquipmentInstance* Transferred = MgrB->AddEquipment(TransferParams);
			TestNotNull(TEXT("Transferred instance created on MgrB"), Transferred);
			if (Transferred)
			{
				TestTrue(TEXT("New instance created, not re-outered"), Transferred != Added);
				TestTrue(TEXT("Outer is MgrB"), Transferred->GetOuter() == MgrB);
				TestEqual(TEXT("Persistent Ammo preserved across transfer"), Transferred->GetReplicatedStateView(0).Get<FTestPersistentRepState>().Ammo, 33);
			}

			// SaveGame interface round-trip.
			UTestEquipmentSaveGameObject* SaveObj = NewObject<UTestEquipmentSaveGameObject>(GetTransientPackage());
			const FEquipmentLoadoutSnapshot Saved = MgrB->CaptureLoadoutSnapshot();
			IEquipmentLoadoutSaveGameInterface::Execute_SetEquipmentLoadout(SaveObj, FName(TEXT("Main")), Saved);

			FEquipmentLoadoutSnapshot Loaded;
			TestTrue(TEXT("GetEquipmentLoadout returns true"), IEquipmentLoadoutSaveGameInterface::Execute_GetEquipmentLoadout(SaveObj, FName(TEXT("Main")), Loaded));
			TestEqual(TEXT("Loaded snapshot entry count matches"), Loaded.Entries.Num(), 1);
		});
	});

#if WITH_GAMEPLAY_DEBUGGER
	Describe("Gameplay Debugger Loadout Header", [this]()
	{
		It("formats Pending, Applied, and Failed loadout statuses in header lines", [this]()
		{
			UEquipmentManagerComponent* Manager = CreateTestManager();
			FEquipmentDebugOptions Options;
			FEquipmentDebugRepData Data;

			// Initial state: Pending.
			FGameplayDebuggerCategory_Equipment::BuildEquipmentDebugData(Manager, Manager->GetOwner(), true, Options, Data);
			TestTrue(TEXT("Pending status shown"), Data.HeaderLines.ContainsByPredicate([](const FString& L) { return L.Contains(TEXT("Pending")); }));

			// Applied state.
			Manager->ApplyLoadout();
			FGameplayDebuggerCategory_Equipment::BuildEquipmentDebugData(Manager, Manager->GetOwner(), true, Options, Data);
			TestTrue(TEXT("Applied status shown"), Data.HeaderLines.ContainsByPredicate([](const FString& L) { return L.Contains(TEXT("Applied (DefaultLoadout)")); }));

			// Failed state after reset with failing provider.
			UTestEquipmentLoadoutProvider* FailProvider = NewObject<UTestEquipmentLoadoutProvider>(Manager);
			FailProvider->ResultToReturn = EEquipmentLoadoutResult::Failed;
			Manager->SetLoadoutProvidersForTest({ FailProvider }, false);
			Manager->ResetAndReapplyLoadout();
			FGameplayDebuggerCategory_Equipment::BuildEquipmentDebugData(Manager, Manager->GetOwner(), true, Options, Data);
			TestTrue(TEXT("Failed status shown"), Data.HeaderLines.ContainsByPredicate([](const FString& L) { return L.Contains(TEXT("Failed")); }));
		});
	});
#endif
}

#endif // WITH_DEV_AUTOMATION_TESTS
