#if WITH_DEV_AUTOMATION_TESTS

#include "EquipmentLocalSystemTestTypes.h"

#include "EquipmentDefinition.h"
#include "EquipmentGlobalContext.h"
#include "EquipmentInstance.h"
#include "EquipmentLocalSystem.h"
#include "Misc/AutomationTest.h"
#include "Trigger/EquipmentComponent_TriggerMode.h"
#include "Trigger/TriggerMode_Instant.h"
#include "UObject/UObjectGlobals.h"

#include <type_traits>
#include <utility>

namespace UE::Equipment::LocalTests
{
	template <typename T>
	concept HasOwner = requires(T& Value) { Value.GetOwner(); }
		|| requires(T& Value) { Value.GetEquipmentInstance(); }
		|| requires(T& Value) { Value.Instance; }
		|| requires(T& Value) { Value.Manager; };

	template <typename T>
	concept CanEditRow = requires(T& Item) { Item.GetMutableLocalStateView(0); }
		|| requires(T& Item) { Item.GetMutableReplicatedStateView(0); }
		|| requires(T& Item) { Item.MarkReplicatedStateDirty(0); };

	static_assert(!HasOwner<FEquipmentComponent> && !HasOwner<FEquipmentComponent_TriggerMode>);
	static_assert(!HasOwner<FEquipmentLocalCall> && !HasOwner<FEquipmentLocalSystem> && !HasOwner<FEquipmentLocalArgument>);
	static_assert(!CanEditRow<UEquipmentInstance>);
	static_assert(std::is_same_v<decltype(std::declval<UEquipmentInstance&>()
		.FindStateForComponent<FEquipmentComponent_TriggerMode, FComponentLocalState_TriggerMode>()),
		const FComponentLocalState_TriggerMode*>);

	static const FEquipmentTriggerRuntimeState& Runtime(const UEquipmentInstance& Item, int32 Index)
	{
		return Item.GetLocalStateView(Index).Get<FComponentLocalState_TriggerMode>().Runtime;
	}

