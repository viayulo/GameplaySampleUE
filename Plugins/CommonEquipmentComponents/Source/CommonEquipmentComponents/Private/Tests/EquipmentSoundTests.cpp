#if WITH_DEV_AUTOMATION_TESTS

#include "Components/EquipmentComponent_Sound.h"
#include "Components/EquipmentComponent_Resource.h"
#include "Containers/Array.h"
#include "Engine/World.h"
#include "EquipmentDefinition.h"
#include "EquipmentGameplayTags.h"
#include "EquipmentInstance.h"
#include "EquipmentLoadoutTypes.h"
#include "EquipmentLocalSystem.h"
#include "EquipmentManagerComponent.h"
#include "EquipmentGlobalSystemRegistry.h"
#include "EquipmentResourceTypes.h"
#include "EquipmentShot.h"
#include "EquipmentSlotTypes.h"
#include "EquipmentSoundTestTypes.h"
#include "GameFramework/Pawn.h"
#include "Misc/AutomationTest.h"
#include "NativeGameplayTags.h"
#include "Misc/ScopeExit.h"
#include "Sound/SoundWave.h"
#include "Tests/EquipmentTestWorld.h"
#include "UObject/UObjectGlobals.h"

UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_EquipmentStage_TestMeleeSwing, "Equipment.Stage.TestMeleeSwing");

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEquipmentLocalSoundTest, "Equipment.Common.Sound.Local",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEquipmentLocalSoundTest::RunTest(const FString&)
{
	auto* Definition{ NewObject<UEquipmentDefinition>() };
	FEquipmentLocalStep Step;
	auto& Sound{ Step.System.InitializeAs<FEquipmentLocalSystem_Sound>() };
	TArray<int32> Indices;
	TestFalse(TEXT("No sound data skips the step"), Step.Bind(*Definition, Indices));
	Definition->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_Sound>();
	Sound.SoundSelector.Occurrence = 1;
	TestFalse(TEXT("Missing second occurrence cannot bind the first"), Step.Bind(*Definition, Indices));
	Definition->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_Sound>();
	if (!TestTrue(TEXT("Bind second occurrence"), Step.Bind(*Definition, Indices) && Indices.Num() == 1)) return false;
	TestEqual(TEXT("Specific occurrence"), Indices[0], 1);

	FEquipmentLocalEvent Event;
	FEquipmentLocalScratch Scratch;
	TArray<FEquipmentLocalArgument> Inputs;
	TArray<FEquipmentLocalSignal> Signals;
	Signals.Add({ EquipmentTags::Action_Reload, { 1, 1 }, {} });
	Event.StageTag = EquipmentTags::Stage_TriggerPressed.GetTag();
	FEquipmentLocalCall Empty{ Event, Inputs, Signals, Scratch };
	Sound.Evaluate(Empty);
	Inputs.AddDefaulted();
	FEquipmentLocalCall Call{ Event, Inputs, Signals, Scratch };
	Sound.Evaluate(Call);
	TestEqual(TEXT("No input means no request"), Signals.Num(), 1);
	Inputs[0].Address = { 1, Indices[0] };
	Signals.Add({ EquipmentTags::Signal_Sound, { 1, 0 }, {} });
	Signals.Add({ EquipmentTags::Signal_Sound, { 1, 1 }, {} });
	Sound.VariantId = TEXT("Quiet");
	Sound.Evaluate(Call);
	TestTrue(TEXT("Selected default modified in place"), Signals.Num() == 3 && !Signals[1].Payload.IsValid()
		&& Signals[2].Payload.Get<FEquipmentSoundSignalPayload>().VariantId == Sound.VariantId);
	Sound.bRequireItemBalance = true;
	Sound.Evaluate(Call);
	TestEqual(TEXT("Missing required balance suppresses just the selected request"), Signals.Num(), 2);
	FEquipmentResourceReadModel Balance;
	Balance.bHasItemBalance = true;
	Balance.Amount = 1.f;
	Inputs.Add({ { 1, 2 }, FConstStructView::Make(Balance) });
	Signals.Add({ EquipmentTags::Signal_Sound, { 1, 1 }, {} });
	FEquipmentLocalCall Gated{ Event, Inputs, Signals, Scratch };
	Sound.Evaluate(Gated);
	TestEqual(TEXT("Available item balance allows request"), Signals.Num(), 3);
	Balance.Amount = 0.f;
	Sound.Evaluate(Gated);
	TestEqual(TEXT("Empty pool mutes request"), Signals.Num(), 2);
	TestTrue(TEXT("Other sounds and unrelated signals survive"),
		Signals[0].SignalTag == EquipmentTags::Action_Reload && Signals[1].Target.ComponentIndex == 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEquipmentGlobalSoundTest, "Equipment.Common.Sound.Delivery",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEquipmentGlobalSoundTest::RunTest(const FString&)
{
	using namespace EquipmentTags;
	UE::Equipment::Tests::FScopedTestWorld FixtureWorld;
	UWorld* const World{ FixtureWorld.World };
	if (!TestNotNull(TEXT("Test world"), World)) { return false; }
	World->bAllowAudioPlayback = false;
	auto* Pawn{ World->SpawnActor<APawn>() };
	auto* Manager{ NewObject<UEquipmentManagerComponent>(Pawn) };
	const auto TestSlot{ RemoveReason_Dropped.GetTag() };
	const auto OtherSlot{ RemoveReason_Consumed.GetTag() };
	auto* Registry{ NewObject<UEquipmentGlobalSystemRegistry>() };
	Registry->RegisterGlobalSystem(GetDefault<UEquipmentSoundRecordingSystem>());
	Manager->SetGlobalSystemRegistryOverrideForTest(Registry);
	Manager->SetSlotConfigsForTest({ { TestSlot, {} }, { OtherSlot, {} } });
	Manager->RegisterComponent();
	Pawn->DispatchBeginPlay();
	Manager->ApplyLoadout();
	auto* Rifle{ NewObject<UEquipmentDefinition>() };
	auto& Sound{ Rifle->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_Sound>() };
	auto* Wave{ NewObject<USoundWave>() };
	Sound.Entries.Add(Stage_TriggerPressed).Sound = Wave;
	Sound.Entries.Add(Stage_DryTrigger).Sound = Wave;
	auto& Report{ Sound.Entries.Add(Stage_ShotFired) };
	Report.Sound = Wave;
	Report.bSpatial = true;
	auto* Silent{ NewObject<UEquipmentDefinition>() };
	auto* Item{ Manager->AddEquipment({ Rifle, TestSlot, false }) };
	auto* Other{ Manager->AddEquipment({ Silent, OtherSlot, false }) };
	if (!TestNotNull(TEXT("Sound item"), Item) || !TestNotNull(TEXT("Silent item"), Other)) return false;
	TestNull(TEXT("No visual actor required"), Item->GetPrimaryVisualActor());

	int32 SilentRequests{};
	TArray<FEquipmentLocalEvent> Requests;
	TArray<FEquipmentLocalEvent> Confirmed;
	const auto Capture{ Item->OnLocalSignal.AddLambda([&](const FEquipmentLocalEvent& LocalEvent, const FEquipmentLocalSignal& Signal)
	{
		if (Signal.SignalTag == EquipmentTags::Signal_Sound && Signal.Target.ComponentIndex == 0)
		{
			(LocalEvent.bFromAuthority ? Confirmed : Requests).Add(LocalEvent);
		}
	}) };
	const auto SilentCapture{ Other->OnLocalSignal.AddLambda([&](const FEquipmentLocalEvent&, const FEquipmentLocalSignal&)
	{
		++SilentRequests;
	}) };
	ON_SCOPE_EXIT
	{
		Item->OnLocalSignal.Remove(Capture);
		Other->OnLocalSignal.Remove(SilentCapture);
	};

	FEquipmentShotSolution Shot;
	Shot.bValid = true;
	Shot.Origin = FVector{ 10., 20., 30. };
	Item->NotifyLocalStage(EquipmentTags::Stage_TriggerPressed.GetTag());
	for (int32 Attempt{ 1 }; Attempt <= 3; ++Attempt)
	{
		const FEquipmentResourceOperation Operation{ 17, Attempt, 9 };
		Item->NotifyShotFired(Operation, &Shot);
		Item->NotifyShotFired(Operation, &Shot);
		Other->NotifyShotFired(Operation, &Shot);
	}
	TestEqual(TEXT("No data suppresses just the sound"), SilentRequests, 0);
	TestEqual(TEXT("Silent rifle still fired three times"), Other->GetShotState().Sequence, 3);
	TestEqual(TEXT("Feedback never changes shot count"), Item->GetShotState().Sequence, 3);
	if (!TestEqual(TEXT("One press plus three reports"), Requests.Num(), 4) ||
		!TestEqual(TEXT("Only the three reports multicast"), Confirmed.Num(), 3)) return false;
	TestTrue(TEXT("First request is local press"), Requests[0].StageTag == EquipmentTags::Stage_TriggerPressed.GetTag());
	for (int32 Index{}; Index < Confirmed.Num(); ++Index)
	{
		const auto& LocalEvent{ Confirmed[Index] };
		TestTrue(TEXT("Report preserves stage, source, activation, attempt and origin"),
			LocalEvent.StageTag == EquipmentTags::Stage_ShotFired.GetTag() && LocalEvent.Operation.SourceId == 9 &&
			LocalEvent.Operation.ActivationId == 17 && LocalEvent.Operation.Attempt == Index + 1 &&
			LocalEvent.bHasOrigin && LocalEvent.Origin == Shot.Origin);
	}
	Item->ResolveShotAttempts({ 17, 4, 9 });
	Item->NotifyShotFired({ 17, 4, 9 }, &Shot);
	Item->NotifyLocalStage(EquipmentTags::Stage_DryTrigger.GetTag());
	TestTrue(TEXT("Rejected shot yields only the game's explicit dry request"),
		Requests.Num() == 5 && Requests.Last().StageTag == EquipmentTags::Stage_DryTrigger.GetTag() && Confirmed.Num() == 3);

	const FEquipmentResourceOperation Predicted{ 18, 1, 9 };
	Manager->SetSimulatePredictingClientForTest(true);
	Item->NotifyShotFired(Predicted, &Shot);
	Item->NotifyShotFired(Predicted, &Shot);
	Manager->SetSimulatePredictingClientForTest(false);
	TestEqual(TEXT("One predicted request"), Requests.Num(), 6);
	TestEqual(TEXT("Prediction cannot originate a spatial report"), Confirmed.Num(), 3);
	const int32 Serial{ Item->GetInstanceSerialId() };
	const auto Confirm = [&](int32 SourceSerial, FEquipmentResourceOperation Operation)
	{
		Manager->MulticastStageFeedback(Item, SourceSerial, 0, Stage_ShotFired, Signal_Sound, NAME_None,
			Shot.Origin, { SourceSerial, 0, Operation });
	};
	Confirm(Serial + 1, Predicted);
	TestEqual(TEXT("Stale serial rejected"), Confirmed.Num(), 3);
	Confirm(Serial, Predicted);
	Confirm(Serial, Predicted);
	TestEqual(TEXT("One late owner confirmation, duplicates dropped"), Confirmed.Num(), 4);
	Confirm(Serial, { 18, 1, 10 });
	TestEqual(TEXT("Distinct source survives the same activation and attempt"), Confirmed.Num(), 5);
	TestTrue(TEXT("Unslot"), Manager->RemoveEquipment(TestSlot, RemoveReason_Dropped));
	Confirm(Serial, { 18, 2, 10 });
	Item->NotifyLocalStage(EquipmentTags::Stage_TriggerPressed.GetTag());
	TestEqual(TEXT("Late delivery after removal ignored"), Confirmed.Num(), 5);
	TestEqual(TEXT("Unbound item is silent"), Requests.Num(), 6);

	auto* Blade{ NewObject<UEquipmentDefinition>() };
	auto* Preset{ NewObject<UEquipmentLocalSystemPreset>() };
	Blade->LocalSystemPreset = Preset;
	const FGameplayTag Swing{ TAG_EquipmentStage_TestMeleeSwing };
	auto& Entries{ Blade->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_Sound>().Entries };
	Entries.Add(Stage_DryTrigger).Sound = Wave;
	auto& SwingEntry{ Entries.Add(Swing) };
	SwingEntry.Sound = Wave;
	SwingEntry.Variants.Add(TEXT("Quiet"), NewObject<USoundWave>());
	SwingEntry.bSpatial = true;
	auto& Mute{ Preset->Steps.AddDefaulted_GetRef() };
	Mute.StageTag = Stage_DryTrigger;
	Mute.System.InitializeAs<FEquipmentLocalSystem_Sound>().bSuppress = true;
	auto& Select{ Preset->Steps.AddDefaulted_GetRef() };
	Select.StageTag = Swing;
	Select.System.InitializeAs<FEquipmentLocalSystem_Sound>().VariantId = TEXT("Quiet");
	auto* Sword{ Manager->AddEquipment({ Blade, TestSlot, false }) };
	if (!TestNotNull(TEXT("Melee item"), Sword)) { return false; }
	TArray<FEquipmentLocalEvent> Cues;
	const auto Handle{ Sword->OnLocalSignal.AddLambda([&](const auto& LocalEvent, const auto&) { Cues.Add(LocalEvent); }) };
	ON_SCOPE_EXIT { Sword->OnLocalSignal.Remove(Handle); };
	Sword->NotifyLocalStage(Stage_DryTrigger);
	TestEqual(TEXT("Suppressed before delivery"), Cues.Num(), 0);
	Sword->NotifyLocalStage(Swing, {}, Shot.Origin, true);
	if (!TestEqual(TEXT("Original and confirmed melee request"), Cues.Num(), 2)) { return false; }
	const auto Cue{ Cues[0].bFromAuthority ? Cues[0] : Cues[1] };
	TestTrue(TEXT("Stage, sequence and selected variant reproduced without an attempt"),
		Cue.bFromAuthority && Cue.StageTag == Swing && Cue.VariantId == TEXT("Quiet")
		&& Cue.EventId.EventSequence != 0 && !Cue.Operation.IsAttempt());
	Manager->MulticastStageFeedback(Sword, Sword->GetInstanceSerialId(), 0, Swing,
		Signal_Sound, Cue.VariantId, Cue.Origin, Cue.EventId);
	TestEqual(TEXT("Repeated non-firing sequence ignored"), Cues.Num(), 2);
	Sword->NotifyLocalStage(Swing, {}, Shot.Origin, true);
	TestEqual(TEXT("Distinct swings survive"), Cues.Num(), 4);
	const auto Cleanup{ Sword->OnUnslottedNative.AddLambda([Sword]()
	{
		Sword->NotifyLocalStage(EquipmentTags::Stage_DryTrigger);
	}) };
	TestTrue(TEXT("Remove blade"), Manager->RemoveEquipment(TestSlot, RemoveReason_Dropped));
	Sword->OnUnslottedNative.Remove(Cleanup);
	TestEqual(TEXT("Teardown cannot bypass suppression after unbinding"), Cues.Num(), 4);

	auto* Suppressor{ NewObject<UEquipmentDefinition>() };
	Suppressor->PartRole = EEquipmentPartRole::HostModifier;
	auto& Replacement{ Suppressor->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_Sound>() };
	Replacement.bOverridesHostComponent = true;
	Replacement.Entries.Add(Stage_ShotFired).Sound = Wave;
	auto& Mount{ Rifle->AttachmentSlots.AddDefaulted_GetRef() };
	Mount.SlotTag = AttachSlot_Muzzle;
	Mount.DefaultPart = Suppressor;
	auto* QuietPreset{ NewObject<UEquipmentLocalSystemPreset>() };
	auto& Step{ QuietPreset->Steps.AddDefaulted_GetRef() };
	Step.StageTag = Stage_ShotFired;
	auto& SelectQuiet{ Step.System.InitializeAs<FEquipmentLocalSystem_Sound>() };
	SelectQuiet.SoundSelector.Scope = EEquipmentSelectorScope::EffectiveInPartition;
	SelectQuiet.VariantId = TEXT("Quiet");
	Rifle->LocalSystemPreset = QuietPreset;
	auto* Mounted{ Manager->AddEquipment({ Rifle, TestSlot, false }) };
	auto* Tip{ Mounted ? Mounted->FindAttachedPart(AttachSlot_Muzzle) : nullptr };
	if (!TestNotNull(TEXT("Suppressor"), Tip)) { return false; }
	TArray<FEquipmentLocalSignal> Defaults;
	const auto Listen{ [&](const FEquipmentLocalEvent&, const FEquipmentLocalSignal& Signal) { Defaults.Add(Signal); } };
	const auto GunListener{ Mounted->OnLocalSignal.AddLambda(Listen) };
	const auto TipListener{ Tip->OnLocalSignal.AddLambda(Listen) };
	Mounted->NotifyLocalStage(Stage_ShotFired);
	TestTrue(TEXT("One overridden report at the effective address"), Defaults.Num() == 1
		&& Defaults[0].Target.NodeSerialId == Tip->GetInstanceSerialId()
		&& Defaults[0].Payload.Get<FEquipmentSoundSignalPayload>().VariantId == TEXT("Quiet"));
	Tip->NotifyLocalStage(Stage_DryTrigger);
	TestTrue(TEXT("A modifier can emit the unoverridden rifle dry trigger"), Defaults.Num() == 2
		&& Defaults.Last().Target.NodeSerialId == Mounted->GetInstanceSerialId());
	Mounted->OnLocalSignal.Remove(GunListener);
	Tip->OnLocalSignal.Remove(TipListener);
	return true;
}

#endif
