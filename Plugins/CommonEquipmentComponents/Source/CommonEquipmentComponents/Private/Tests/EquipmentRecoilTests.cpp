#if WITH_DEV_AUTOMATION_TESTS

#include "Camera/PlayerCameraManager.h"
#include "Components/ActorComponent.h"
#include "Components/EquipmentComponent_Recoil.h"
#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "Curves/CurveFloat.h"
#include "Curves/KeyHandle.h"
#include "Curves/RichCurve.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "EquipmentAttachmentTypes.h"
#include "EquipmentComponent.h"
#include "EquipmentDefinition.h"
#include "EquipmentGameplayTags.h"
#include "EquipmentInstance.h"
#include "EquipmentLoadoutTypes.h"
#include "EquipmentManagerComponent.h"
#include "EquipmentGlobalSystemRegistry.h"
#include "EquipmentSlotTypes.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GameplayTagContainer.h"
#include "Math/Rotator.h"
#include "Misc/AutomationTest.h"
#include "GlobalSystems/EquipmentGlobalSystem_Recoil.h"
#include "Recoil/EquipmentRecoilCameraModifier.h"
#include "Recoil/EquipmentRecoilProfile.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"
#include "StructUtils/InstancedStruct.h"
#include "Templates/Casts.h"
#include "Tests/EquipmentTestWorld.h"
#include "Trigger/EquipmentComponent_TriggerMode.h"
#include "Trigger/TriggerMode_Instant.h"
#include "UObject/Class.h"
#include "UObject/PropertyPortFlags.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/UnrealType.h"

#if WITH_EDITOR
#include "Misc/DataValidation.h"
#endif

