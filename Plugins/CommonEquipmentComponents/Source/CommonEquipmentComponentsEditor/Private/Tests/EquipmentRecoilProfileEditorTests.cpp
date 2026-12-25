#if WITH_DEV_AUTOMATION_TESTS

#include "AssetDefinition.h"
#include "AssetDefinitionRegistry.h"
#include "Containers/Ticker.h"
#include "Curves/CurveFloat.h"
#include "Curves/KeyHandle.h"
#include "Curves/RichCurve.h"
#include "Editor.h"
#include "Framework/Application/SlateApplication.h"
#include "Input/Events.h"
#include "InputCoreTypes.h"
#include "Layout/Geometry.h"
#include "Math/UnrealMathUtility.h"
#include "Math/Vector2D.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "Recoil/EquipmentRecoilMotion.h"
#include "Recoil/EquipmentRecoilPreviewSimulation.h"
#include "Recoil/EquipmentRecoilProfile.h"
#include "Recoil/EquipmentRecoilProfileEditorToolkit.h"
#include "Recoil/SEquipmentRecoilPreviewPanel.h"
#include "Recoil/SEquipmentRecoilTargetCanvas.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "Templates/SharedPointer.h"
#include "ToolMenus.h"
#include "Toolkits/IToolkit.h"
#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"
#include "Widgets/DeclarativeSyntaxSupport.h"

