#if WITH_DEV_AUTOMATION_TESTS

#include "Components/BoxComponent.h"
#include "Components/EquipmentComponent_Spread.h"
#include "Components/SceneComponent.h"
#include "Curves/KeyHandle.h"
#include "Curves/RichCurve.h"
#include "Engine/EngineTypes.h"
#include "Engine/World.h"
#include "EquipmentAttachmentTypes.h"
#include "EquipmentComponent.h"
#include "EquipmentDefinition.h"
#include "EquipmentGameplayTags.h"
#include "EquipmentInstance.h"
#include "EquipmentLoadoutTypes.h"
#include "EquipmentManagerComponent.h"
#include "EquipmentResourceTypes.h"
#include "EquipmentShot.h"
#include "EquipmentSlotTypes.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GameplayTagContainer.h"
#include "Math/Rotator.h"
#include "Math/Vector.h"
#include "Misc/AutomationTest.h"
#include "Spread/EquipmentSpread.h"
#include "Spread/EquipmentSpreadProfile.h"
#include "StructUtils/InstancedStruct.h"
#include "Tests/EquipmentTestManager.h"
#include "Tests/EquipmentTestWorld.h"
#include "UObject/UObjectGlobals.h"

BEGIN_DEFINE_SPEC(FEquipmentSpreadSpec, "Equipment.Common.Spread",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
END_DEFINE_SPEC(FEquipmentSpreadSpec)

void FEquipmentSpreadSpec::Define()
{
	using namespace UE::Equipment::Spread;

	It("accumulates once per shot, caps, recovers lazily and resets burst strength", [this]()
	{
		UEquipmentSpreadProfile* const Profile{ NewObject<UEquipmentSpreadProfile>() };
		Profile->SpreadByShot.EditorCurveData.Reset();
		Profile->SpreadByShot.EditorCurveData.AddKey(0.0f, 0.0f);
		Profile->SpreadByShot.EditorCurveData.AddKey(1.0f, 0.0f);
		Profile->SpreadByShot.EditorCurveData.AddKey(2.0f, 1.0f);
		Profile->SpreadPerShot = 0.2f;
		Profile->MaxSpreadAngle = 0.5f;
		Profile->RecoveryDelay = 0.125f;
		Profile->RecoveryDuration = 0.25f;
		Profile->ADSMultiplier = 0.5f;
		FComponentState_Spread State;
		Advance(State, *Profile, 1.0);
		Advance(State, *Profile, 1.0);
		TestEqual(TEXT("Opening pair"), State.Bloom, 0.0f);
		Advance(State, *Profile, 1.0);
		TestEqual(TEXT("Held through delay"), Angle(State, *Profile, 1.1, false, false), 0.2f);
		TestEqual(TEXT("Combined modifiers"), Angle(State, *Profile, 1.1, true, true), 0.15f);
		Advance(State, *Profile, 1.0);
		Advance(State, *Profile, 1.0);
		TestEqual(TEXT("Capped"), State.Bloom, 0.5f);
		TestEqual(TEXT("Halfway"), Angle(State, *Profile, 1.25, false, false), 0.25f);
		Profile->RecoveryProgress.EditorCurveData.AddKey(0.0f, 0.0f);
		Profile->RecoveryProgress.EditorCurveData.AddKey(0.5f, 0.75f);
		Profile->RecoveryProgress.EditorCurveData.AddKey(1.0f, 1.0f);
		TestEqual(TEXT("Recovery curve"), Angle(State, *Profile, 1.25, false, false), 0.125f);
		Advance(State, *Profile, 1.25);
		TestEqual(TEXT("Interrupted recovery keeps residual"), State.Bloom, 0.325f);
		Advance(State, *Profile, 1.625);
		TestEqual(TEXT("Fresh burst"), State.Bloom, 0.0f);
	});

	It("advances one spread state per shot using the winning modifier's tuning", [this]()
	{
		using namespace EquipmentTags;
		for (const bool bHostSpread : { false, true })
		{
			auto* Manager{ UE::Equipment::Tests::MakeTestManager({ RemoveReason_Dropped }) };
			Manager->SetWorldTimeOverrideForTest(1.0);
			auto* Def{ NewObject<UEquipmentDefinition>() };
			if (bHostSpread)
			{
				Def->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_Spread>();
			}
			for (const FGameplayTag MountSlot : { AttachSlot_Barrel.GetTag(), AttachSlot_Optic.GetTag(), AttachSlot_Underbarrel.GetTag() })
			{
				auto* PartDef{ NewObject<UEquipmentDefinition>() };
				PartDef->PartRole = MountSlot == AttachSlot_Underbarrel ? EEquipmentPartRole::IndependentSubEquipment : EEquipmentPartRole::HostModifier;
				auto& Spread{ PartDef->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_Spread>() };
				Spread.bOverridesHostComponent = true;
				auto* Profile{ NewObject<UEquipmentSpreadProfile>() };
				Profile->SpreadByShot.EditorCurveData.Reset();
				Profile->MaxSpreadAngle = 1.0f;
				Profile->SpreadPerShot = MountSlot == AttachSlot_Optic ? 0.25f : 0.1f;
				Spread.Profile = Profile;
				Spread.OverridePriority = MountSlot == AttachSlot_Barrel ? 1 : 2;
				auto& Mount{ Def->AttachmentSlots.AddDefaulted_GetRef() };
				Mount.SlotTag = MountSlot;
				Mount.DefaultPart = PartDef;
			}
			auto* Host{ Manager->AddEquipment({ Def, RemoveReason_Dropped, false }) };
			if (!TestNotNull(TEXT("Spread host"), Host)) return;
			auto* Winner{ Host->FindAttachedPart(AttachSlot_Optic) };
			auto* Loser{ Host->FindAttachedPart(AttachSlot_Barrel) };
			auto* Independent{ Host->FindAttachedPart(AttachSlot_Underbarrel) };
			if (!TestNotNull(TEXT("Winning optic"), Winner) || !TestNotNull(TEXT("Other modifier"), Loser)
				|| !TestNotNull(TEXT("Independent partition"), Independent)) return;
			auto* Owner{ bHostSpread ? Host : Winner };
			const auto* State{ Owner->FindStateForComponent<FEquipmentComponent_Spread, FComponentState_Spread>() };
			if (!TestNotNull(TEXT("Dispersion owner"), State)) return;
			Host->NotifyShotFired({ 7, 1 });
			Host->NotifyShotFired({ 7, 1 });
			Host->NotifyShotFired({ 7, 2 });
			Host->NotifyShotFired({ 7, 3 });
			TestEqual(TEXT("Only accepted shots advance the host"), Host->GetShotState().Sequence, 3);
			TestEqual(TEXT("One update despite stacked modifiers"), State->BurstCount, 3);
			TestEqual(TEXT("Effective tuning on selected state"), State->Bloom, 0.75f);
			for (const auto* Node : { Winner, Loser, Independent })
			{
				const auto* PartState{ Node->FindStateForComponent<FEquipmentComponent_Spread, FComponentState_Spread>() };
				if (!TestNotNull(TEXT("Attachment spread state"), PartState)) return;
				TestEqual(TEXT("No write to other attachments"), PartState->BurstCount, Node == Owner ? 3 : 0);
			}
			Manager->SetSimulatePredictingClientForTest(true);
			Host->NotifyShotFired({ 7, 4 });
			TestEqual(TEXT("Prediction leaves authority dispersion untouched"), State->BurstCount, 3);
		}
	});

	It("keeps predictions stable until confirmed or expired", [this]()
	{
		const auto* Profile{ NewObject<UEquipmentSpreadProfile>() };
		FEquipmentShotState Server;
		FComponentState_Spread Dispersion;
		Dispersion.Seed = 803;
		Server.Sequence = 12;
		FEquipmentShotPrediction Local;
		Local.Predict(Server, {}, 8.0);
		TestEqual(TEXT("Lagging snapshot"), Local.EffectiveSequence(Server, 8.2), 13);
		Local.Predict(Server, {}, 8.3);
		TestEqual(TEXT("New anonymous shot cannot extend the first lead"), Local.EffectiveSequence(Server, 8.6), 12);
		Server.Sequence = 13;
		Server.UnkeyedSequence = 1;
		Dispersion.Bloom = 0.3f;
		TestEqual(TEXT("Authoritative correction"), Effective(Dispersion, Server, Local, *Profile, 8.2).Bloom, 0.3f);
		const FRotator Aim{ 5.0, 12.0, 0.0 };
		const FVector Preview{ Direction(Aim, 803, 13, 0.55f) };
		TestTrue(TEXT("Same ray on server"), Preview.Equals(Direction(Aim, Dispersion.Seed, Server.Sequence, 0.55f)));
		TestFalse(TEXT("Next shot differs"), Preview.Equals(Direction(Aim, 803, 14, 0.55f)));
		TestTrue(TEXT("Zero cone follows aim"), Aim.Vector().Equals(Direction(Aim, 803, 13, 0.0f)));
	});

	It("replays only undecided attempts during continuous fire with a rejected shot and lagging snapshots", [this]()
	{
		auto* Profile{ NewObject<UEquipmentSpreadProfile>() };
		Profile->RecoveryDelay = 1.0f;
		Profile->MaxSpreadAngle = 5.0f;
		FEquipmentShotState Server;
		FComponentState_Spread Dispersion;
		Dispersion.Seed = 31;
		FEquipmentShotPrediction Owner;
		FComponentState_Spread Expected{ Dispersion };
		for (int32 Attempt{ 1 }; Attempt <= 24; ++Attempt)
		{
			const double Now{ Attempt * 0.1 };
			Owner.Predict(Server, { 9, Attempt, 1 }, Now);
			// The snapshot is two shots behind. The second attempt failed and cost no sample.
			if (Attempt > 2)
			{
				if (Attempt - 2 != 2)
				{
					Advance(Dispersion, *Profile, Now - 0.2);
					++Server.Sequence;
				}
				Server.RecordDecision({ 9, Attempt - 2, 1 });
			}
			if (Attempt != 2)
			{
				Advance(Expected, *Profile, Now);
			}
			if (Attempt >= 4)
			{
				const auto Preview{ Effective(Dispersion, Server, Owner, *Profile, Now) };
				TestEqual(TEXT("Exactly two shots ahead"), Owner.EffectiveSequence(Server, Now), Server.Sequence + 2);
				TestEqual(TEXT("Rejected attempt contributes no burst strength"), Preview.BurstCount, Expected.BurstCount);
				TestEqual(TEXT("Bloom corrected while still firing"), Preview.Bloom, Expected.Bloom);
				TestEqual(TEXT("Repeated preview does not consume"), Owner.EffectiveSequence(Server, Now), Attempt - 1);
			}
		}
		TestEqual(TEXT("One receipt for the whole stream"), Server.ResolvedAttempts.Num(), 1);
		Server.RecordDecision({ 9, 0, 1 });
		Owner.Predict(Server, { 9, 25, 1 }, 2.5);
		TestEqual(TEXT("Close covers late timer callbacks"), Owner.EffectiveSequence(Server, 2.5), Server.Sequence);
	});

	It("isolates prediction streams and expires individual pending shots without a quiet period", [this]()
	{
		FEquipmentShotState Server;
		FEquipmentShotPrediction Owner;
		Owner.Predict(Server, { 1, 1, 1 }, 0.0);
		Owner.Predict(Server, { 1, 2, 1 }, 0.3);
		Owner.Predict(Server, { 1, 2, 1 }, 0.3);
		Owner.Predict(Server, { 1, 1, 2 }, 0.4);
		TestEqual(TEXT("Distinct attempts only"), Owner.EffectiveSequence(Server, 0.4), 3);
		TestEqual(TEXT("First shot aged out"), Owner.EffectiveSequence(Server, 0.5), 2);
		Owner.Reject({ 1, 0, 1 });
		TestEqual(TEXT("Other trigger unaffected by rejection"), Owner.EffectiveSequence(Server, 0.5), 1);
		Owner = {};
		TestEqual(TEXT("Reset drops the previous owner's lead"), Owner.EffectiveSequence(Server, 0.5), 0);
		for (int32 Id{ 1 }; Id <= 40; ++Id)
		{
			Server.RecordDecision({ Id, 0, 1 });
		}
		TestEqual(TEXT("Bounded history"), Server.ResolvedAttempts.Num(), 16);
		TestFalse(TEXT("A late decision cannot reopen a closed activation"), Server.RecordDecision({ 40, 1, 1 }));
	});

	It("queries without consuming, checks muzzle cover and releases bindings", [this]()
	{
		UE::Equipment::Tests::FScopedTestWorld FixtureWorld;
		UWorld* const World{ FixtureWorld.World };
		if (!TestNotNull(TEXT("Test world"), World)) { return; }
		APawn* const Pawn{ World->SpawnActor<APawn>() };
		UEquipmentManagerComponent* const Manager{ NewObject<UEquipmentManagerComponent>(Pawn) };
		const FGameplayTag Slot{ EquipmentTags::RemoveReason_Dropped.GetTag() };
		Manager->SetSlotConfigsForTest({ { Slot, FGameplayTag{} } });
		Manager->RegisterComponent();
		Pawn->DispatchBeginPlay();
		Manager->ApplyLoadout();
		UEquipmentDefinition* const Def{ NewObject<UEquipmentDefinition>() };
		Def->WieldingRule.PreferredWieldingPoint = EquipmentTags::RejectReason_InvalidSlot.GetTag();
		Def->WieldingRule.EquipDuration = 0.0f;
		Def->WieldingRule.UnequipDuration = 0.0f;
		Def->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_Spread>();
		UEquipmentInstance* const Item{ Manager->AddEquipment({ Def, Slot, false }) };
		if (!TestNotNull(TEXT("Equippable"), Item))
		{
			return;
		}
		FEquipmentShotSolution Preview;
		TestFalse(TEXT("No provider in holster"), Item->QueryNextShot(Preview));
		Manager->RequestEquipSlot(Slot);
		TestTrue(TEXT("Provider active"), Item->QueryNextShot(Preview));
		TestFalse(TEXT("Camera fallback without muzzle"), Preview.bHasMuzzle);
		const FVector Eye{ Preview.Origin };
		USceneComponent* const Muzzle{ NewObject<USceneComponent>(Pawn, TEXT("Muzzle")) };
		Muzzle->RegisterComponent();
		Muzzle->SetWorldLocation(Eye + FVector{ 0, 100, 0 });
		AActor* const Cover{ World->SpawnActor<AActor>() };
		UBoxComponent* const Box{ NewObject<UBoxComponent>(Cover) };
		Cover->SetRootComponent(Box);
		Box->InitBoxExtent(FVector{ 10, 20, 20 });
		Box->SetWorldLocation(Eye + FVector{ 200, 100, 0 });
		Box->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
		Box->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
		Box->RegisterComponent();
		TestTrue(TEXT("Next shot resolves"), Item->QueryNextShot(Preview));
		TestTrue(TEXT("Muzzle resolved"), Preview.bHasMuzzle);
		TestTrue(TEXT("Cover on muzzle ray"), Preview.bIsMuzzleObstructed);
		TestTrue(TEXT("Nearest hit"), Preview.Hit.GetActor() == Cover);
		TestEqual(TEXT("No consumption"), Preview.ShotSequence, 0);
		for (int32 Index{ 0 }; Index < 5; ++Index)
		{
			Item->NotifyShotFired();
		}
		TestTrue(TEXT("Next shot resolves"), Item->QueryNextShot(Preview));
		FEquipmentShotSolution Fired;
		TestTrue(TEXT("Next shot resolves"), Item->QueryNextShot(Fired));
		TestEqual(TEXT("Executed count"), Fired.ShotSequence, 5);
		TestTrue(TEXT("Bloom active"), Fired.NormalizedSpread > 0.0f);
		TestTrue(TEXT("Stable preview"), Preview.Direction.Equals(Fired.Direction));
		Manager->SetWorldTimeOverrideForTest(5.0);
		Manager->SetSimulatePredictingClientForTest(true);
		Item->NotifyShotFired({ 42, 1, 1 });
		Item->NotifyShotFired({ 42, 2, 1 });
		Item->NotifyShotFired({ 42, 3, 1 });
		TestTrue(TEXT("Next shot resolves"), Item->QueryNextShot(Preview));
		TestEqual(TEXT("Predicted three more"), Preview.ShotSequence, 8);
		Manager->SetSimulatePredictingClientForTest(false);
		Item->NotifyShotFired({ 42, 1, 1 });
		Item->ResolveShotAttempts({ 42, 2, 1 });
		Manager->SetSimulatePredictingClientForTest(true);
		Item->OnRep_ShotState();
		const auto& Local{ Item->GetShotPrediction() };
		TestEqual(TEXT("Replication retires both decisions before the next shot"), Local.Pending.Num(), 1);
		TestTrue(TEXT("Next shot resolves"), Item->QueryNextShot(Preview));
		TestEqual(TEXT("One accepted, one failed, one pending"), Preview.ShotSequence, 7);
		auto& Server{ Item->ShotRuntime.State };
		for (int32 Activation{ 43 }; Activation <= 58; ++Activation)
		{
			Server.RecordDecision({ Activation, 0, 1 });
		}
		Item->OnRep_ShotState();
		TestTrue(TEXT("Next shot resolves"), Item->QueryNextShot(Preview));
		TestEqual(TEXT("Retired attempts stay gone when the receipt ages out"), Preview.ShotSequence, 7);
		Item->ResolveShotAttempts({ 42, 0, 1 });
		TestTrue(TEXT("Next shot resolves"), Item->QueryNextShot(Preview));
		TestEqual(TEXT("Owner rejection drops remaining attempt"), Preview.ShotSequence, 6);
		Item->NotifyShotFired({ 59, 1, 1 });
		auto* Player{ World->SpawnActor<APlayerController>() };
		if (!TestNotNull(TEXT("Controller"), Player))
		{
			return;
		}
		Player->Possess(Pawn);
		TestTrue(TEXT("Next shot resolves"), Item->QueryNextShot(Preview));
		TestEqual(TEXT("Controller change drops the old owner's prediction"), Preview.ShotSequence, 6);
		Manager->SetSimulatePredictingClientForTest(false);
		Player->UnPossess();
		TestTrue(TEXT("Authority retires previous controller decisions"),
			Item->GetShotState().ResolvedAttempts.IsEmpty());
		Manager->RequestUnequipSlot(Slot);
		TestFalse(TEXT("Unbound"), Item->QueryNextShot(Fired));
		TestFalse(TEXT("Resolution listener removed"), Item->OnShotAttemptsResolved.IsBound());
		TestFalse(TEXT("No stale hit"), Fired.Hit.bBlockingHit);
		Manager->RemoveEquipment(Slot, EquipmentTags::RemoveReason_Dropped.GetTag());
		auto* AccurateDef{ NewObject<UEquipmentDefinition>() };
		AccurateDef->WieldingRule = Def->WieldingRule;
		auto* Accurate{ Manager->AddEquipment({ AccurateDef, Slot, true }) };
		if (!TestNotNull(TEXT("Item without components"), Accurate))
		{
			return;
		}
		FEquipmentShotSettings Settings;
		Settings.MuzzleSocket = NAME_None;
		Settings.TraceRange = 500.0f;
		TestTrue(TEXT("Accurate camera ray"), Accurate->QueryShotWithSettings(Settings, Preview));
		TestTrue(TEXT("Follows aim exactly"), Preview.Direction.Equals(Pawn->GetBaseAimRotation().Vector()));
		TestTrue(TEXT("Uses action range"), Preview.EndPoint.Equals(Preview.Origin + Preview.Direction * 500.0));
		TestEqual(TEXT("No deviation"), Preview.SpreadAngle, 0.0f);
		Accurate->SetShotPreviewSettings(Settings);
		TestTrue(TEXT("Reticle uses selected action"), Accurate->QueryNextShot(Fired) && Fired.EndPoint.Equals(Preview.EndPoint));
		Accurate->SetShotPreviewSettings({});
		TestTrue(TEXT("Normal muzzle lookup"), Accurate->QueryNextShot(Fired));
		TestTrue(TEXT("Cover still blocks"), Fired.bIsMuzzleObstructed && Fired.Hit.GetActor() == Cover);
		const FEquipmentResourceOperation Operation{ 100, 1, 7 };
		Accurate->NotifyShotFired(Operation, &Fired);
		Accurate->NotifyShotFired(Operation, &Fired);
		Accurate->ResolveShotAttempts({ 100, 2, 7 });
		Accurate->NotifyShotFired({ 100, 2, 7 });
		Accurate->NotifyShotFired();
		TestEqual(TEXT("Only one keyed and one unkeyed execution"), Accurate->GetShotState().Sequence, 2);
		TestEqual(TEXT("Native shot tracked separately"), Accurate->GetShotState().UnkeyedSequence, 1);
		Manager->SetSimulatePredictingClientForTest(true);
		Accurate->NotifyShotFired({ 100, 3, 7 });
		TestTrue(TEXT("Next shot resolves"), Accurate->QueryNextShot(Preview));
		TestEqual(TEXT("Accurate shot predicted"), Preview.ShotSequence, 3);
		Accurate->ResolveShotAttempts({ 100, 0, 7 });
		TestTrue(TEXT("Next shot resolves"), Accurate->QueryNextShot(Preview));
		TestEqual(TEXT("Activation rejection retires prediction"), Preview.ShotSequence, 2);
		Manager->SetSimulatePredictingClientForTest(false);
	});
}

#endif
