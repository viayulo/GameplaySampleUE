#include "EquipmentLocalProjectionTestTypes.h"

#include "Components/EquipmentComponent_Resource.h"
#include "Components/EquipmentComponent_Spread.h"
#include "EquipmentComponentSelector.h"
#include "EquipmentDefinition.h"
#include "EquipmentGameplayTags.h"
#include "EquipmentInstance.h"
#include "EquipmentLoadoutTypes.h"
#include "EquipmentManagerComponent.h"
#include "GameplayTagContainer.h"
#include "Logging/LogVerbosity.h"
#include "Misc/AutomationTest.h"
#include "Misc/DataValidation.h"
#include "Misc/ScopeExit.h"
#include "NativeGameplayTags.h"
#include "Tests/EquipmentTestManager.h"
#include "Trigger/EquipmentComponent_TriggerMode.h"
#include "Trigger/TriggerMode_Instant.h"
#include "UObject/NameTypes.h"
#include "UObject/UObjectGlobals.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(EquipmentLocalProjectionTestTypes)

void FSampleMeleeStep::DescribeInputs(TArray<FEquipmentLocalRequirement>& Out) const
{
	Out.Add({ FEquipmentComponent_TriggerMode::StaticStruct(), {} });
	if (bReadUnsafeModel)
	{
		Out.Add({ FSampleUnsafeLocalComponent::StaticStruct(), {} });
	}
}

void FSampleMeleeStep::Evaluate(FEquipmentLocalCall& Call) const
{
	if (auto* Attempt{ Call.MutablePayload.GetPtr<FSampleMeleeSwing>() })
	{
		if (Ordinal == 1) { Attempt->Details.AddDefaulted_GetRef().InitializeAs<FSampleUnsafeLocalLeaf>(); }
		else { Attempt->Details.Reset(); }
		return;
	}
	const auto* Swing{ Call.Event.Payload.GetPtr<FSampleMeleeSwing>() };
	if (!Swing || Call.MutablePayload.IsValid() || Call.Inputs.IsEmpty()) { return; }
	if (bEmitUnsafeSignal)
	{
		auto& Unsafe{ Call.Signals.AddDefaulted_GetRef() };
		Unsafe.SignalTag = Call.Event.StageTag;
		Unsafe.Target = Call.Inputs[0].Address;
		Unsafe.Payload.InitializeAs<FSampleUnsafeLocalSignal>();
	}
	auto& Signal{ Call.Signals.AddDefaulted_GetRef() };
	Signal.SignalTag = Call.Event.StageTag;
	Signal.Target = Call.Inputs[0].Address;
	auto& Hit{ Signal.Payload.InitializeAs<FSampleMeleeHit>() };
	Hit.Value = Swing->Strength * 10 + Ordinal;
	Hit.EarlierHits = Call.Signals.Num() - 1;
}

void FSampleProjectedRateStep::DescribeInputs(TArray<FEquipmentLocalRequirement>& Out) const
{
	// Declare arguments in a different order from the definition.
	Out.Add({ FEquipmentComponent_Spread::StaticStruct(), {} });
	Out.Add({ FEquipmentComponent_Resource::StaticStruct(), { TEXT("Feed") } });
	Out.Add({ FEquipmentComponent_TriggerMode::StaticStruct(), {} });
}

void FSampleProjectedRateStep::Evaluate(FEquipmentLocalCall& Call) const
{
	auto* Rates{ Call.MutablePayload.GetPtr<FEquipmentLocalTriggerRates>() };
	if (!Rates || Call.Inputs.Num() != 3 || Rates->Target != Call.Inputs[2].Address) { return; }
	const auto* Spread{ Call.Inputs[0].ReadModel.GetPtr<FEquipmentSpreadReadModel>() };
	const auto* Resource{ Call.Inputs[1].ReadModel.GetPtr<FEquipmentResourceReadModel>() };
	const auto* Trigger{ Call.Inputs[2].ReadModel.GetPtr<FEquipmentTriggerReadModel>() };
	if (!Spread || !Resource || !Resource->bHasItemBalance || !Trigger || Trigger->bTriggerHeld) { return; }
	Rates->TriggerRate = Resource->Amount;
	Rates->ChargeRate = 1.0f + Spread->BurstCount;
	Call.Signals.Add({ Call.Event.StageTag, Rates->Target, {} });
}

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

