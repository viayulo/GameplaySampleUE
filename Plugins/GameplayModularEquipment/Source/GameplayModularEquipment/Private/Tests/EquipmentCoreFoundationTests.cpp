#if WITH_DEV_AUTOMATION_TESTS

#include "Tests/EquipmentTestAccess.h"
#include "Tests/EquipmentTestManager.h"
#include "EquipmentCoreTestTypes.h"
#include "EquipmentDefinition.h"
#include "EquipmentInstance.h"
#include "EquipmentGlobalSystemRegistry.h"
#include "EquipmentStateRegistry.h"
#include "Logging/LogVerbosity.h"
#include "Misc/AutomationTest.h"
#if WITH_EDITOR
#include "Misc/DataValidation.h"
#endif
#include "UObject/Package.h"

BEGIN_DEFINE_SPEC(
	FEquipmentCoreFoundationSpec,
	"Equipment.Core.Foundation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ServerContext | EAutomationTestFlags::EngineFilter)

	UEquipmentDefinition* CreateTestDefinition(bool bIncludeSecondStatefulComponent)
	{
		UEquipmentDefinition* Def = NewObject<UEquipmentDefinition>(GetTransientPackage());

		Def->Components.AddDefaulted_GetRef().InitializeAs<FTestEquipmentComponent_NoState>();

		Def->Components.AddDefaulted_GetRef().InitializeAs<FTestEquipmentComponent_Derived>();

		if (bIncludeSecondStatefulComponent)
		{
			Def->Components.AddDefaulted_GetRef().InitializeAs<FTestEquipmentComponent_Base>();
		}

		return Def;
	}

END_DEFINE_SPEC(FEquipmentCoreFoundationSpec)

void FEquipmentCoreFoundationSpec::Define()
{
#if WITH_EDITOR
	It("rejects a second singleton even with a distinct component id", [this]()
	{
		auto* Def{ NewObject<UEquipmentDefinition>() };
		Def->WieldingRule.bWieldable = false;
		Def->Components.AddDefaulted_GetRef().InitializeAs<FTestEquipmentComponent_Tie>();
		FDataValidationContext First;
		TestTrue(TEXT("Single component"), Def->IsDataValid(First) != EDataValidationResult::Invalid);
		Def->Components.AddDefaulted_GetRef().InitializeAs<FTestEquipmentComponent_Tie>().ComponentId = TEXT("Another");
		FDataValidationContext Second;
		TestTrue(TEXT("Duplicate family"), Def->IsDataValid(Second) == EDataValidationResult::Invalid);
		TestNull(TEXT("Repeatable by default"), FTestEquipmentComponent_Base{}.GetSingletonFamily());
	});
#endif
	Describe("GlobalSystemRegistry", [this]()
	{
		It("keeps an unregistered discovered global system disabled until explicitly enabled", [this]()
		{
			auto* Registry{ UE::Equipment::Tests::MakeTestRegistry() };
			const auto* High{ GetDefault<UTestEquipmentGlobalSystem_HighPrio>() };
			const auto* Type{ FTestEquipmentComponent_Derived::StaticStruct() };
			TestTrue(TEXT("Initially discovered"), Registry->FindGlobalSystemFor(Type) == High);
			Registry->UnregisterGlobalSystem(High);
			const uint32 DisabledGeneration{ Registry->GetGeneration() };
			Registry->UnregisterGlobalSystem(High);
			TestEqual(TEXT("Duplicate removal is inert"), Registry->GetGeneration(), DisabledGeneration);
			Registry->RebuildRegistry();
			TestTrue(TEXT("Parent fallback survives rediscovery"),
				Registry->FindGlobalSystemFor(Type) == GetDefault<UTestEquipmentGlobalSystem_Base>());
			Registry->RegisterGlobalSystem(High);
			const uint32 EnabledGeneration{ Registry->GetGeneration() };
			Registry->RegisterGlobalSystem(High);
			TestEqual(TEXT("Duplicate enable is inert"), Registry->GetGeneration(), EnabledGeneration);
			TestTrue(TEXT("Explicit registration restores priority"), Registry->FindGlobalSystemFor(Type) == High);
			Registry->UnregisterGlobalSystem(High);
			TestTrue(TEXT("Manual removal also suppresses discovery"), Registry->FindGlobalSystemFor(Type) != High);
		});

		It("resolves exact and SuperStruct matches, prefers highest priority, and breaks ties deterministically", [this]()
		{
			auto* Registry{ UE::Equipment::Tests::MakeTestRegistry() };

			const UEquipmentGlobalSystem* BaseMatch = Registry->FindGlobalSystemFor(FTestEquipmentComponent_Base::StaticStruct());
			TestEqual(TEXT("Highest priority wins for Base"), BaseMatch, static_cast<const UEquipmentGlobalSystem*>(GetDefault<UTestEquipmentGlobalSystem_HighPrio>()));

			const UEquipmentGlobalSystem* DerivedMatch = Registry->FindGlobalSystemFor(FTestEquipmentComponent_Derived::StaticStruct());
			TestEqual(TEXT("Derived falls back to Base global system via SuperStruct"), DerivedMatch, static_cast<const UEquipmentGlobalSystem*>(GetDefault<UTestEquipmentGlobalSystem_HighPrio>()));

			const UScriptStruct* MissingType{ FTestEquipmentComponent_Unregistered::StaticStruct() };
			TestNull(TEXT("Optional lookup is silent"), Registry->FindGlobalSystemFor(MissingType, false));
			AddExpectedMessagePlain(TEXT("No global system registered for component type 'TestEquipmentComponent_Unregistered'"),
				ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
			const UEquipmentGlobalSystem* MissingMatch = Registry->FindGlobalSystemFor(MissingType);
			TestNull(TEXT("Unregistered component resolves to nullptr"), MissingMatch);
			TestNull(TEXT("Repeated miss warns only once"), Registry->FindGlobalSystemFor(MissingType));

			const uint32 GenBefore = Registry->GetGeneration();
			{
				TGuardValue<bool> TieGuard(UE::Equipment::Tests::GEnableTieTestGlobalSystems, true);
				AddExpectedError(TEXT("Priority tie"), EAutomationExpectedErrorFlags::Contains, 1);
				Registry->RebuildRegistry();

				const uint32 GenAfter = Registry->GetGeneration();
				TestTrue(TEXT("Generation increments on rebuild"), GenAfter > GenBefore);

				const UEquipmentGlobalSystem* TieMatch = Registry->FindGlobalSystemFor(FTestEquipmentComponent_Tie::StaticStruct());
				const FString PathA = UTestEquipmentGlobalSystem_TieA::StaticClass()->GetPathName();
				const FString PathB = UTestEquipmentGlobalSystem_TieB::StaticClass()->GetPathName();
				const UEquipmentGlobalSystem* ExpectedTieWinner = (PathA < PathB)
					? static_cast<const UEquipmentGlobalSystem*>(GetDefault<UTestEquipmentGlobalSystem_TieA>())
					: static_cast<const UEquipmentGlobalSystem*>(GetDefault<UTestEquipmentGlobalSystem_TieB>());
				TestEqual(TEXT("Tie breaks deterministically by class path"), TieMatch, ExpectedTieWinner);
			}
		});
	});

	Describe("StateRegistries", [this]()
	{
		It("allocates sparse replicated states, keeps O(1) lookup after reordering, and aligns local states", [this]()
		{
			UEquipmentDefinition* Def = CreateTestDefinition(/*bIncludeSecondStatefulComponent=*/true);

			UEquipmentInstance* Instance = NewObject<UEquipmentInstance>(GetTransientPackage());
			Instance->InitializeFromDefinition(*Def);

			TestEqual(TEXT("Local states align 1:1 with Components"), Instance->GetLocalStates().Num(), 3);
			TestEqual(TEXT("Only stateful components allocate replicated items"), Instance->GetReplicatedStates().Num(), 2);
			TestFalse(TEXT("Stateless component has no replicated view"), Instance->GetReplicatedStateView(0).IsValid());
			TestFalse(TEXT("Stateless component has no local view"), Instance->GetLocalStateView(0).IsValid());

			FTestEquipmentRepState* Rep1 = FEquipmentTestAccess::Replicated(*Instance, 1).GetPtr<FTestEquipmentRepState>();
			FTestEquipmentRepState* Rep2 = FEquipmentTestAccess::Replicated(*Instance, 2).GetPtr<FTestEquipmentRepState>();
			TestNotNull(TEXT("Component 1 has replicated state"), Rep1);
			TestNotNull(TEXT("Component 2 has replicated state"), Rep2);
			if (Rep1 && Rep2)
			{
				Rep1->Counter = 42;
				Rep2->Counter = 99;
			}

			// Simulate FastArray reordering on client and verify ComponentIndex lookup stays accurate.
			FEquipmentReplicatedStateList ReorderedList;
			ReorderedList.Items.Add(Instance->GetReplicatedStates().Items[1]);
			ReorderedList.Items.Add(Instance->GetReplicatedStates().Items[0]);
			ReorderedList.RebuildLookup();

			const FTestEquipmentRepState* ReorderedRep1 = ReorderedList.GetStateView(Instance->GetInstanceSerialId(), 1).GetPtr<FTestEquipmentRepState>();
			const FTestEquipmentRepState* ReorderedRep2 = ReorderedList.GetStateView(Instance->GetInstanceSerialId(), 2).GetPtr<FTestEquipmentRepState>();
			TestNotNull(TEXT("Reordered lookup finds Component 1"), ReorderedRep1);
			TestNotNull(TEXT("Reordered lookup finds Component 2"), ReorderedRep2);
			if (ReorderedRep1 && ReorderedRep2)
			{
				TestEqual(TEXT("Component 1 value preserved after reorder"), ReorderedRep1->Counter, 42);
				TestEqual(TEXT("Component 2 value preserved after reorder"), ReorderedRep2->Counter, 99);
			}

			// Verify Blueprint GetComponentState returns a value copy.
			FInstancedStruct CopiedState;
			TestTrue(TEXT("Blueprint GetComponentState succeeds for Component 1"),
				Instance->GetComponentState(1, EEquipmentStateScope::Replicated, CopiedState));
			const FTestEquipmentRepState* CopiedPtr = CopiedState.GetPtr<FTestEquipmentRepState>();
			TestNotNull(TEXT("Copied state has expected type"), CopiedPtr);
			if (CopiedPtr)
			{
				TestEqual(TEXT("Copied state has expected value"), CopiedPtr->Counter, 42);
			}

			// Verify FindStateForComponent with occurrence index.
			const FTestEquipmentRepState* Occurrence0 = Instance->FindStateForComponent<FTestEquipmentComponent_Base, FTestEquipmentRepState>(0);
			const FTestEquipmentRepState* Occurrence1 = Instance->FindStateForComponent<FTestEquipmentComponent_Base, FTestEquipmentRepState>(1);
			TestNotNull(TEXT("Occurrence 0 matches Derived (subclass of Base)"), Occurrence0);
			TestNotNull(TEXT("Occurrence 1 matches second Base"), Occurrence1);
			if (Occurrence0 && Occurrence1)
			{
				TestEqual(TEXT("Occurrence 0 counter"), Occurrence0->Counter, 42);
				TestEqual(TEXT("Occurrence 1 counter"), Occurrence1->Counter, 99);
			}
		});
	});

	Describe("EventBus", [this]()
	{
		It("bounds feedback and fan-out per dispatch and accepts the next independent event", [this]()
		{
			auto* Item{ NewObject<UEquipmentInstance>() };
			int32 Delivered{ 0 };
			const auto Handle{ Item->OnEquipmentEventNative.AddLambda([&](UEquipmentInstance& Instance, const FEquipmentEvent& Event)
			{
				if (++Delivered <= 100)
				{
					Instance.BroadcastEquipmentEvent(Event);
					Instance.BroadcastEquipmentEvent(Event);
				}
			}) };
			AddExpectedMessagePlain(TEXT("Equipment event limit reached"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
			Item->BroadcastEquipmentEvent({});
			TestEqual(TEXT("Only the original plus the bounded FIFO ran"), Delivered, 65);
			Item->OnEquipmentEventNative.Remove(Handle);
			int32 Fresh{ 0 };
			const auto FreshHandle{ Item->OnEquipmentEventNative.AddLambda(
				[&](UEquipmentInstance&, const FEquipmentEvent&) { ++Fresh; }) };
			Item->BroadcastEquipmentEvent({});
			TestEqual(TEXT("No leftover events or stuck guard"), Fresh, 1);
			Item->OnEquipmentEventNative.Remove(FreshHandle);
		});

		It("dispatches to global systems and native delegates, and defers re-entrant events FIFO", [this]()
		{
			auto* Registry{ UE::Equipment::Tests::MakeTestRegistry() };

			UEquipmentDefinition* Def = CreateTestDefinition(/*bIncludeSecondStatefulComponent=*/false);
			UEquipmentInstance* Instance = NewObject<UEquipmentInstance>(GetTransientPackage());
			Instance->SetGlobalSystemRegistryOverride(Registry);
			Instance->InitializeFromDefinition(*Def);

			TArray<FName> ObservedOrder;
			FEquipmentEvent FirstEvent;

			// Test re-entrancy via the native delegate so it doesn't rely on ini-registered tags.
			int32 NativeCount = 0;
			Instance->OnEquipmentEventNative.AddLambda([&NativeCount, &ObservedOrder](UEquipmentInstance& Inst, const FEquipmentEvent& Ev)
			{
				++NativeCount;
				ObservedOrder.Add(Ev.EventTag.GetTagName());
				if (NativeCount == 1)
				{
					FEquipmentEvent Nested;
					Inst.BroadcastEquipmentEvent(Nested);
					// Outer event must finish broadcasting before nested runs, so LocalCounter should reflect outer-only here.
					const FTestEquipmentLocalState* LocalState = Inst.GetLocalStateView(1).GetPtr<FTestEquipmentLocalState>();
					if (LocalState)
					{
						ObservedOrder.Add(FName(*FString::Printf(TEXT("CountDuringOuter:%d"), LocalState->LocalCounter)));
					}
				}
			});

			Instance->BroadcastEquipmentEvent(FirstEvent);

			TestEqual(TEXT("Both outer and deferred nested events ran"), NativeCount, 2);
			const FTestEquipmentLocalState* FinalLocal = Instance->GetLocalStateView(1).GetPtr<FTestEquipmentLocalState>();
			TestNotNull(TEXT("Local state present"), FinalLocal);
			if (FinalLocal)
			{
				TestEqual(TEXT("HighPrio global system ran twice (10 + 10)"), FinalLocal->LocalCounter, 20);
			}
			TestTrue(TEXT("Nested event was deferred until after outer delegate"),
				ObservedOrder.Contains(FName(TEXT("CountDuringOuter:10"))));
		});
	});

	Describe("ReadinessGate", [this]()
	{
		It("opens only after Definition and all replicated state items arrive, even out of order", [this]()
		{
			UEquipmentDefinition* DefWithStates = CreateTestDefinition(/*bIncludeSecondStatefulComponent=*/true);

			UEquipmentInstance* Instance = NewObject<UEquipmentInstance>(GetTransientPackage());
			TestEqual(TEXT("Initial readiness state is WaitingForInstance"),
				Instance->GetReadinessState(), EEquipmentReadinessState::WaitingForInstance);
			TestFalse(TEXT("Initial gate is closed"), Instance->IsClientReady());

			// Null definition marks DefinitionLoadFailed.
			Instance->ResolveDefinitionForClient(nullptr);
			TestEqual(TEXT("Null definition sets DefinitionLoadFailed"),
				Instance->GetReadinessState(), EEquipmentReadinessState::DefinitionLoadFailed);
			TestFalse(TEXT("Gate stays closed on load failure"), Instance->IsClientReady());

			// Resolving Definition before replicated states arrive transitions to WaitingForStates.
			Instance->ResolveDefinitionForClient(DefWithStates);
			TestEqual(TEXT("Missing replicated states holds gate at WaitingForStates"),
				Instance->GetReadinessState(), EEquipmentReadinessState::WaitingForStates);
			TestFalse(TEXT("Gate closed until all replicated states arrive"), Instance->IsClientReady());

			// Simulate out-of-order FastArray arrival: Component 2 first, then Component 1.
			FEquipmentReplicatedStateList& RepList = const_cast<FEquipmentReplicatedStateList&>(Instance->GetReplicatedStates());
			FEquipmentReplicatedStateItem& Item2 = RepList.Items.AddDefaulted_GetRef();
			Item2.NodeSerialId = Instance->GetInstanceSerialId();
			Item2.ComponentIndex = 2;
			Item2.State.InitializeAs<FTestEquipmentRepState>();
			RepList.RebuildLookup();
			Instance->NotifyReplicatedStateAdded(2);
			TestEqual(TEXT("Still WaitingForStates with only Component 2"),
				Instance->GetReadinessState(), EEquipmentReadinessState::WaitingForStates);

			FEquipmentReplicatedStateItem& Item1 = RepList.Items.AddDefaulted_GetRef();
			Item1.NodeSerialId = Instance->GetInstanceSerialId();
			Item1.ComponentIndex = 1;
			Item1.State.InitializeAs<FTestEquipmentRepState>();
			RepList.RebuildLookup();
			Instance->NotifyReplicatedStateAdded(1);
			TestEqual(TEXT("Gate opens once all replicated state items arrive"),
				Instance->GetReadinessState(), EEquipmentReadinessState::Ready);
			TestTrue(TEXT("IsClientReady returns true"), Instance->IsClientReady());

			// Stateless definition opens immediately upon ResolveDefinitionForClient.
			UEquipmentDefinition* DefStateless = NewObject<UEquipmentDefinition>(GetTransientPackage());
			DefStateless->Components.AddDefaulted_GetRef().InitializeAs<FTestEquipmentComponent_NoState>();

			UEquipmentInstance* StatelessInst = NewObject<UEquipmentInstance>(GetTransientPackage());
			StatelessInst->ResolveDefinitionForClient(DefStateless);
			TestTrue(TEXT("Stateless definition is immediately ready"), StatelessInst->IsClientReady());
		});
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