BEGIN_DEFINE_SPEC(FEquipmentRecoilSpec, "Equipment.Common.Recoil",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
END_DEFINE_SPEC(FEquipmentRecoilSpec)

void FEquipmentRecoilSpec::Define()
{
	using UE::Equipment::Recoil::FAxisMotion;

	It("samples nonnegative variation by shot before applying strength", [this]()
	{
		FEquipmentRecoilAxis Axis;
		Axis.BaseKickDegrees = 2.0f;
		TestEqual(TEXT("Empty variation gives the base kick"), Axis.GetShotAngle(0, 1.0f), 2.0f);
		Axis.VariationDegreesByShot.EditorCurveData.AddKey(0.0f, 1.0f);
		Axis.VariationDegreesByShot.EditorCurveData.AddKey(2.0f, -0.5f);
		Axis.StrengthByShot.EditorCurveData.AddKey(0.0f, 0.5f);
		TestEqual(TEXT("Lower limit clamps the sample"), Axis.GetShotAngle(0, -2.0f), 0.5f);
		TestEqual(TEXT("Interpolated deviation scales with strength"), Axis.GetShotAngle(1, 1.0f), 1.125f);
		TestEqual(TEXT("Negative deviation is zero"), Axis.GetShotAngle(2, 1.0f), 1.0f);
		Axis.VariationDegreesByShot.ExternalCurve = NewObject<UCurveFloat>();
		Axis.VariationDegreesByShot.ExternalCurve->FloatCurve.AddKey(0.0f, 0.75f);
		TestEqual(TEXT("External key overrides inline keys"), Axis.GetShotAngle(3, 2.0f), 1.375f);
		TestEqual(TEXT("Mean ignores variation"), Axis.GetShotAngle(3, 0.0f), 1.0f);
	});

	It("loads legacy variation as a single curve key including an explicit zero override", [this]()
	{
		UScriptStruct* const AxisType{ FEquipmentRecoilAxis::StaticStruct() };
		const FFloatProperty* const LegacyProperty{ FindFProperty<FFloatProperty>(AxisType, TEXT("VariationDegrees")) };
		if (!TestNotNull(TEXT("Legacy float tag is recognized"), LegacyProperty))
		{
			return;
		}
		const FEquipmentRecoilAxis Defaults;
		for (const float Value : { 0.0f, 0.35f })
		{
			// Write only the old float tag, then load over the rifle's nonzero yaw default.
			FEquipmentRecoilAxis Legacy;
			LegacyProperty->SetPropertyValue_InContainer(&Legacy, Value);
			TArray<uint8> Bytes;
			FMemoryWriter Writer{ Bytes };
			Writer.SetPortFlags(PPF_UseDeprecatedProperties);
			AxisType->SerializeItem(Writer, &Legacy, &Defaults);

			FEquipmentRecoilAxis Loaded{ GetDefault<UEquipmentRecoilProfile>()->Yaw };
			FMemoryReader Reader{ Bytes };
			AxisType->SerializeItem(Reader, &Loaded, &Defaults);
			TestEqual(TEXT("Inherited key replaced"), Loaded.VariationDegreesByShot.EditorCurveData.GetNumKeys(), 1);
			TestEqual(TEXT("Variation held for later shots"), Loaded.GetShotKick(12).VariationDegrees, Value);
			Loaded.VariationDegreesByShot.EditorCurveData.Reset();
			Loaded.PostSerialize(Reader);
			TestEqual(TEXT("Clearing the curve disables variation"), Loaded.GetShotKick(0).VariationDegrees, 0.0f);
		}
	});

	It("uses the scalar recovery ratio until a per-shot curve supplies absolute fractions", [this]()
	{
		FEquipmentRecoilRecovery Recovery;
		Recovery.RecoveryRatio = 0.4f;
		TestEqual(TEXT("Empty curve uses the scalar"), Recovery.GetRecoveryRatio(5), 0.4f);
		Recovery.RecoveryRatioByShot.EditorCurveData.AddKey(0.0f, 1.25f);
		TestEqual(TEXT("A single key overrides the scalar and clamps high"), Recovery.GetRecoveryRatio(0), 1.0f);
		Recovery.RecoveryRatioByShot.EditorCurveData.AddKey(2.0f, -0.25f);
		TestEqual(TEXT("Interpolate before clamping"), Recovery.GetRecoveryRatio(1), 0.5f);
		TestEqual(TEXT("Clamp the sustained value low"), Recovery.GetRecoveryRatio(20), 0.0f);
		Recovery.RecoveryRatioByShot.ExternalCurve = NewObject<UCurveFloat>();
		Recovery.RecoveryRatioByShot.ExternalCurve->FloatCurve.AddKey(0.0f, 0.85f);
		TestEqual(TEXT("External curve takes precedence"), Recovery.GetRecoveryRatio(0), 0.85f);
	});

	It("defaults to ERP_SampleRifle_ADS tuning with shared recovery and toggles separate vertical/horizontal recovery", [this]()
	{
		UEquipmentRecoilProfile* const Profile{ NewObject<UEquipmentRecoilProfile>() };
		TestFalse(TEXT("Separate vertical/horizontal recovery defaults off"), Profile->bSeparateAxisRecovery);
		TestEqual(TEXT("Default pitch base kick matches rifle sample"), Profile->Pitch.BaseKickDegrees, 0.885f, 0.0001f);
		TestEqual(TEXT("Default pitch kick duration matches rifle sample"), Profile->Pitch.KickDuration, 0.085f, 0.0001f);
		TestEqual(TEXT("Default yaw base kick matches rifle sample"), Profile->Yaw.BaseKickDegrees, 0.086f, 0.0001f);
		TestEqual(TEXT("Default pitch has no variation"), Profile->Pitch.GetShotKick(0).VariationDegrees, 0.0f);
		TestEqual(TEXT("Default yaw variation matches rifle sample"), Profile->Yaw.GetShotKick(0).VariationDegrees, 0.078f, 0.0001f);
		TestEqual(TEXT("Default yaw variation stays constant"), Profile->Yaw.GetShotKick(30).VariationDegrees, 0.078f, 0.0001f);
		TestEqual(TEXT("Default yaw kick duration matches rifle sample"), Profile->Yaw.KickDuration, 0.078f, 0.0001f);
		TestEqual(TEXT("Default shared recovery delay matches rifle sample"), Profile->Recovery.RecoveryDelay, 0.025f, 0.0001f);
		TestEqual(TEXT("Default shared recovery speed matches rifle sample pitch"), Profile->Recovery.RecoverySpeed, 10.0f, 0.0001f);
		TestEqual(TEXT("Default shot-0 shared recovery ratio matches rifle sample pitch"), Profile->Recovery.GetRecoveryRatio(0), 0.85f, 0.0001f);
		TestEqual(TEXT("Default horizontal recovery speed pre-populated from rifle sample yaw"), Profile->HorizontalRecovery.RecoverySpeed, 6.65f, 0.0001f);
		TestEqual(TEXT("Default shot-0 horizontal recovery ratio pre-populated from rifle sample yaw"), Profile->HorizontalRecovery.GetRecoveryRatio(0), 1.0f, 0.0001f);

		TestTrue(TEXT("Shared mode routes vertical recovery to Recovery"), &Profile->GetVerticalRecovery() == &Profile->Recovery);
		TestTrue(TEXT("Shared mode routes horizontal recovery to Recovery"), &Profile->GetHorizontalRecovery() == &Profile->Recovery);

		Profile->bSeparateAxisRecovery = true;
		TestTrue(TEXT("Separate mode routes vertical recovery to VerticalRecovery"), &Profile->GetVerticalRecovery() == &Profile->VerticalRecovery);
		TestTrue(TEXT("Separate mode routes horizontal recovery to HorizontalRecovery"), &Profile->GetHorizontalRecovery() == &Profile->HorizontalRecovery);
	});

	It("keeps each overlapping kick's recovery fraction through clipping and counter-input", [this]()
	{
		FEquipmentRecoilAxis Axis;
		Axis.KickDuration = 0.1f;
		FEquipmentRecoilRecovery Recovery;
		Recovery.RecoveryDelay = 0.0f;
		Recovery.RecoveryRatioByShot.EditorCurveData.AddKey(0.0f, 0.75f);
		Recovery.RecoveryRatioByShot.EditorCurveData.AddKey(1.0f, 0.25f);
		FAxisMotion Motion;
		Motion.Kick(4.0f, Axis, Recovery, 0);
		TestEqual(TEXT("Half the first kick"), Motion.Advance(Axis, Recovery, 0.05f, 0, 0, -80, 80), 2.0f);
		Motion.Kick(2.0f, Axis, Recovery, 1);
		TestEqual(TEXT("Both kicks advance"), Motion.Advance(Axis, Recovery, 0.05f, 0, 2, -80, 80), 3.0f);
		TestEqual(TEXT("Last half kick"), Motion.Advance(Axis, Recovery, 0.05f, 0, 5, -80, 80), 1.0f);
		TestEqual(TEXT("Return 75% of four and 25% of two"), Motion.Advance(Axis, Recovery, 0.5f, 0, 6, -80, 80), -3.5f);

		Motion.Kick(4.0f, Axis, Recovery, 0);
		Motion.Kick(2.0f, Axis, Recovery, 1);
		TestEqual(TEXT("Only half the batched kick fits"), Motion.Advance(Axis, Recovery, 0.1f, 0, 77, -80, 80), 3.0f);
		TestEqual(TEXT("Counter-input consumes 0.75 of the visible 1.75"), Motion.Advance(Axis, Recovery, 0.5f, -0.75f, 80, -80, 80), -1.0f);
		TestFalse(TEXT("No extra return"), Motion.IsActive());
	});

	It("integrates overlapping kicks, delayed partial return and variable frame lengths", [this]()
	{
		FEquipmentRecoilAxis Axis;
		Axis.KickDuration = 0.1f;
		FEquipmentRecoilRecovery Recovery;
		Recovery.RecoveryRatio = 0.5f;
		Recovery.RecoverySpeed = 10.0f;
		Recovery.RecoveryDelay = 0.05f;
		FAxisMotion Motion;
		Motion.Kick(2.0f, Axis, Recovery, 0);
		TestEqual(TEXT("Half the first kick"), Motion.Advance(Axis, Recovery, 0.05f, 0, 0, -80, 80), 1.0f);
		Motion.Kick(1.0f, Axis, Recovery, 1);
		TestEqual(TEXT("Overlap preserves both impulses"), Motion.Advance(Axis, Recovery, 0.05f, 0, 1, -80, 80), 1.5f);
		TestEqual(TEXT("Return waits until the latest peak plus delay"), Motion.Advance(Axis, Recovery, 0.1f, 0, 2.5, -80, 80), 0.5f);
		TestEqual(TEXT("Half returns"), Motion.Advance(Axis, Recovery, 0.2f, 0, 3, -80, 80), -1.5f);
		TestFalse(TEXT("No residual work"), Motion.IsActive());

		Motion.Kick(3.0f, Axis, Recovery, 0);
		TestEqual(TEXT("One frame crosses all phases"), Motion.Advance(Axis, Recovery, 0.4f, 0, 0, -80, 80), 1.5f);
		Recovery.RecoveryDelay = 0.0f;
		Recovery.RecoveryProgress.EditorCurveData.AddKey(0.0f, 0.0f);
		Recovery.RecoveryProgress.EditorCurveData.AddKey(0.5f, 0.8f);
		Recovery.RecoveryProgress.EditorCurveData.AddKey(1.0f, 1.0f);
		Motion.Kick(-4.0f, Axis, Recovery, 0);
		TestEqual(TEXT("Signed curve return at half time"), Motion.Advance(Axis, Recovery, 0.2f, 0, 0, -80, 80), -2.4f);
	});

	It("consumes opposing input without dragging aim through the starting angle", [this]()
	{
		FEquipmentRecoilAxis Axis;
		Axis.KickDuration = 0.1f;
		FEquipmentRecoilRecovery Recovery;
		Recovery.RecoverySpeed = 10.0f;
		Recovery.RecoveryDelay = 0.0f;
		FAxisMotion Motion;
		Motion.Kick(5.0f, Axis, Recovery, 0);
		TestEqual(TEXT("Kick"), Motion.Advance(Axis, Recovery, 0.1f, 0, 0, -80, 80), 5.0f);
		TestEqual(TEXT("Player supplies three degrees and recovery supplies one"), Motion.Advance(Axis, Recovery, 0.1f, -3, 5, -80, 80), -1.0f);
		TestEqual(TEXT("Only one degree remains"), Motion.Advance(Axis, Recovery, 0.5f, 0, 1, -80, 80), -1.0f);
		Motion.Kick(5.0f, Axis, Recovery, 0);
		TestEqual(TEXT("Clamp at maximum pitch"), Motion.Advance(Axis, Recovery, 0.1f, 0, 79, -80, 80), 1.0f);
		TestEqual(TEXT("No return for clipped recoil"), Motion.Advance(Axis, Recovery, 0.6f, 0, 80, -80, 80), -1.0f);
		Motion.Kick(-2.0f, Axis, Recovery, 0);
		TestEqual(TEXT("Full compensation"), Motion.Advance(Axis, Recovery, 0.1f, 3, 0, -80, 80), -2.0f);
		TestFalse(TEXT("No automated overshoot"), Motion.IsActive());
	});

	It("binds only while equipped, drives local control rotation and releases the modifier", [this]()
	{
		UEquipmentGlobalSystemRegistry* const Registry{ UEquipmentGlobalSystemRegistry::Get() };
		if (!TestNotNull(TEXT("Engine registry"), Registry))
		{
			return;
		}
		UE::Equipment::Tests::FScopedTestWorld FixtureWorld;
		UWorld* const World{ FixtureWorld.World };
		if (!TestNotNull(TEXT("Test world"), World)) { return; }
		APawn* const Pawn{ World->SpawnActor<APawn>() };
		APlayerController* const Player{ World->SpawnActor<APlayerController>() };
		if (!TestNotNull(TEXT("Pawn"), Pawn) || !TestNotNull(TEXT("Player"), Player))
		{
			return;
		}
		UEquipmentManagerComponent* const Manager{ NewObject<UEquipmentManagerComponent>(Pawn) };
		const FGameplayTag Slot{ EquipmentTags::RemoveReason_Dropped.GetTag() };
		Manager->SetSlotConfigsForTest({ { Slot, FGameplayTag{} } });
		Manager->RegisterComponent();
		// A standalone test world has no game mode to dispatch BeginPlay to the pawn.
		Pawn->DispatchBeginPlay();
		if (!TestTrue(TEXT("Manager listens for controller changes"), Manager->HasBegunPlay()))
		{
			return;
		}
		Manager->ApplyLoadout();
		UEquipmentDefinition* const Def{ NewObject<UEquipmentDefinition>() };
		Def->WieldingRule.PreferredWieldingPoint = EquipmentTags::RejectReason_InvalidSlot.GetTag();
		Def->WieldingRule.EquipDuration = 0.0f;
		Def->WieldingRule.UnequipDuration = 0.0f;
		auto& Trigger{ Def->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_TriggerMode>() };
		Trigger.SupportedModes.AddDefaulted_GetRef().InitializeAs<FTriggerMode_Instant>();
		Def->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_Recoil>();

		UEquipmentInstance* const Instance{ Manager->AddEquipment({ Def, Slot, false }) };
		if (!TestNotNull(TEXT("Item"), Instance))
		{
			return;
		}
		TestFalse(TEXT("Slotted is idle"), Instance->OnShotFiredNative.IsBound());
		Manager->RequestEquipSlot(Slot);
		TestFalse(TEXT("Recoil uses the reaction hook without a second listener"), Instance->OnShotFiredNative.IsBound());
		Instance->NotifyShotFired();
		const auto FindModifier{ [Player]()
		{
			auto* Camera{ Player->PlayerCameraManager.Get() };
			return Camera ? Cast<UEquipmentRecoilCameraModifier>(
				Camera->FindCameraModifierByClass(UEquipmentRecoilCameraModifier::StaticClass())) : nullptr;
		} };
		TestNull(TEXT("Unpossessed pawn has no modifier"), FindModifier());

		// ULocalPlayer must have a UEngine outer. The registry is an engine subsystem.
		Player->SetPlayer(NewObject<ULocalPlayer>(Registry->GetOuter()));
		Player->Possess(Pawn);
		Player->SetViewTarget(Pawn);
		Player->SetControlRotation(FRotator::ZeroRotator);
		Instance->NotifyShotFired();
		UEquipmentRecoilCameraModifier* const Modifier{ FindModifier() };
		if (!TestNotNull(TEXT("First local shot installs the modifier"), Modifier))
		{
			return;
		}
		Player->UpdateRotation(0.085f);
		TestEqual(TEXT("First shot moves aim"), Player->GetControlRotation().Pitch, 0.885, 0.001);
		Player->UpdateRotation(0.3f);
		TestEqual(TEXT("Default partial return"), Player->GetControlRotation().Pitch, 0.13275, 0.001);
		TestTrue(TEXT("Idle modifier sleeps"), Modifier->IsDisabled());

		Instance->NotifyShotFired();
		TestTrue(TEXT("Reuses modifier"), FindModifier() == Modifier);
		Player->UpdateRotation(0.085f);
		TestEqual(TEXT("Second shot uses the next curve key"), Player->GetControlRotation().Pitch, 0.4956, 0.001);
		Manager->RequestUnequipSlot(Slot);
		TestNull(TEXT("No modifier retained by camera"), FindModifier());
		Instance->NotifyShotFired();
		TestNull(TEXT("Unequipped shots cannot reinstall a modifier"), FindModifier());
		Player->UpdateRotation(0.3f);
		TestEqual(TEXT("No delayed pull from the old weapon"), Player->GetControlRotation().Pitch, 0.4956, 0.001);

		Manager->RemoveEquipment(Slot, EquipmentTags::RemoveReason_Replaced.GetTag());
		UEquipmentRecoilProfile* const Custom{ NewObject<UEquipmentRecoilProfile>() };
		Custom->Pitch = FEquipmentRecoilAxis{};
		Custom->Pitch.BaseKickDegrees = 2.0f;
		Custom->Pitch.StrengthByShot.EditorCurveData.AddKey(0.0f, 1.0f);
		Custom->Pitch.StrengthByShot.EditorCurveData.AddKey(1.0f, 0.42f);
		Custom->Yaw = FEquipmentRecoilAxis{};
		Custom->Yaw.BaseKickDegrees = 1.0f;
		Custom->Yaw.StrengthByShot.EditorCurveData.AddKey(0.0f, 0.0f);
		Custom->Yaw.StrengthByShot.EditorCurveData.AddKey(1.0f, 0.5f);
		Custom->bSeparateAxisRecovery = true;
		Custom->VerticalRecovery = FEquipmentRecoilRecovery{};
		Custom->VerticalRecovery.RecoveryRatio = 0.0f;
		Custom->VerticalRecovery.RecoveryDelay = 0.04f;
		Custom->VerticalRecovery.RecoveryRatioByShot.EditorCurveData.AddKey(0.0f, 0.75f);
		Custom->VerticalRecovery.RecoveryRatioByShot.EditorCurveData.AddKey(1.0f, 0.25f);
		Custom->HorizontalRecovery = FEquipmentRecoilRecovery{};
		Custom->HorizontalRecovery.RecoveryRatio = 0.0f;
		Custom->HorizontalRecovery.RecoveryDelay = 0.04f;
		Custom->HorizontalRecovery.RecoveryRatioByShot.EditorCurveData.AddKey(0.0f, 0.0f);
		Custom->HorizontalRecovery.RecoveryRatioByShot.EditorCurveData.AddKey(1.0f, 0.5f);
		UEquipmentDefinition* const OtherDef{ NewObject<UEquipmentDefinition>() };
		OtherDef->WieldingRule = Def->WieldingRule;
		OtherDef->Components = Def->Components;
		OtherDef->Components[1].GetMutable<FEquipmentComponent_Recoil>().Profile = Custom;
		UEquipmentInstance* const Other{ Manager->AddEquipment({ OtherDef, Slot, true }) };
		if (!TestNotNull(TEXT("Replacement item"), Other))
		{
			return;
		}
		Player->SetControlRotation(FRotator::ZeroRotator);
		Other->NotifyShotFired();
		Other->NotifyShotFired();
		Player->UpdateRotation(0.10f);
		TestEqual(TEXT("Two shots in one frame use consecutive custom pitch keys"), Player->GetControlRotation().Pitch, 2.84, 0.001);
		TestEqual(TEXT("Independent yaw pattern"), Player->GetControlRotation().Yaw, 0.5, 0.001);
		Player->UpdateRotation(0.3f);
		TestEqual(TEXT("Both pitch keys contribute to recovery"), Player->GetControlRotation().Pitch, 1.13, 0.001);
		TestEqual(TEXT("Yaw uses its own recovery keys"), Player->GetControlRotation().Yaw, 0.25, 0.001);
		UEquipmentRecoilCameraModifier* const OtherModifier{ FindModifier() };
		if (!TestNotNull(TEXT("Custom modifier"), OtherModifier))
		{
			return;
		}
		OtherModifier->AddShot(*Pawn, *Custom, World->GetTimeSeconds() + 0.5);
		Player->UpdateRotation(0.10f);
		TestEqual(TEXT("Idle gap restarts the pitch pattern"), Player->GetControlRotation().Pitch, 3.13, 0.001);
		Player->UpdateRotation(0.3f);
		TestEqual(TEXT("Idle gap restarts recovery at shot zero"), Player->GetControlRotation().Pitch, 1.63, 0.001);

		// A two-degree kick on both axes, opposed by one degree of player input.
		UEquipmentRecoilProfile* const Profile{ NewObject<UEquipmentRecoilProfile>() };
		TestFalse(TEXT("Horizontal counter-input defaults off"), Profile->bEnableHorizontalCounterInput);
		Profile->Pitch = FEquipmentRecoilAxis{};
		Profile->Pitch.BaseKickDegrees = 2.0f;
		Profile->Yaw = Profile->Pitch;
		Profile->Recovery = FEquipmentRecoilRecovery{};
		Profile->bSeparateAxisRecovery = false;
		const auto CheckCounterInput = [&](const bool bEnabled, const double ExpectedYaw)
		{
			Profile->bEnableHorizontalCounterInput = bEnabled;
			OtherModifier->AddShot(*Pawn, *Profile, World->GetTimeSeconds());
			FRotator View{ 10.0, 20.0, 0.0 };
			FRotator Input{ -1.0, -1.0, 0.0 };
			Player->PlayerCameraManager->ProcessViewRotation(0.07f, View, Input);
			TestEqual(TEXT("Horizontal input always moves the view"), View.Yaw, 21.0, 0.001);
			Player->PlayerCameraManager->ProcessViewRotation(0.5f, View, Input);
			TestEqual(TEXT("Pitch always consumes opposing input"), View.Pitch, 10.0, 0.001);
			TestEqual(TEXT("Yaw recovery follows the profile"), View.Yaw, ExpectedYaw, 0.001);
		};
		CheckCounterInput(true, 20.0);
		CheckCounterInput(false, 19.0);

		Player->UnPossess();
		TestNull(TEXT("Possession change detaches the old camera"), FindModifier());
		Manager->RemoveEquipment(Slot, EquipmentTags::RemoveReason_Dropped.GetTag());
		TestFalse(TEXT("No redundant shot listener after unslot"), Other->OnShotFiredNative.IsBound());

		Player->Possess(Pawn);
		Player->SetViewTarget(Pawn);
		for (const bool bHostRecoil : { false, true })
		{
			auto* HostDef{ NewObject<UEquipmentDefinition>() };
			HostDef->WieldingRule = Def->WieldingRule;
			if (bHostRecoil)
			{
				HostDef->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_Recoil>();
			}
			HostDef->AttachmentSlots.AddDefaulted_GetRef().SlotTag = EquipmentTags::AttachSlot_Barrel;
			auto* Host{ Manager->AddEquipment({ HostDef, Slot, true }) };
			if (!TestNotNull(TEXT("Equipped recoil host"), Host)) return;
			auto* Barrel{ NewObject<UEquipmentDefinition>() };
			Barrel->PartRole = EEquipmentPartRole::HostModifier;
			auto& Recoil{ Barrel->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_Recoil>() };
			Recoil.bOverridesHostComponent = true;
			Recoil.Profile = Custom;
			auto* Part{ Manager->AttachPartToEquipment({ Host, EquipmentTags::AttachSlot_Barrel, Barrel }) };
			if (!TestNotNull(TEXT("Recoil hot-attached"), Part)) return;
			Player->SetControlRotation(FRotator::ZeroRotator);
			Host->NotifyShotFired();
			TestNotNull(TEXT("Host shot installs effective recoil"), FindModifier());
			Player->UpdateRotation(0.1f);
			TestEqual(TEXT("Modifier tuning applied exactly once"), Player->GetControlRotation().Pitch, 2.0, 0.001);
			TestTrue(TEXT("Hot detach"), Manager->DetachPartFromEquipment(Host, EquipmentTags::AttachSlot_Barrel));
			TestNull(TEXT("Detaching the active tuning releases the camera"), FindModifier());
			Host->NotifyShotFired();
			TestEqual(TEXT("Only host recoil can resume"), FindModifier() != nullptr, bHostRecoil);
			Manager->RemoveEquipment(Slot, EquipmentTags::RemoveReason_Replaced);
			TestNull(TEXT("No camera retained after removal"), FindModifier());
		}
	});

#if WITH_EDITOR
	It("rejects duplicate recoil components and warns about missing trigger support", [this]()
	{
		UEquipmentDefinition* const Def{ NewObject<UEquipmentDefinition>() };
		Def->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_Recoil>();
		Def->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_Recoil>();
		FDataValidationContext Context;
		const auto* Integration{ GetDefault<UEquipmentGlobalSystem_Recoil>() };
		Integration->ValidateBinding(*Def, 0, Context);
		Def->WieldingRule.bWieldable = false;
		FDataValidationContext Validation;
		TestTrue(TEXT("Duplicate component"), Def->IsDataValid(Validation) == EDataValidationResult::Invalid);
		TestEqual(TEXT("One singleton family error"), Validation.GetNumErrors(), 1u);
		TestEqual(TEXT("No trigger"), Context.GetNumWarnings(), 1u);
	});
#endif
}

#endif