BEGIN_DEFINE_SPEC(FEquipmentRecoilProfileEditorSpec, "Equipment.Editor.RecoilProfileEditor",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
END_DEFINE_SPEC(FEquipmentRecoilProfileEditorSpec)

void FEquipmentRecoilProfileEditorSpec::Define()
{
	It("matches runtime FAxisMotion across overlapping shots, partial recovery, and pattern resets", [this]()
	{
		UEquipmentRecoilProfile* const Profile{ NewObject<UEquipmentRecoilProfile>(GetTransientPackage()) };
		Profile->Pitch = FEquipmentRecoilAxis{};
		Profile->Pitch.BaseKickDegrees = 2.0f;
		Profile->Pitch.KickDuration = 0.08f;
		Profile->Pitch.StrengthByShot.EditorCurveData.AddKey(0.0f, 1.0f);
		Profile->Pitch.StrengthByShot.EditorCurveData.AddKey(1.0f, 0.5f);

		Profile->Yaw = FEquipmentRecoilAxis{};
		Profile->Yaw.BaseKickDegrees = 0.5f;
		Profile->Yaw.KickDuration = 0.06f;

		Profile->bSeparateAxisRecovery = true;
		Profile->VerticalRecovery = FEquipmentRecoilRecovery{};
		Profile->VerticalRecovery.RecoveryRatio = 0.50f;
		Profile->VerticalRecovery.RecoverySpeed = 10.0f;
		Profile->VerticalRecovery.RecoveryDelay = 0.04f;
		Profile->VerticalRecovery.RecoveryRatioByShot.EditorCurveData.AddKey(0.0f, 0.75f);
		Profile->VerticalRecovery.RecoveryRatioByShot.EditorCurveData.AddKey(1.0f, 0.25f);

		Profile->HorizontalRecovery = FEquipmentRecoilRecovery{};
		Profile->HorizontalRecovery.RecoveryRatio = 0.40f;
		Profile->HorizontalRecovery.RecoverySpeed = 8.0f;
		Profile->HorizontalRecovery.RecoveryDelay = 0.04f;

		Profile->PatternResetDelay = 0.40f;

		// At 600 RPM the pitch kick finishes before the next shot, but the recovery delay has not.
		FEquipmentRecoilPreviewConfig BurstConfig;
		BurstConfig.DistanceMeters = 10.0f;
		BurstConfig.ShotCount = 4;
		BurstConfig.FireRateRPM = 600.0f;
		BurstConfig.bZeroVariation = true;

		const FEquipmentRecoilPreviewResult Burst{ FEquipmentRecoilPreviewSimulation::Simulate(*Profile, BurstConfig) };
		TestEqual(TEXT("Exact shot count simulated"), Burst.Shots.Num(), 4);
		TestTrue(TEXT("Has samples through recovery"), Burst.Samples.Num() > 4);
		TestEqual(TEXT("Shot 0 starts at origin"), Burst.Shots[0].PitchDegrees, 0.0f, 0.0001f);
		TestEqual(TEXT("Shot 0 yaw starts at origin"), Burst.Shots[0].YawDegrees, 0.0f, 0.0001f);
		TestEqual(TEXT("Burst end time matches last shot"), Burst.BurstEndTime, 0.30f, 0.001f);
		TestTrue(TEXT("Total duration includes post-burst recovery tail"), Burst.TotalDuration > Burst.BurstEndTime + 0.10f);

		// Reference stepping with direct UE::Equipment::Recoil::FAxisMotion
		UE::Equipment::Recoil::FAxisMotion RefPitch;
		UE::Equipment::Recoil::FAxisMotion RefYaw;
		double ExpectedPitch{ 0.0 };
		double ExpectedYaw{ 0.0 };
		for (int32 ShotIdx{ 0 }; ShotIdx < 4; ++ShotIdx)
		{
			TestEqual(FString::Printf(TEXT("Shot %d pattern index"), ShotIdx), Burst.Shots[ShotIdx].PatternIndex, ShotIdx);
			TestEqual(FString::Printf(TEXT("Shot %d pitch matches FAxisMotion"), ShotIdx),
				Burst.Shots[ShotIdx].PitchDegrees, static_cast<float>(ExpectedPitch), 0.01f);
			TestEqual(FString::Printf(TEXT("Shot %d yaw matches FAxisMotion"), ShotIdx),
				Burst.Shots[ShotIdx].YawDegrees, static_cast<float>(ExpectedYaw), 0.01f);

			RefPitch.Kick(Profile->Pitch.GetShotAngle(ShotIdx, 0.0f), Profile->Pitch, Profile->GetVerticalRecovery(), ShotIdx);
			RefYaw.Kick(Profile->Yaw.GetShotAngle(ShotIdx, 0.0f), Profile->Yaw, Profile->GetHorizontalRecovery(), ShotIdx);

			if (ShotIdx < 3)
			{
				constexpr int32 Substeps{ 24 };
				constexpr float StepDt{ 0.10f / static_cast<float>(Substeps) };
				for (int32 Step{ 0 }; Step < Substeps; ++Step)
				{
					ExpectedPitch += RefPitch.Advance(Profile->Pitch, Profile->GetVerticalRecovery(), StepDt, 0.0f, ExpectedPitch, -89.9, 89.9);
					ExpectedYaw += RefYaw.Advance(Profile->Yaw, Profile->GetHorizontalRecovery(), StepDt, 0.0f, ExpectedYaw, 0.0, 359.999);
				}
			}
		}
		while (RefPitch.IsActive() || RefYaw.IsActive())
		{
			constexpr float StepDt{ 1.0f / 240.0f };
			ExpectedPitch += RefPitch.Advance(Profile->Pitch, Profile->GetVerticalRecovery(), StepDt, 0.0f, ExpectedPitch, -89.9, 89.9);
			ExpectedYaw += RefYaw.Advance(Profile->Yaw, Profile->GetHorizontalRecovery(), StepDt, 0.0f, ExpectedYaw, 0.0, 359.999);
		}
		TestEqual(TEXT("Settled pitch matches FAxisMotion"), Burst.FinalSample.PitchDegrees, static_cast<float>(ExpectedPitch), 0.01f);
		TestEqual(TEXT("Settled yaw matches FAxisMotion"), Burst.FinalSample.YawDegrees, static_cast<float>(ExpectedYaw), 0.01f);
		TestEqual(TEXT("Final sample phase is settled"), Burst.FinalSample.Phase, EEquipmentRecoilPreviewPhase::Settled);

		FEquipmentRecoilPreviewConfig OverlapConfig{ BurstConfig };
		OverlapConfig.FireRateRPM = 1200.0f;
		const FEquipmentRecoilPreviewResult Overlap{ FEquipmentRecoilPreviewSimulation::Simulate(*Profile, OverlapConfig) };
		if (TestEqual(TEXT("All overlapping shots fired"), Overlap.Shots.Num(), 4))
		{
			// At 50 ms only 5/8 of the first 80 ms linear kick has reached the camera.
			TestEqual(TEXT("First kick still active at shot two"), Overlap.Shots[1].PitchDegrees, 1.25f, 0.001f);
			TestEqual(TEXT("First kick completes while second advances"), Overlap.Shots[2].PitchDegrees, 2.625f, 0.001f);
			TestEqual(TEXT("Overlapping impulses retain their recovery ratios"),
				Overlap.FinalSample.PitchDegrees, 2.75f, 0.001f);
		}

		// Slow cadence (60 RPM -> 1.0s interval >= 0.40s PatternResetDelay): every shot resets to index 0
		FEquipmentRecoilPreviewConfig SlowConfig{ BurstConfig };
		SlowConfig.ShotCount = 3;
		SlowConfig.FireRateRPM = 60.0f;
		const FEquipmentRecoilPreviewResult Slow{ FEquipmentRecoilPreviewSimulation::Simulate(*Profile, SlowConfig) };
		for (int32 ShotIdx{ 0 }; ShotIdx < Slow.Shots.Num(); ++ShotIdx)
		{
			TestEqual(FString::Printf(TEXT("Slow shot %d resets pattern index"), ShotIdx), Slow.Shots[ShotIdx].PatternIndex, 0);
		}
		// Shared mode applies Recovery to both axes, ignoring separate HorizontalRecovery overrides.
		Profile->bSeparateAxisRecovery = false;
		Profile->Recovery = FEquipmentRecoilRecovery{};
		Profile->Recovery.RecoveryRatio = 1.0f;
		Profile->Recovery.RecoverySpeed = 10.0f;
		Profile->Recovery.RecoveryDelay = 0.02f;
		const FEquipmentRecoilPreviewResult Shared{ FEquipmentRecoilPreviewSimulation::Simulate(*Profile, BurstConfig) };
		TestEqual(TEXT("Shared recovery returns pitch to zero"), Shared.FinalSample.PitchDegrees, 0.0f, 0.01f);
		TestEqual(TEXT("Shared recovery returns yaw to zero"), Shared.FinalSample.YawDegrees, 0.0f, 0.01f);
	});

	It("samples burst density with the same overlap, strength reversals, recovery and resets as the visible path", [this]()
	{
		UEquipmentRecoilProfile* const Profile{ NewObject<UEquipmentRecoilProfile>(GetTransientPackage()) };
		Profile->Pitch = FEquipmentRecoilAxis{};
		Profile->Pitch.BaseKickDegrees = 2.0f;
		Profile->Pitch.KickDuration = 0.1f;
		Profile->Pitch.VariationDegreesByShot.EditorCurveData.AddKey(0.0f, 1.0f);
		Profile->Pitch.VariationDegreesByShot.EditorCurveData.AddKey(1.0f, 0.5f);
		Profile->Pitch.VariationDegreesByShot.EditorCurveData.AddKey(2.0f, 0.0f);
		Profile->Pitch.StrengthByShot.EditorCurveData.AddKey(0.0f, 1.0f);
		Profile->Pitch.StrengthByShot.EditorCurveData.AddKey(1.0f, 0.5f);
		Profile->Yaw = FEquipmentRecoilAxis{};
		Profile->Yaw.BaseKickDegrees = 8.0f;
		Profile->Yaw.KickDuration = 0.05f;
		Profile->Yaw.VariationDegreesByShot.EditorCurveData.AddKey(0.0f, 2.0f);
		Profile->Yaw.VariationDegreesByShot.EditorCurveData.AddKey(1.0f, 1.0f);
		Profile->Yaw.VariationDegreesByShot.EditorCurveData.AddKey(2.0f, 0.0f);
		Profile->Yaw.StrengthByShot.EditorCurveData.AddKey(0.0f, -1.0f);
		Profile->Yaw.StrengthByShot.EditorCurveData.AddKey(1.0f, 1.0f);
		Profile->Recovery = FEquipmentRecoilRecovery{};
		Profile->Recovery.RecoverySpeed = 100.0f;

		FEquipmentRecoilPreviewConfig Config;
		Config.ShotCount = 4;
		Config.FireRateRPM = 1200.0f;
		Config.bZeroVariation = true;
		Config.RandomSeed = 42;
		for (const float RPM : { 1200.0f, 700.0f, 60.0f })
		{
			Config.FireRateRPM = RPM;
			Profile->Recovery.RecoveryRatio = 0.5f;
			const FEquipmentRecoilPreviewResult Mean{ FEquipmentRecoilPreviewSimulation::Simulate(*Profile, Config) };
			FEquipmentRecoilBurstDensity Density;
			if (!TestTrue(TEXT("Mean keeps burst density available"), Density.Initialize(*Profile, Mean)))
			{
				return;
			}
			for (int32 Burst{ 0 }; Burst < 4; ++Burst)
			{
				Density.AddBurst(*Profile, Mean);
				FEquipmentRecoilPreviewConfig SampleConfig{ Config };
				SampleConfig.bZeroVariation = false;
				SampleConfig.RandomSeed = FEquipmentRecoilBurstDensity::FirstSeed + Burst;
				const FEquipmentRecoilPreviewResult Sample{ FEquipmentRecoilPreviewSimulation::Simulate(*Profile, SampleConfig) };
				for (int32 Index{ 1 }; Index < Sample.Shots.Num(); ++Index)
				{
					const FVector2D Point{ Density.ImpactsByShot[Index][Burst] };
					TestTrue(TEXT("Sample matches the corresponding seeded impact at preview distance"),
						(Point * Config.DistanceMeters).Equals(Sample.Shots[Index].OffsetMeters, 0.00001));
				}
			}
			TestTrue(TEXT("Fixed origin never contributes to density"), Density.ImpactsByShot[0].IsEmpty());
			TestFalse(TEXT("Variation survives a later fixed kick"), Density.ImpactsByShot.Last()[0].Equals(Density.ImpactsByShot.Last()[1]));
		}
	});

	It("skips deterministic impacts and ignores a variation key on the last kick", [this]()
	{
		UEquipmentRecoilProfile* const Profile{ NewObject<UEquipmentRecoilProfile>(GetTransientPackage()) };
		Profile->Yaw.VariationDegreesByShot.EditorCurveData.UpdateOrAddKey(0.0f, 0.0f);
		Profile->Yaw.VariationDegreesByShot.EditorCurveData.AddKey(1.0f, 1.0f);
		FEquipmentRecoilPreviewConfig Config;
		FEquipmentRecoilBurstDensity Density;
		Config.ShotCount = 2;
		TestFalse(TEXT("No impact after the only variable kick"),
			Density.Initialize(*Profile, FEquipmentRecoilPreviewSimulation::Simulate(*Profile, Config)));
		Config.ShotCount = 3;
		const FEquipmentRecoilPreviewResult Pattern{ FEquipmentRecoilPreviewSimulation::Simulate(*Profile, Config) };
		if (TestTrue(TEXT("Third impact varies"), Density.Initialize(*Profile, Pattern)))
		{
			Density.AddBurst(*Profile, Pattern);
			TestTrue(TEXT("Second shot stays fixed"), Density.ImpactsByShot[1].IsEmpty());
			TestEqual(TEXT("First variable impact recorded"), Density.ImpactsByShot[2].Num(), 1);
		}
	});

	It("finishes slow bursts before bounding recovery and distinguishes an unfinished return", [this]()
	{
		UEquipmentRecoilProfile* const Profile{ NewObject<UEquipmentRecoilProfile>(GetTransientPackage()) };
		FEquipmentRecoilPreviewConfig Config;
		Config.ShotCount = 60;
		Config.FireRateRPM = 30.0f;
		const FEquipmentRecoilPreviewResult Slow{ FEquipmentRecoilPreviewSimulation::Simulate(*Profile, Config) };
		TestEqual(TEXT("Slowest burst fires every shot"), Slow.Shots.Num(), 60);
		TestEqual(TEXT("Last shot fires at 118 seconds"), Slow.BurstEndTime, 118.0f, 0.001f);
		TestTrue(TEXT("Slow burst includes recovery"), Slow.HasSettled() && Slow.TotalDuration > Slow.BurstEndTime);

		Config.ShotCount = 1;
		Profile->Recovery.RecoverySpeed = 0.001f;
		const FEquipmentRecoilPreviewResult Limited{ FEquipmentRecoilPreviewSimulation::Simulate(*Profile, Config) };
		TestEqual(TEXT("Recovery preview is bounded"), Limited.TotalDuration, 30.0f, 0.001f);
		TestFalse(TEXT("A timed-out return has no settle marker"), Limited.HasSettled());
		TestEqual(TEXT("Timeout preserves motion phase"), Limited.FinalSample.Phase, EEquipmentRecoilPreviewPhase::Recovering);
	});

	It("includes burst density in Fit Pattern only while visible", [this]()
	{
		if (!FSlateApplication::IsInitialized())
		{
			return;
		}
		const TSharedRef<SEquipmentRecoilTargetCanvas> Canvas{ SNew(SEquipmentRecoilTargetCanvas) };
		UEquipmentRecoilProfile* const Profile{ NewObject<UEquipmentRecoilProfile>(GetTransientPackage()) };
		Profile->Yaw.VariationDegreesByShot.EditorCurveData.UpdateOrAddKey(0.0f, 30.0f);
		FEquipmentRecoilPreviewConfig Config;
		Config.ShotCount = 2;
		Config.bZeroVariation = true;
		const TSharedRef<FEquipmentRecoilPreviewResult> Pattern{
			MakeShared<FEquipmentRecoilPreviewResult>(FEquipmentRecoilPreviewSimulation::Simulate(*Profile, Config)) };
		Canvas->SetSimulationResult(Pattern);
		Canvas->FitPattern();
		const float WithoutDensity{ Canvas->GetPixelsPerMeter() };
		const TSharedRef<FEquipmentRecoilBurstDensity> Density{ MakeShared<FEquipmentRecoilBurstDensity>() };
		if (!TestTrue(TEXT("Variable yaw sampled"), Density->Initialize(*Profile, Pattern.Get())))
		{
			return;
		}
		for (int32 Run{ 0 }; Run < 32; ++Run)
		{
			Density->AddBurst(*Profile, Pattern.Get());
		}
		Canvas->SetBurstDensity(Density);
		const float WithDensity{ Canvas->GetPixelsPerMeter() };
		const double Width{ (Density->MaxAtOneMeter.X - Density->MinAtOneMeter.X) * Config.DistanceMeters };
		TestTrue(TEXT("Cloud fits at ten meters"), WithDensity < WithoutDensity && WithDensity * Width <= 640.0);
		TestTrue(TEXT("Static view shows the whole burst"), Canvas->HasVisibleBurstDensity());
		Canvas->SetPlaybackState(false, 0.0f);
		TestFalse(TEXT("Playback hides future impacts"), Canvas->HasVisibleBurstDensity());
		Canvas->SetPlaybackState(false, Pattern->BurstEndTime);
		TestTrue(TEXT("Second impact reveals spread"), Canvas->HasVisibleBurstDensity());
		Canvas->SetBurstDensity(nullptr);
		TestFalse(TEXT("Disabling clears the mesh"), Canvas->HasVisibleBurstDensity());
		TestEqual(TEXT("Hiding density restores the original fit"), Canvas->GetPixelsPerMeter(), WithoutDensity);
	});

	It("fits both extremes around the moving FPS reticle even for long range patterns", [this]()
	{
		if (!FSlateApplication::IsInitialized())
		{
			return;
		}
		const TSharedRef<SEquipmentRecoilTargetCanvas> Canvas{ SNew(SEquipmentRecoilTargetCanvas) };
		const TSharedRef<FEquipmentRecoilPreviewResult> Pattern{ MakeShared<FEquipmentRecoilPreviewResult>() };
		Pattern->Shots.AddDefaulted_GetRef().OffsetMeters = FVector2D{ 0.0, -2.0 };
		Pattern->Samples.AddDefaulted_GetRef().OffsetMeters = FVector2D{ 0.0, 18.0 };
		Canvas->SetSimulationResult(Pattern);
		Canvas->FitPattern();
		const float FixedZoom{ Canvas->GetPixelsPerMeter() };
		FEquipmentRecoilCanvasViewOptions Options;
		Options.CameraMode = EEquipmentRecoilPreviewCameraMode::ReticleFixedFPS;
		Canvas->SetViewOptions(Options);
		TestEqual(TEXT("Changing modes refits an already fitted pattern"), Canvas->GetPixelsPerMeter(), FixedZoom * 0.5f, 0.001f);
		Canvas->FitPattern();
		// Before first paint the canvas uses its 640 x 480 fallback size.
		const float FpsZoom{ Canvas->GetPixelsPerMeter() };
		TestTrue(TEXT("Opposite extreme fits between reticle and edge"), FpsZoom > 0.0f && FpsZoom * 20.0f <= 240.0f);
		const auto Scroll = [&Canvas](const float Amount)
		{
			Canvas->OnMouseWheel(FGeometry{}, FPointerEvent{ 0u, FVector2D::ZeroVector, FVector2D::ZeroVector,
				{}, EKeys::MouseWheelAxis, Amount, {} });
		};
		Scroll(1.0f);
		TestTrue(TEXT("Wheel can zoom in from a wide fit"), Canvas->GetPixelsPerMeter() > FpsZoom);
		Scroll(-1.0f);
		TestEqual(TEXT("Wheel can return to the fitted scale"), Canvas->GetPixelsPerMeter(), FpsZoom, 0.001f);
	});

	LatentIt("refreshes the preview after an external curve key is deleted without a property event", [this](const FDoneDelegate& Done)
	{
		if (!GEditor || !FSlateApplication::IsInitialized() || IsRunningCommandlet())
		{
			Done.Execute();
			return;
		}
		UEquipmentRecoilProfile* const Profile{ NewObject<UEquipmentRecoilProfile>(GetTransientPackage()) };
		UCurveFloat* const Curve{ NewObject<UCurveFloat>(GetTransientPackage()) };
		const FKeyHandle FirstKey{ Curve->FloatCurve.AddKey(0.0f, 2.0f) };
		Curve->FloatCurve.AddKey(1.0f, 1.0f);
		Profile->Pitch.StrengthByShot.ExternalCurve = Curve;
		const TSharedRef<FEquipmentRecoilProfileEditorToolkit> Toolkit{
			FEquipmentRecoilProfileEditorToolkit::OpenEditor(EToolkitMode::Standalone, nullptr, Profile) };
		const auto ReadPitch = [Toolkit]() { return Toolkit->GetPreviewPanel()->GetSimulationResult().Shots[1].PitchDegrees; };
		TestEqual(TEXT("External multiplier is initially applied"), ReadPitch(), 1.77f, 0.001f);
		// Match FRichCurveEditorModel::RemoveKeys, which calls Modify before DeleteKey.
		Curve->Modify();
		Curve->FloatCurve.DeleteKey(FirstKey);
		FTSTicker::GetCoreTicker().AddTicker(TEXT("VerifyRecoilCurveRefresh"), 0.0f, [this, ReadPitch, Profile, Done](float)
		{
			TestEqual(TEXT("Preview uses remaining key"), ReadPitch(), 0.885f, 0.001f);
			GEditor->GetEditorSubsystem<UAssetEditorSubsystem>()->CloseAllEditorsForAsset(Profile);
			Done.Execute();
			return false;
		});
	});

	LatentIt("refreshes burst density when an external variation key is deleted", [this](const FDoneDelegate& Done)
	{
		if (!GEditor || !FSlateApplication::IsInitialized() || IsRunningCommandlet())
		{
			Done.Execute();
			return;
		}
		UEquipmentRecoilProfile* const Profile{ NewObject<UEquipmentRecoilProfile>(GetTransientPackage()) };
		UCurveFloat* const Curve{ NewObject<UCurveFloat>(GetTransientPackage()) };
		const FKeyHandle FirstKey{ Curve->FloatCurve.AddKey(0.0f, 0.5f) };
		Curve->FloatCurve.AddKey(1.0f, 0.0f);
		Profile->Yaw.VariationDegreesByShot.ExternalCurve = Curve;
		const TSharedRef<FEquipmentRecoilProfileEditorToolkit> Toolkit{
			FEquipmentRecoilProfileEditorToolkit::OpenEditor(EToolkitMode::Standalone, nullptr, Profile) };
		const TSharedPtr<SEquipmentRecoilPreviewPanel> Panel{ Toolkit->GetPreviewPanel() };
		TestNull(TEXT("Density is off by default"), Panel->GetBurstDensity());
		Panel->SetBurstDensityEnabled(true);
		TestNotNull(TEXT("External key enables sampling"), Panel->GetBurstDensity());
		Curve->Modify();
		Curve->FloatCurve.DeleteKey(FirstKey);
		FTSTicker::GetCoreTicker().AddTicker(TEXT("VerifyRecoilVariationRefresh"), 0.0f, [this, Panel, Profile, Done](float)
		{
			TestNull(TEXT("Remaining zero key removes the cloud"), Panel->GetBurstDensity());
			GEditor->GetEditorSubsystem<UAssetEditorSubsystem>()->CloseAllEditorsForAsset(Profile);
			Done.Execute();
			return false;
		});
	});

	It("scales physical target offsets with distance and respects shot count, seed, mean mode, and sampling", [this]()
	{
		const FVector2D Offset10m{ FEquipmentRecoilPreviewSimulation::ProjectAnglesToTargetMeters(2.0f, 3.0f, 10.0f) };
		const FVector2D Offset25m{ FEquipmentRecoilPreviewSimulation::ProjectAnglesToTargetMeters(2.0f, 3.0f, 25.0f) };
		const FVector2D Offset50m{ FEquipmentRecoilPreviewSimulation::ProjectAnglesToTargetMeters(2.0f, 3.0f, 50.0f) };

		const double ExpectedX10{ 10.0 * FMath::Tan(FMath::DegreesToRadians(2.0)) };
		const double ExpectedY10{ 10.0 * FMath::Tan(FMath::DegreesToRadians(3.0)) / FMath::Cos(FMath::DegreesToRadians(2.0)) };
		TestEqual(TEXT("10m X projection matches tan(yaw)"), Offset10m.X, ExpectedX10, 0.0001);
		TestEqual(TEXT("10m Y projection matches tan(pitch)/cos(yaw)"), Offset10m.Y, ExpectedY10, 0.0001);
		TestEqual(TEXT("25m X scales 2.5x from 10m"), Offset25m.X, Offset10m.X * 2.5, 0.0001);
		TestEqual(TEXT("50m Y scales 5.0x from 10m"), Offset50m.Y, Offset10m.Y * 5.0, 0.0001);

		UEquipmentRecoilProfile* const Profile{ NewObject<UEquipmentRecoilProfile>(GetTransientPackage()) };
		Profile->Yaw.VariationDegreesByShot.EditorCurveData.UpdateOrAddKey(0.0f, 0.45f);

		FEquipmentRecoilPreviewConfig ConfigA;
		ConfigA.DistanceMeters = 10.0f;
		ConfigA.ShotCount = 15;
		ConfigA.FireRateRPM = 700.0f;
		ConfigA.RandomSeed = 42;
		ConfigA.bZeroVariation = false;

		const FEquipmentRecoilPreviewResult RunA1{ FEquipmentRecoilPreviewSimulation::Simulate(*Profile, ConfigA) };
		const FEquipmentRecoilPreviewResult RunA2{ FEquipmentRecoilPreviewSimulation::Simulate(*Profile, ConfigA) };
		TestEqual(TEXT("Shot count honored"), RunA1.Shots.Num(), 15);
		TestEqual(TEXT("Deterministic seed reproduces exact final yaw"), RunA1.Shots.Last().YawDegrees, RunA2.Shots.Last().YawDegrees, 0.0001f);

		FEquipmentRecoilPreviewConfig ConfigB{ ConfigA };
		ConfigB.RandomSeed = 9999;
		const FEquipmentRecoilPreviewResult RunB{ FEquipmentRecoilPreviewSimulation::Simulate(*Profile, ConfigB) };
		TestNotEqual(TEXT("Different seed alters randomized variation"), RunA1.Shots.Last().YawDegrees, RunB.Shots.Last().YawDegrees);

		FEquipmentRecoilPreviewConfig MeanA{ ConfigA };
		MeanA.bZeroVariation = true;
		FEquipmentRecoilPreviewConfig MeanB{ ConfigB };
		MeanB.bZeroVariation = true;
		const FEquipmentRecoilPreviewResult MeanRunA{ FEquipmentRecoilPreviewSimulation::Simulate(*Profile, MeanA) };
		const FEquipmentRecoilPreviewResult MeanRunB{ FEquipmentRecoilPreviewSimulation::Simulate(*Profile, MeanB) };
		TestEqual(TEXT("Mean mode is seed-independent"), MeanRunA.Shots.Last().YawDegrees, MeanRunB.Shots.Last().YawDegrees, 0.0001f);

		FEquipmentRecoilPreviewConfig FarConfig{ MeanA };
		FarConfig.DistanceMeters = 40.0f;
		const FEquipmentRecoilPreviewResult FarRun{ FEquipmentRecoilPreviewSimulation::Simulate(*Profile, FarConfig) };
		TestEqual(TEXT("40m group height is 4x 10m group height"),
			FarRun.GetGroupSizeMeters().Y, MeanRunA.GetGroupSizeMeters().Y * 4.0, 0.001);

		const FEquipmentRecoilPreviewSample MidShotSample{ MeanRunA.SampleAtTime(MeanRunA.Shots[5].FireTime) };
		TestEqual(TEXT("SampleAtTime matches shot pitch"), MidShotSample.PitchDegrees, MeanRunA.Shots[5].PitchDegrees, 0.01f);
		TestEqual(TEXT("SampleAtTime reports shots fired"), MidShotSample.ShotsFired, 6);
	});

	It("routes EquipmentRecoilProfile assets to the custom recoil profile editor definition", [this]()
	{
		const UAssetDefinition* const Definition{
			UAssetDefinitionRegistry::Get()->GetAssetDefinitionForClass(UEquipmentRecoilProfile::StaticClass()) };
		if (!TestNotNull(TEXT("Recoil profile asset definition registered"), Definition))
		{
			return;
		}
		TestEqual(TEXT("Asset definition targets UEquipmentRecoilProfile"),
			Definition->GetAssetClass().Get(), UEquipmentRecoilProfile::StaticClass());

		if (GEditor && FSlateApplication::IsInitialized() && !IsRunningCommandlet())
		{
			UEquipmentRecoilProfile* const Profile{ NewObject<UEquipmentRecoilProfile>(GetTransientPackage()) };
			UAssetEditorSubsystem* const AssetEditors{ GEditor->GetEditorSubsystem<UAssetEditorSubsystem>() };
			if (!TestNotNull(TEXT("AssetEditorSubsystem available"), AssetEditors))
			{
				return;
			}
			ON_SCOPE_EXIT
			{
				AssetEditors->CloseAllEditorsForAsset(Profile);
			};

			const bool bOpened{ AssetEditors->OpenEditorForAsset(Profile) };
			TestTrue(TEXT("Opened custom recoil profile editor"), bOpened);
			IAssetEditorInstance* const EditorInstance{ AssetEditors->FindEditorForAsset(Profile, false) };
			if (TestNotNull(TEXT("Editor instance tracked"), EditorInstance))
			{
				TestEqual(TEXT("Uses custom recoil toolkit name"),
					EditorInstance->GetEditorName(), FEquipmentRecoilProfileEditorToolkit::ToolkitFName);

				auto* const Toolkit{ static_cast<FEquipmentRecoilProfileEditorToolkit*>(EditorInstance) };
				if (const UToolMenus* const ToolMenus{ UToolMenus::Get() })
				{
					TestTrue(TEXT("Registers recoil editor toolbar menu"),
						ToolMenus->IsMenuRegistered(Toolkit->GetToolMenuToolbarName()));
				}

				TestTrue(TEXT("Recoil Preview tab opens by default"), Toolkit->IsPreviewTabOpen());
				Toolkit->TogglePreviewTab();
				TestFalse(TEXT("Toolbar toggle closes foreground Recoil Preview tab"), Toolkit->IsPreviewTabOpen());
				Toolkit->TogglePreviewTab();
				TestTrue(TEXT("Toolbar toggle reopens closed Recoil Preview tab"), Toolkit->IsPreviewTabOpen());

				if (const TSharedPtr<SEquipmentRecoilPreviewPanel> Panel{ Toolkit->GetPreviewPanel() })
				{
					const float ZoomBeforeDisableChange{ Panel->GetCanvasPixelsPerMeter() };
					Panel->SetDistanceMeters(40.0f);
					TestEqual(TEXT("Distance change keeps zoom unchanged while Auto Zoom is off"),
						Panel->GetCanvasPixelsPerMeter(), ZoomBeforeDisableChange, 0.001f);

					Panel->SetAutoZoomOnDistanceChange(true);
					const float ZoomAt40m{ Panel->GetCanvasPixelsPerMeter() };
					Panel->SetDistanceMeters(10.0f);
					const float ZoomAt10m{ Panel->GetCanvasPixelsPerMeter() };
					TestTrue(TEXT("Auto Zoom zooms in when switching to a closer distance"), ZoomAt10m > ZoomAt40m * 2.0f);
				}
			}
		}
	});
}

#endif