namespace EquipmentProjectionTests
{
	FGameplayTag MeleeStage()
	{
		// Only runtime modules may declare native tags. Common registers this in development tests.
		return FGameplayTag::RequestGameplayTag(TEXT("Equipment.Stage.TestMeleeSwing"));
	}

	TInstancedStruct<FEquipmentStagePayload> Swing(int32 Strength)
	{
		TInstancedStruct<FEquipmentStagePayload> Value;
		Value.InitializeAs<FSampleMeleeSwing>().Strength = Strength;
		return Value;
	}

	struct FFixture
	{
		const FGameplayTag Slot{ EquipmentTags::RemoveReason_ReturnedToInventory };
		UEquipmentDefinition* Definition{ NewObject<UEquipmentDefinition>() };
		UEquipmentLocalSystemPreset* Preset{ NewObject<UEquipmentLocalSystemPreset>() };
		UEquipmentManagerComponent* Manager{ UE::Equipment::Tests::MakeTestManager({ Slot }) };

		FFixture()
		{
			Definition->AllowedSlotTags.AddTag(Slot);
			Definition->WieldingRule.PreferredWieldingPoint = EquipmentTags::RemoveReason_OwnerDestroyed;
			Definition->LocalSystemPreset = Preset;
			Definition->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_TriggerMode>()
				.SupportedModes.AddDefaulted_GetRef().InitializeAs<FTriggerMode_Instant>();
			Manager->SetWorldTimeOverrideForTest(10.0);
		}

		~FFixture()
		{
			if (Manager->GetSlotInstance(Slot))
			{
				Manager->RemoveEquipment(Slot, EquipmentTags::RemoveReason_Dropped);
			}
		}

		FSampleMeleeStep& AddSwingStep(int32 Ordinal)
		{
			auto& Step{ Preset->Steps.AddDefaulted_GetRef() };
			Step.StageTag = MeleeStage();
			auto& System{ Step.System.InitializeAs<FSampleMeleeStep>() };
			System.Ordinal = Ordinal;
			return System;
		}