	static UEquipmentDefinition* MakeDefinition()
	{
		auto* Definition{ NewObject<UEquipmentDefinition>() };
		Definition->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_TriggerMode>()
			.SupportedModes.AddDefaulted_GetRef().InitializeAs<FTriggerMode_Instant>();
		Definition->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_TriggerMode>()
			.SupportedModes.AddDefaulted_GetRef().InitializeAs<FTestEquipmentRateMode>();
		return Definition;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEquipmentOwnershipTest, "Equipment.Core.Foundation.ComponentOwnership",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEquipmentOwnershipTest::RunTest(const FString&)
{
	using namespace UE::Equipment::LocalTests;
	auto* Definition{ MakeDefinition() };
	auto* A{ NewObject<UEquipmentInstance>() };
	auto* B{ NewObject<UEquipmentInstance>() };
	A->InitializeFromDefinition(*Definition);
	B->InitializeFromDefinition(*Definition);
	FEquipmentTriggerOutput Result;
	FEquipmentTriggerInput Input;
	Input.Now = 9.0;
	TestTrue(TEXT("First trigger available"), A->HasTrigger({ NAME_None, 0 }));
	TestFalse(TEXT("No write from query"), Runtime(*A, 0).bTriggerHeld);
	TestFalse(TEXT("Negative occurrence"), A->DispatchTrigger({ NAME_None, -1 }, Input, Result));
	TestFalse(TEXT("Missing occurrence"), A->DispatchTrigger({ NAME_None, 2 }, Input, Result));
	TestTrue(TEXT("Trigger without preset"), A->DispatchTrigger({ NAME_None, 1 }, Input, Result));
	TestTrue(TEXT("Updates selected occurrence"), Runtime(*A, 1).bTriggerHeld);
	TestEqual(TEXT("Unmodified rate"), Result.NextDeadline, 10.0);
	TestFalse(TEXT("Sibling untouched"), Runtime(*A, 0).bTriggerHeld);
	TestFalse(TEXT("Other item untouched"), Runtime(*B, 1).bTriggerHeld);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEquipmentLocalSystemsTest, "Equipment.Core.LocalSystems.Schedule",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEquipmentLocalSystemsTest::RunTest(const FString&)
{
	using namespace UE::Equipment::LocalTests;
	// Verify named inputs through the same schedule, before and after a reorder.
	{
		auto* Definition{ MakeDefinition() };
		Definition->Components[0].GetMutable<FEquipmentComponent_TriggerMode>().ComponentId = TEXT("Primary");
		Definition->Components[1].GetMutable<FEquipmentComponent_TriggerMode>().ComponentId = TEXT("Alternate");
		auto* Preset{ NewObject<UEquipmentLocalSystemPreset>() };
		auto& Step{ Preset->Steps.AddDefaulted_GetRef() };
		Step.StageTag = EquipmentTags::Stage_PrepareTrigger;
		auto& Rates{ Step.System.InitializeAs<FEquipmentLocalSystem_TriggerRates>() };
		Rates.TriggerSelector.ComponentId = TEXT("Alternate");
		Rates.TriggerRateMultiplier = 3.f;
		Definition->LocalSystemPreset = Preset;
		for (const int32 Expected : { 1, 0 })
		{
			if (Expected == 0) { Definition->Components.Swap(0, 1); }
			auto* Item{ NewObject<UEquipmentInstance>() };
			Item->InitializeFromDefinition(*Definition);
			Item->BindLocalSystems();
			FEquipmentTriggerInput Input;
			Input.Now = 4.0;
			FEquipmentTriggerOutput Result;
			TestFalse(TEXT("No fallback to first trigger"), Item->HasTrigger({ FName{ TEXT("Missing") }, 0 }));
			TestTrue(TEXT("Dispatch named trigger"), Item->DispatchTrigger(Rates.TriggerSelector, Input, Result));
			TestEqual(TEXT("Preset follows the selected row"), Runtime(*Item, Expected).LastTriggerTime, 3.0);
			TestFalse(TEXT("Sibling untouched"), Runtime(*Item, 1 - Expected).bTriggerHeld);
			Item->UnbindLocalSystems();
		}
	}

	auto* Definition{ MakeDefinition() };
	auto* Preset{ NewObject<UEquipmentLocalSystemPreset>() };
	auto* A{ NewObject<UEquipmentInstance>() };
	auto* B{ NewObject<UEquipmentInstance>() };
	A->InitializeFromDefinition(*Definition);
	B->InitializeFromDefinition(*Definition);
	TArray<FEquipmentLocalSignal> Observed;
	const auto Record{ [&](const FEquipmentLocalEvent&, const FEquipmentLocalSignal& Output) { Observed.Add(Output); } };
	A->OnLocalSignal.AddLambda(Record);
	B->OnLocalSignal.AddLambda(Record);
	A->BindLocalSystems();
	A->NotifyLocalStage(EquipmentTags::Stage_TriggerPressed);
	TestTrue(TEXT("Omitted preset"), Observed.IsEmpty());

	const auto Add{ [&](FName Label, int32 Occurrence, FGameplayTag Stage)
	{
		auto& Step{ Preset->Steps.AddDefaulted_GetRef() };
		Step.StageTag = Stage;
		auto& Settings{ Step.System.InitializeAs<FTestEquipmentLocalStep>() };
		Settings.Label = Label;
		Settings.Occurrence = Occurrence;
	} };
	Add(TEXT("First"), 1, EquipmentTags::Stage_TriggerPressed);
	Add(TEXT("Skip"), 2, EquipmentTags::Stage_TriggerPressed);
	Add(TEXT("Second"), 0, EquipmentTags::Stage_TriggerPressed);
	Add(TEXT("First"), 1, EquipmentTags::Stage_Unslotted);
	Add(TEXT("Second"), 0, EquipmentTags::Stage_Unslotted);
	auto& Prepare{ Preset->Steps.AddDefaulted_GetRef() };
	Prepare.StageTag = EquipmentTags::Stage_PrepareTrigger;
	auto& Rates{ Prepare.System.InitializeAs<FEquipmentLocalSystem_TriggerRates>() };
	Rates.TriggerSelector.Occurrence = 1;
	Rates.TriggerRateMultiplier = 3.f;
	Rates.ChargeRateMultiplier = 2.f;
	Definition->LocalSystemPreset = Preset;
	A->BindLocalSystems();
	B->BindLocalSystems();

	FEquipmentTriggerInput Input;
	Input.Now = 9.0;
	Input.TriggerRate = 2.f;
	FEquipmentTriggerOutput Result;
	TestTrue(TEXT("Selected trigger evaluates"), A->DispatchTrigger({ NAME_None, 1 }, Input, Result));
	TestEqual(TEXT("Rate multiplied"), Runtime(*A, 1).LastTriggerTime, 6.0);
	TestEqual(TEXT("Charge scaled"), Result.NextDeadline, 9.5);
	TestEqual(TEXT("Input remains unchanged"), Input.TriggerRate, 2.f);
	TestFalse(TEXT("Other trigger untouched"), Runtime(*A, 0).bTriggerHeld);
	TestFalse(TEXT("Other item untouched"), Runtime(*B, 1).bTriggerHeld);

	Preset->Steps.Swap(0, 2);
	A->NotifyLocalStage(EquipmentTags::Stage_TriggerPressed);
	A->NotifyLocalStage(EquipmentTags::Stage_TriggerPressed);
	B->NotifyLocalStage(EquipmentTags::Stage_TriggerPressed);
	if (!TestEqual(TEXT("Missing required input skips one step"), Observed.Num(), 6)) { return false; }
	TestEqual(TEXT("Pinned first step"), Observed[0].Payload.Get<FTestEquipmentSignal>().Label, FName{ TEXT("First") });
	TestEqual(TEXT("Pinned second step"), Observed[1].Payload.Get<FTestEquipmentSignal>().Label, FName{ TEXT("Second") });
	TestEqual(TEXT("Second occurrence"), Observed[0].Target.ComponentIndex, 1);
	TestTrue(TEXT("Reads copied held state"), Observed[0].Payload.Get<FTestEquipmentSignal>().bHeld);
	TestFalse(TEXT("Sibling held state independent"), Observed[1].Payload.Get<FTestEquipmentSignal>().bHeld);
	TestEqual(TEXT("Second invocation"), Observed[2].Payload.Get<FTestEquipmentSignal>().Count, 2.0);
	TestEqual(TEXT("Independent scratch"), Observed[4].Payload.Get<FTestEquipmentSignal>().Count, 1.0);
	TestFalse(TEXT("Other copy independent"), Observed[4].Payload.Get<FTestEquipmentSignal>().bHeld);

	Observed.Reset();
	bool bQueued{};
	const auto Listener{ B->OnLocalSignal.AddLambda([&](const FEquipmentLocalEvent&, const FEquipmentLocalSignal&)
	{
		if (!bQueued)
		{
			bQueued = true;
			B->NotifyLocalStage(EquipmentTags::Stage_TriggerPressed);
		}
	}) };
	B->NotifyLocalStage(EquipmentTags::Stage_TriggerPressed);
	B->OnLocalSignal.Remove(Listener);
	if (!TestEqual(TEXT("Nested emission runs once"), Observed.Num(), 4)) { return false; }
	TestEqual(TEXT("Current stage completes first"), Observed[1].Payload.Get<FTestEquipmentSignal>().Label, FName{ TEXT("Second") });
	TestEqual(TEXT("FIFO restarts at first step"), Observed[2].Payload.Get<FTestEquipmentSignal>().Label, FName{ TEXT("First") });

	Observed.Reset();
	A->NotifyLocalStage(EquipmentTags::Stage_Unslotted);
	A->UnbindLocalSystems();
	A->NotifyLocalStage(EquipmentTags::Stage_TriggerPressed);
	if (!TestEqual(TEXT("No callbacks after teardown"), Observed.Num(), 2)) { return false; }
	TestEqual(TEXT("Reverse cleanup"), Observed[0].Payload.Get<FTestEquipmentSignal>().Label, FName{ TEXT("Second") });
	Observed.Reset();
	A->BindLocalSystems();
	A->OnLocalSignal.AddLambda([A](const auto& Event, const auto&)
	{
		if (Event.StageTag == EquipmentTags::Stage_TriggerPressed)
		{
			A->NotifyLocalStage(EquipmentTags::Stage_TriggerPressed);
			A->NotifyLocalStage(EquipmentTags::Stage_Unslotted);
			A->UnbindLocalSystems();
		}
	});
	A->NotifyLocalStage(EquipmentTags::Stage_TriggerPressed);
	if (!TestEqual(TEXT("Reentrant removal emits both cleanup signals and cancels pending work"), Observed.Num(), 3)) { return false; }
	TestEqual(TEXT("New binding sees edit"), Observed[0].Payload.Get<FTestEquipmentSignal>().Label, FName{ TEXT("Second") });
	TestEqual(TEXT("New scratch"), Observed[0].Payload.Get<FTestEquipmentSignal>().Count, 1.0);
	A->OnLocalSignal.Clear();
	B->OnLocalSignal.Clear();
	B->UnbindLocalSystems();
	return true;
}

#endif