		UEquipmentInstance* Equip()
		{
			auto* Item{ Manager->AddEquipment({ Definition, Slot, true }) };
			if (Item) { Manager->CompleteTransitionForTest(Slot); }
			return Item;
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEquipmentLocalProjectionBoundaryTest, "GameplaySampleNet.Equipment.LocalSystems.ValueBoundary",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEquipmentLocalProjectionBoundaryTest::RunTest(const FString&)
{
	using namespace EquipmentProjectionTests;
	const auto Stage{ MeleeStage() };
	if (!TestTrue(TEXT("The test stage is a real Equipment.Stage child"), FEquipmentLocalStageTraits::IsStage(Stage))) { return false; }
	if (!TestFalse(TEXT("Reject unsafe schema before registration"),
		FEquipmentLocalStageTraits::Register(Stage, { EEquipmentStageDeliveryPolicy::DeferredNotification,
			false, FSampleUnsafeLocalStage::StaticStruct() })))
	{
		FEquipmentLocalStageTraits::Unregister(Stage);
		return false;
	}

	FFixture Fixture;
	FEquipmentLocalStep UnsafeStep;
	UnsafeStep.StageTag = Stage;
	UnsafeStep.System.InitializeAs<FSampleMeleeStep>().AuthoredValue.InitializeAs<FSampleUnsafeLocalLeaf>();
	TArray<int32> Indices;
	TestFalse(TEXT("Authored objects cannot enter a pinned Local step"), UnsafeStep.Bind(*Fixture.Definition, Indices));
	Fixture.AddSwingStep(1).bEmitUnsafeSignal = true;
	Fixture.AddSwingStep(2);
	FDataValidationContext Clean;
	TestTrue(TEXT("Control definition validates"), Fixture.Definition->IsDataValid(Clean) == EDataValidationResult::Valid);
	Fixture.Definition->Components.AddDefaulted_GetRef().InitializeAs<FSampleUnsafeLocalComponent>();
	Fixture.AddSwingStep(3).bReadUnsafeModel = true;
	FDataValidationContext Unsafe;
	TestTrue(TEXT("Nested UObject references invalidate the published read model"),
		Fixture.Definition->IsDataValid(Unsafe) == EDataValidationResult::Invalid);
	TestEqual(TEXT("Only the unsafe model fails validation"), Unsafe.GetNumErrors(), 1u);

	auto* Item{ Fixture.Equip() };
	if (!TestNotNull(TEXT("Runtime still handles a definition bypassing editor validation"), Item)) { return false; }
	TArray<int32> Hits;
	const auto Listener{ Item->OnLocalSignal.AddLambda([&](const auto&, const FEquipmentLocalSignal& Signal)
	{
		const auto* Hit{ Signal.Payload.GetPtr<FSampleMeleeHit>() };
		if (TestNotNull(TEXT("External listeners see only safe signals"), Hit))
		{
			Hits.Add(Hit->Value);
			if (Hit->Value == 42) { TestEqual(TEXT("Next step sees no unsafe request"), Hit->EarlierHits, 1); }
		}
	}) };
	ON_SCOPE_EXIT { Item->OnLocalSignal.Remove(Listener); };

	AddExpectedMessagePlain(TEXT("Invalid notification payload or policy for Equipment.Stage.TestMeleeSwing"),
		ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 3);
	TInstancedStruct<FEquipmentStagePayload> Bad;
	auto& References{ Bad.InitializeAs<FSampleUnsafeLocalStage>().Nested.Objects };
	TestFalse(TEXT("Empty array cannot conceal a forbidden element type"), Item->NotifyLocalStage(Stage, Bad));
	References.Add(Fixture.Definition);
	TestFalse(TEXT("A populated nested reference never dispatches"), Item->NotifyLocalStage(Stage, Bad));
	auto Dynamic{ Swing(4) };
	auto& Details{ Dynamic.GetMutable<FSampleMeleeSwing>().Details };
	Details.AddDefaulted_GetRef().InitializeAs<FSampleMeleeHit>();
	Details.AddDefaulted_GetRef().InitializeAs<FSampleUnsafeLocalLeaf>().Objects.Add(Item);
	TestFalse(TEXT("Inspect every runtime type inside an array of instanced structs"), Item->NotifyLocalStage(Stage, Dynamic));
	TestTrue(TEXT("Rejected events never reached handlers"), Hits.IsEmpty());
	Details.RemoveAt(1);
	TestTrue(TEXT("The same schema with safe contents dispatches"), Item->NotifyLocalStage(Stage, Dynamic));
	TestTrue(TEXT("Only steps with safe inputs deliver safe output"), Hits == TArray<int32>{ 41, 42 });
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEquipmentMultiProjectionTest, "GameplaySampleNet.Equipment.LocalSystems.PrepareTriggerReadModels",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEquipmentMultiProjectionTest::RunTest(const FString&)
{
	using namespace EquipmentProjectionTests;
	FFixture Fixture;
	auto& Pool{ Fixture.Definition->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_Resource>() };
	Pool.ComponentId = TEXT("Feed");
	Pool.InitialAmount = Pool.MaxCapacity = 4.0f;
	Pool.RefillMode = EEquipmentResourceRefillMode::None;
	Fixture.Definition->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_Spread>();
	auto& Step{ Fixture.Preset->Steps.AddDefaulted_GetRef() };
	Step.StageTag = EquipmentTags::Stage_PrepareTrigger;
	Step.System.InitializeAs<FSampleProjectedRateStep>();
	auto* Item{ Fixture.Equip() };
	if (!TestNotNull(TEXT("Equip projected inputs"), Item)) { return false; }
	int32 Notifications{};
	const auto Listener{ Item->OnLocalSignal.AddLambda([&](const auto& Event, const auto&)
	{
		if (Event.StageTag == EquipmentTags::Stage_PrepareTrigger) { ++Notifications; }
	}) };
	ON_SCOPE_EXIT { Item->OnLocalSignal.Remove(Listener); };

	const auto CheckRates{ [&](float ExpectedAmount, float ExpectedCharge)
	{
		FEquipmentLocalTriggerRates Rates;
		Rates.Target = { Item->GetInstanceSerialId(), 0 };
		TestTrue(TEXT("Synchronous evaluation accepts the borrowed rates"),
			Item->EvaluateLocalStageSync(EquipmentTags::Stage_PrepareTrigger, FStructView::Make(Rates)));
		TestEqual(TEXT("Feed projection controls fire rate"), Rates.TriggerRate, ExpectedAmount);
		TestEqual(TEXT("Spread projection includes the current burst"), Rates.ChargeRate, ExpectedCharge);
	} };
	CheckRates(4.0f, 1.0f);
	if (!TestTrue(TEXT("Pay for one shot"), Item->CommitConsumeResource({}, 1.0f))) { return false; }
	Item->NotifyShotFired();
	CheckRates(3.0f, 2.0f);
	TestEqual(TEXT("Synchronous evaluations cannot leak notifications"), Notifications, 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEquipmentGenreStageTest, "GameplaySampleNet.Equipment.LocalSystems.CustomMeleeStage",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEquipmentGenreStageTest::RunTest(const FString&)
{
	using namespace EquipmentProjectionTests;
	const auto Stage{ MeleeStage() };
	FFixture Fixture;
	Fixture.AddSwingStep(1);
	Fixture.AddSwingStep(2);
	auto* Item{ Fixture.Equip() };
	if (!TestNotNull(TEXT("Equip custom-step preset"), Item)) { return false; }
	TArray<int32> Observed;
	const auto Listener{ Item->OnLocalSignal.AddLambda([&](const FEquipmentLocalEvent& Event, const FEquipmentLocalSignal& Signal)
	{
		const auto* Hit{ Signal.Payload.GetPtr<FSampleMeleeHit>() };
		if (!Hit) { return; }
		TestTrue(TEXT("Custom tag and input binding survive dispatch"),
			Event.StageTag == Stage && Signal.SignalTag == Stage && Signal.Target.ComponentIndex == 0);
		Observed.Add(Hit->Value);
		if (Observed.Num() == 1)
		{
			auto Next{ Swing(7) };
			TestTrue(TEXT("Nested event enqueued"), Item->NotifyLocalStage(Stage, Next));
			Next.GetMutable<FSampleMeleeSwing>().Strength = 9;
			TestEqual(TEXT("Nested stage waits for current delivery"), Observed.Num(), 1);
		}
	}) };
	ON_SCOPE_EXIT { Item->OnLocalSignal.Remove(Listener); };

	TestFalse(TEXT("Only native cleanup can terminate the schedule"), FEquipmentLocalStageTraits::Register(Stage,
		{ EEquipmentStageDeliveryPolicy::TerminalNotification, false, nullptr }));
	TestTrue(TEXT("Unregistered genre stage runs"), Item->NotifyLocalStage(Stage, Swing(2)));
	TestTrue(TEXT("Default order then owned deferred payload"), Observed == TArray<int32>{ 21, 22, 71, 72 });
	if (!TestTrue(TEXT("Register a reverse typed genre notification"), FEquipmentLocalStageTraits::Register(Stage,
		{ EEquipmentStageDeliveryPolicy::DeferredNotification, true, FSampleMeleeSwing::StaticStruct() }))) { return false; }
	ON_SCOPE_EXIT { FEquipmentLocalStageTraits::Unregister(Stage); };
	AddExpectedMessagePlain(TEXT("Invalid notification payload or policy for Equipment.Stage.TestMeleeSwing"), ELogVerbosity::Warning);
	TestFalse(TEXT("Reject an event missing the declared type"), Item->NotifyLocalStage(Stage));
	TestTrue(TEXT("Registered genre stage dispatches"), Item->NotifyLocalStage(Stage, Swing(3)));
	TestTrue(TEXT("Reverse order honors custom traits"), Observed == TArray<int32>{ 21, 22, 71, 72, 32, 31 });
	FEquipmentLocalStageTraits::Unregister(Stage);
	if (!TestTrue(TEXT("Register mutable custom stage"), FEquipmentLocalStageTraits::Register(Stage,
		{ EEquipmentStageDeliveryPolicy::SynchronousEvaluation, false, FSampleMeleeSwing::StaticStruct() }))) { return false; }
	FSampleMeleeSwing Attempt;
	TestFalse(TEXT("Reject unsafe output before a second step can observe or clear it"),
		Item->EvaluateLocalStageSync(Stage, FStructView::Make(Attempt)));
	TestTrue(TEXT("Unsafe nested output never reaches caller"), Attempt.Details.IsEmpty());
	return true;
}

#endif
