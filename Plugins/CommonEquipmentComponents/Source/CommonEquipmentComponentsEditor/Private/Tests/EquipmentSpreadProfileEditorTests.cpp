#if WITH_DEV_AUTOMATION_TESTS

#include "AssetDefinition.h"
#include "AssetDefinitionRegistry.h"
#include "Components/EquipmentComponent_Spread.h"
#include "Containers/Ticker.h"
#include "Curves/CurveFloat.h"
#include "Curves/KeyHandle.h"
#include "Curves/RichCurve.h"
#include "Editor.h"
#include "Framework/Application/SlateApplication.h"
#include "Input/Events.h"
#include "InputCoreTypes.h"
#include "Layout/Geometry.h"
#include "Math/Rotator.h"
#include "Math/UnrealMathUtility.h"
#include "Math/Vector2D.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "Spread/EquipmentSpreadMath.h"
#include "Spread/EquipmentSpreadPreviewSimulation.h"
#include "Spread/EquipmentSpreadProfile.h"
#include "Spread/EquipmentSpreadProfileEditorToolkit.h"
#include "Spread/SEquipmentSpreadPreviewPanel.h"
#include "Spread/SEquipmentSpreadTargetCanvas.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "Templates/SharedPointer.h"
#include "ToolMenus.h"
#include "Toolkits/IToolkit.h"
#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"
#include "Widgets/DeclarativeSyntaxSupport.h"

BEGIN_DEFINE_SPEC(FEquipmentSpreadProfileEditorSpec, "Equipment.Editor.SpreadProfileEditor",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
END_DEFINE_SPEC(FEquipmentSpreadProfileEditorSpec)

void FEquipmentSpreadProfileEditorSpec::Define()
{
	It("matches runtime spread math across opening pair, bloom capping, recovery curves, instant recovery, and burst resets", [this]()
	{
		UEquipmentSpreadProfile* const Profile{ NewObject<UEquipmentSpreadProfile>(GetTransientPackage()) };
		Profile->BaseSpreadAngle = 0.10f;
		Profile->MaxSpreadAngle = 0.60f;
		Profile->SpreadPerShot = 0.20f;
		Profile->RecoveryDelay = 0.125f;
		Profile->RecoveryDuration = 0.25f;
		Profile->MovementMultiplier = 1.5f;
		Profile->ADSMultiplier = 0.5f;
		Profile->RecoveryProgress.EditorCurveData.AddKey(0.0f, 0.0f);
		Profile->RecoveryProgress.EditorCurveData.AddKey(0.5f, 0.75f);
		Profile->RecoveryProgress.EditorCurveData.AddKey(1.0f, 1.0f);

		FEquipmentSpreadPreviewConfig Config;
		Config.DistanceMeters = 25.0f;
		Config.ShotCount = 6;
		Config.FireRateRPM = 600.0f; // 0.10s interval (< RecoveryDelay 0.125s)
		Config.RandomSeed = 803;
		Config.bMoving = true;
		Config.bAiming = true;

		const FEquipmentSpreadPreviewResult Result{ FEquipmentSpreadPreviewSimulation::Simulate(*Profile, Config) };
		TestEqual(TEXT("Exact shot count simulated"), Result.Shots.Num(), 6);
		TestEqual(TEXT("Burst end time"), Result.BurstEndTime, 0.50f, 0.001f);
		TestTrue(TEXT("Has settled after recovery tail"), Result.HasSettled());

		FComponentState_Spread RefState;
		RefState.Seed = Config.RandomSeed;
		for (int32 ShotIdx{ 0 }; ShotIdx < 6; ++ShotIdx)
		{
			const double FireTime{ static_cast<double>(ShotIdx) * 0.10 };
			const float ExpectedAngle{ UE::Equipment::Spread::Angle(RefState, *Profile, FireTime, true, true) };
			const FVector ExpectedDir{ ExpectedAngle > 0.0f
				? UE::Equipment::Spread::Direction(FRotator::ZeroRotator, RefState.Seed, ShotIdx, ExpectedAngle)
				: FVector::ForwardVector };
			const FVector2D ExpectedOffset{ FEquipmentSpreadPreviewSimulation::ProjectDirectionToTargetMeters(ExpectedDir, 25.0f) };

			TestEqual(FString::Printf(TEXT("Shot %d angle matches runtime"), ShotIdx),
				Result.Shots[ShotIdx].SpreadAngleDegrees, ExpectedAngle, 0.0001f);
			TestEqual(FString::Printf(TEXT("Shot %d X matches runtime Direction"), ShotIdx),
				Result.Shots[ShotIdx].OffsetMeters.X, ExpectedOffset.X, 0.0001);
			TestEqual(FString::Printf(TEXT("Shot %d Y matches runtime Direction"), ShotIdx),
				Result.Shots[ShotIdx].OffsetMeters.Y, ExpectedOffset.Y, 0.0001);

			UE::Equipment::Spread::Advance(RefState, *Profile, FireTime);
		}

		// Halfway through curved recovery after burst end (0.50 + 0.125 + 0.125 = 0.75s)
		const float ExpectedHalfRecovery{ UE::Equipment::Spread::Angle(RefState, *Profile, 0.75, true, true) };
		const FEquipmentSpreadPreviewSample MidRecovery{ Result.SampleAtTime(0.75f) };
		TestEqual(TEXT("Mid-recovery angle matches curved runtime Angle"),
			MidRecovery.SpreadAngleDegrees, ExpectedHalfRecovery, 0.01f);
		TestEqual(TEXT("Final settled angle returns to effective base"),
			Result.FinalSample.SpreadAngleDegrees, Result.EffectiveBaseAngleDegrees, 0.001f);

		// Instant recovery (RecoveryDuration = 0)
		Profile->RecoveryDuration = 0.0f;
		const FEquipmentSpreadPreviewResult Instant{ FEquipmentSpreadPreviewSimulation::Simulate(*Profile, Config) };
		TestTrue(TEXT("Instant recovery settles cleanly"), Instant.HasSettled());
		TestEqual(TEXT("Instant recovery snaps back after RecoveryDelay"),
			Instant.SampleAtTime(Instant.BurstEndTime + Profile->RecoveryDelay + 0.01f).SpreadAngleDegrees,
			Instant.EffectiveBaseAngleDegrees, 0.001f);

		// Slow cadence (60 RPM -> 1.0s interval) resets burst index every shot
		FEquipmentSpreadPreviewConfig SlowConfig{ Config };
		SlowConfig.ShotCount = 3;
		SlowConfig.FireRateRPM = 60.0f;
		const FEquipmentSpreadPreviewResult Slow{ FEquipmentSpreadPreviewSimulation::Simulate(*Profile, SlowConfig) };
		for (int32 ShotIdx{ 0 }; ShotIdx < Slow.Shots.Num(); ++ShotIdx)
		{
			TestEqual(FString::Printf(TEXT("Slow shot %d resets burst index"), ShotIdx), Slow.Shots[ShotIdx].BurstIndex, 0);
		}
	});

	It("matches the default rifle ADS cone at 10 m and settles after 30 shots at 700 RPM", [this]()
	{
		UEquipmentSpreadProfile* const Profile{ NewObject<UEquipmentSpreadProfile>(GetTransientPackage()) };
		FEquipmentSpreadPreviewConfig Config;
		Config.DistanceMeters = 10.0f;
		Config.bAiming = true;
		const FEquipmentSpreadPreviewResult DefaultRun{ FEquipmentSpreadPreviewSimulation::Simulate(*Profile, Config) };
		if (!TestEqual(TEXT("Full magazine"), DefaultRun.Shots.Num(), 30)) { return; }
		TestEqual(TEXT("First shot centered"), DefaultRun.Shots[0].RadiusMeters, 0.0f);
		TestEqual(TEXT("Second shot centered"), DefaultRun.Shots[1].RadiusMeters, 0.0f);
		TestEqual(TEXT("Third shot opens the cone"), DefaultRun.Shots[2].SpreadAngleDegrees, 0.11f, 0.0001f);
		TestEqual(TEXT("Fourth shot"), DefaultRun.Shots[3].SpreadAngleDegrees, 0.22f, 0.0001f);
		TestEqual(TEXT("Slow growth through shot 20"), DefaultRun.Shots[19].SpreadAngleDegrees, 0.3256f, 0.0001f);
		TestEqual(TEXT("Shot 21 reaches the cap"), DefaultRun.Shots[20].SpreadAngleDegrees, 0.33f, 0.0001f);
		TestEqual(TEXT("Peak radius at 10 m"), DefaultRun.PeakConeRadiusMeters, 0.0576f, 0.0001f);
		TestTrue(TEXT("Fractional fire time does not truncate recovery"), DefaultRun.HasSettled());
		TestEqual(TEXT("No residual bloom"), DefaultRun.FinalSample.BloomDegrees, 0.0f);
		TestEqual(TEXT("Last sample is back at base"), DefaultRun.FinalSample.SpreadAngleDegrees, Profile->BaseSpreadAngle);
	});

	It("samples post-shot bloom at time zero", [this]()
	{
		UEquipmentSpreadProfile* const Profile{ NewObject<UEquipmentSpreadProfile>(GetTransientPackage()) };
		Profile->SpreadByShot.EditorCurveData.Reset();
		Profile->BaseSpreadAngle = 0.1f;
		Profile->MaxSpreadAngle = 1.0f;
		Profile->SpreadPerShot = 0.2f;
		FEquipmentSpreadPreviewConfig Config;
		Config.ShotCount = 2;
		const FEquipmentSpreadPreviewResult Pair{ FEquipmentSpreadPreviewSimulation::Simulate(*Profile, Config) };
		const FEquipmentSpreadPreviewSample First{ Pair.SampleAtTime(0.0f) };
		TestEqual(TEXT("First impact uses pre-shot spread"), Pair.Shots[0].SpreadAngleDegrees, 0.1f, 0.0001f);
		TestEqual(TEXT("First sample counts the shot"), First.ShotsFired, 1);
		TestEqual(TEXT("First sample agrees with the readout"), First.ShotsFired, Pair.CountShotsFiredAtTime(0.0f));
		TestEqual(TEXT("First sample reflects bloom"), First.SpreadAngleDegrees, 0.3f, 0.0001f);
		TestEqual(TEXT("First sample is firing"), First.Phase, EEquipmentSpreadPreviewPhase::Firing);
		TestEqual(TEXT("Second boundary also uses post-shot spread"),
			Pair.SampleAtTime(Pair.BurstEndTime).SpreadAngleDegrees, 0.5f, 0.0001f);
	});

	It("finishes slow bursts before bounding recovery and distinguishes an unfinished return", [this]()
	{
		UEquipmentSpreadProfile* const Profile{ NewObject<UEquipmentSpreadProfile>(GetTransientPackage()) };
		FEquipmentSpreadPreviewConfig Config;
		Config.ShotCount = 60;
		Config.FireRateRPM = 30.0f;

		const FEquipmentSpreadPreviewResult Slow{ FEquipmentSpreadPreviewSimulation::Simulate(*Profile, Config) };
		TestEqual(TEXT("Slowest burst fires every shot"), Slow.Shots.Num(), 60);
		TestEqual(TEXT("Last shot fires at 118 seconds"), Slow.BurstEndTime, 118.0f, 0.001f);
		TestTrue(TEXT("Slow burst includes recovery and settles"), Slow.HasSettled() && Slow.TotalDuration > Slow.BurstEndTime);

		Profile->SpreadByShot.EditorCurveData.Reset();
		Profile->SpreadPerShot = 0.30f;
		Profile->RecoveryDuration = 60.0f;
		Config.ShotCount = 3;
		Config.FireRateRPM = 600.0f;
		const FEquipmentSpreadPreviewResult Limited{ FEquipmentSpreadPreviewSimulation::Simulate(*Profile, Config) };
		TestEqual(TEXT("Recovery tail is bounded at 30 seconds"), Limited.TotalDuration - Limited.BurstEndTime, 30.0f, 0.01f);
		TestFalse(TEXT("Timed-out recovery reports unsettled"), Limited.HasSettled());
		TestEqual(TEXT("Timeout preserves Recovering phase"), Limited.FinalSample.Phase, EEquipmentSpreadPreviewPhase::Recovering);
	});

	It("scales cones and hits with distance, applies stance modifiers, handles seeds and invalid bounds", [this]()
	{
		const float R10{ FEquipmentSpreadPreviewSimulation::ConeRadiusMeters(1.5f, 10.0f) };
		const float R25{ FEquipmentSpreadPreviewSimulation::ConeRadiusMeters(1.5f, 25.0f) };
		const float R50{ FEquipmentSpreadPreviewSimulation::ConeRadiusMeters(1.5f, 50.0f) };
		TestEqual(TEXT("10m radius matches D*tan(angle)"), R10, 10.0f * FMath::Tan(FMath::DegreesToRadians(1.5f)), 0.0001f);
		TestEqual(TEXT("25m radius scales 2.5x"), R25, R10 * 2.5f, 0.0001f);
		TestEqual(TEXT("50m radius scales 5.0x"), R50, R10 * 5.0f, 0.0001f);

		UEquipmentSpreadProfile* const Profile{ NewObject<UEquipmentSpreadProfile>(GetTransientPackage()) };
		Profile->BaseSpreadAngle = 0.40f;
		Profile->MaxSpreadAngle = 1.20f;
		Profile->MovementMultiplier = 2.0f;
		Profile->ADSMultiplier = 0.5f;

		FEquipmentSpreadPreviewConfig BaseCfg;
		BaseCfg.DistanceMeters = 10.0f;
		BaseCfg.ShotCount = 15;
		BaseCfg.RandomSeed = 42;
		const FEquipmentSpreadPreviewResult BaseRun{ FEquipmentSpreadPreviewSimulation::Simulate(*Profile, BaseCfg) };
		const FEquipmentSpreadPreviewResult BaseRepeat{ FEquipmentSpreadPreviewSimulation::Simulate(*Profile, BaseCfg) };
		TestFalse(TEXT("Valid bounds"), BaseRun.bInvalidBounds);
		TestEqual(TEXT("Deterministic seed reproduces exact hits"), BaseRun.Shots.Last().OffsetMeters.X, BaseRepeat.Shots.Last().OffsetMeters.X, 0.0001);

		FEquipmentSpreadPreviewConfig DiffSeedCfg{ BaseCfg };
		DiffSeedCfg.RandomSeed = 9999;
		const FEquipmentSpreadPreviewResult DiffSeedRun{ FEquipmentSpreadPreviewSimulation::Simulate(*Profile, DiffSeedCfg) };
		TestNotEqual(TEXT("Different seed alters sampled hits"), BaseRun.Shots.Last().OffsetMeters.X, DiffSeedRun.Shots.Last().OffsetMeters.X);

		FEquipmentSpreadPreviewConfig FarCfg{ BaseCfg };
		FarCfg.DistanceMeters = 40.0f;
		const FEquipmentSpreadPreviewResult FarRun{ FEquipmentSpreadPreviewSimulation::Simulate(*Profile, FarCfg) };
		TestEqual(TEXT("40m hits scale 4x from 10m"), FarRun.MaxHitRadiusMeters, BaseRun.MaxHitRadiusMeters * 4.0f, 0.001f);

		FEquipmentSpreadPreviewConfig MoveCfg{ BaseCfg };
		MoveCfg.bMoving = true;
		const FEquipmentSpreadPreviewResult MoveRun{ FEquipmentSpreadPreviewSimulation::Simulate(*Profile, MoveCfg) };
		TestEqual(TEXT("Moving doubles effective base angle"), MoveRun.EffectiveBaseAngleDegrees, BaseRun.EffectiveBaseAngleDegrees * 2.0f, 0.001f);

		FEquipmentSpreadPreviewConfig AdsCfg{ BaseCfg };
		AdsCfg.bAiming = true;
		const FEquipmentSpreadPreviewResult AdsRun{ FEquipmentSpreadPreviewSimulation::Simulate(*Profile, AdsCfg) };
		TestEqual(TEXT("ADS halves effective base angle"), AdsRun.EffectiveBaseAngleDegrees, BaseRun.EffectiveBaseAngleDegrees * 0.5f, 0.001f);

		Profile->BaseSpreadAngle = 2.0f;
		Profile->MaxSpreadAngle = 1.0f;
		const FEquipmentSpreadPreviewResult InvalidBounds{ FEquipmentSpreadPreviewSimulation::Simulate(*Profile, BaseCfg) };
		TestTrue(TEXT("Flags BaseSpreadAngle > MaxSpreadAngle"), InvalidBounds.bInvalidBounds);
		TestEqual(TEXT("Clamps effective max to base without NaN"), InvalidBounds.EffectiveMaxAngleDegrees, 2.0f, 0.001f);
	});

	It("projects the full runtime spread range including stance scaling", [this]()
	{
		UEquipmentSpreadProfile* const Profile{ NewObject<UEquipmentSpreadProfile>(GetTransientPackage()) };
		Profile->BaseSpreadAngle = 60.0f;
		Profile->MaxSpreadAngle = 89.0f;
		Profile->MovementMultiplier = 1.5f;
		FEquipmentSpreadPreviewConfig Config;
		Config.bMoving = true;
		Config.DistanceMeters = 25.0f;
		const FEquipmentSpreadPreviewResult Wide{ FEquipmentSpreadPreviewSimulation::Simulate(*Profile, Config) };
		const float ExpectedRadius{ 25.0f * FMath::Tan(FMath::DegreesToRadians(89.0f)) };
		TestEqual(TEXT("Runtime caps moving spread at 89 degrees"), Wide.Shots[0].SpreadAngleDegrees, 89.0f);
		TestEqual(TEXT("Base reaches full radius"), Wide.BaseConeRadiusMeters, ExpectedRadius, 0.001f);
		TestEqual(TEXT("Max reaches full radius"), Wide.MaxConeRadiusMeters, ExpectedRadius, 0.001f);
		TestEqual(TEXT("Live cone reaches full radius"), Wide.SampleAtTime(0.0f).ConeRadiusMeters, ExpectedRadius, 0.001f);
		TestTrue(TEXT("The cone contains the seeded impacts"), Wide.MaxHitRadiusMeters <= Wide.PeakConeRadiusMeters);
	});

	It("fits wide long-range cones and allows mouse-wheel zooming back to the fitted floor", [this]()
	{
		if (!FSlateApplication::IsInitialized())
		{
			return;
		}
		const TSharedRef<SEquipmentSpreadTargetCanvas> Canvas{ SNew(SEquipmentSpreadTargetCanvas) };
		const TSharedRef<FEquipmentSpreadPreviewResult> Wide{ MakeShared<FEquipmentSpreadPreviewResult>() };
		Wide->MaxConeRadiusMeters = 10.0f;
		Wide->PeakConeRadiusMeters = 1.0f;
		Wide->MaxHitRadiusMeters = 0.75f;
		Canvas->SetSimulationResult(Wide);
		Canvas->FitCone();
		const float FittedZoom{ Canvas->GetPixelsPerMeter() };
		TestTrue(TEXT("Wide cone zooms out below default 30 px/m floor"), FittedZoom > 0.0f && FittedZoom < 30.0f);

		FEquipmentSpreadCanvasViewOptions Options;
		Options.bShowReferenceCones = false;
		Canvas->SetViewOptions(Options);
		TestEqual(TEXT("Hidden max lets the active cone fill the view"), Canvas->GetPixelsPerMeter(), FittedZoom * 10.0f, 0.001f);
		Canvas->FitCone();
		TestEqual(TEXT("Explicit fit also ignores the hidden max"), Canvas->GetPixelsPerMeter(), FittedZoom * 10.0f, 0.001f);
		Options.bShowReferenceCones = true;
		Canvas->SetViewOptions(Options);
		TestEqual(TEXT("Showing max restores the wide fit"), Canvas->GetPixelsPerMeter(), FittedZoom, 0.001f);

		const auto Scroll = [&Canvas](const float Amount)
		{
			Canvas->OnMouseWheel(FGeometry{}, FPointerEvent{ 0u, FVector2D::ZeroVector, FVector2D::ZeroVector,
				{}, EKeys::MouseWheelAxis, Amount, {} });
		};
		Scroll(1.0f);
		TestTrue(TEXT("Wheel zooms in from wide fit"), Canvas->GetPixelsPerMeter() > FittedZoom);
		Scroll(-1.0f);
		TestEqual(TEXT("Wheel returns to fitted floor"), Canvas->GetPixelsPerMeter(), FittedZoom, 0.001f);
		Options.bShowReferenceCones = false;
		Canvas->SetViewOptions(Options);
		TestEqual(TEXT("Toggling overlays preserves manual zoom"), Canvas->GetPixelsPerMeter(), FittedZoom, 0.001f);
	});

	LatentIt("refreshes the preview after an external curve key is deleted without a property event", [this](const FDoneDelegate& Done)
	{
		if (!GEditor || !FSlateApplication::IsInitialized() || IsRunningCommandlet())
		{
			Done.Execute();
			return;
		}
		UEquipmentSpreadProfile* const Profile{ NewObject<UEquipmentSpreadProfile>(GetTransientPackage()) };
		Profile->BaseSpreadAngle = 0.0f;
		Profile->MaxSpreadAngle = 5.0f;
		Profile->SpreadPerShot = 0.5f;
		UCurveFloat* const Curve{ NewObject<UCurveFloat>(GetTransientPackage()) };
		const FKeyHandle FirstKey{ Curve->FloatCurve.AddKey(0.0f, 2.0f) };
		Curve->FloatCurve.AddKey(1.0f, 1.0f);
		Profile->SpreadByShot.ExternalCurve = Curve;

		const TSharedRef<FEquipmentSpreadProfileEditorToolkit> Toolkit{
			FEquipmentSpreadProfileEditorToolkit::OpenEditor(EToolkitMode::Standalone, nullptr, Profile) };
		const auto ReadShot1Angle = [Toolkit]() { return Toolkit->GetPreviewPanel()->GetSimulationResult().Shots[1].SpreadAngleDegrees; };
		TestEqual(TEXT("External multiplier is initially applied"), ReadShot1Angle(), 1.0f, 0.001f);

		Curve->Modify();
		Curve->FloatCurve.DeleteKey(FirstKey);
		FTSTicker::GetCoreTicker().AddTicker(TEXT("VerifySpreadCurveRefresh"), 0.0f, [this, ReadShot1Angle, Profile, Done](float)
		{
			TestEqual(TEXT("Preview uses remaining key"), ReadShot1Angle(), 0.5f, 0.001f);
			GEditor->GetEditorSubsystem<UAssetEditorSubsystem>()->CloseAllEditorsForAsset(Profile);
			Done.Execute();
			return false;
		});
	});

	It("routes EquipmentSpreadProfile assets to the custom spread editor, toolbar toggle, and Auto Zoom", [this]()
	{
		const UAssetDefinition* const Definition{
			UAssetDefinitionRegistry::Get()->GetAssetDefinitionForClass(UEquipmentSpreadProfile::StaticClass()) };
		if (!TestNotNull(TEXT("Spread profile asset definition registered"), Definition))
		{
			return;
		}
		TestEqual(TEXT("Asset definition targets UEquipmentSpreadProfile"),
			Definition->GetAssetClass().Get(), UEquipmentSpreadProfile::StaticClass());

		if (GEditor && FSlateApplication::IsInitialized() && !IsRunningCommandlet())
		{
			UEquipmentSpreadProfile* const Profile{ NewObject<UEquipmentSpreadProfile>(GetTransientPackage()) };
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
			TestTrue(TEXT("Opened custom spread profile editor"), bOpened);
			IAssetEditorInstance* const EditorInstance{ AssetEditors->FindEditorForAsset(Profile, false) };
			if (TestNotNull(TEXT("Editor instance tracked"), EditorInstance))
			{
				TestEqual(TEXT("Uses custom spread toolkit name"),
					EditorInstance->GetEditorName(), FEquipmentSpreadProfileEditorToolkit::ToolkitFName);

				auto* const Toolkit{ static_cast<FEquipmentSpreadProfileEditorToolkit*>(EditorInstance) };
				if (const UToolMenus* const ToolMenus{ UToolMenus::Get() })
				{
					TestTrue(TEXT("Registers spread editor toolbar menu"),
						ToolMenus->IsMenuRegistered(Toolkit->GetToolMenuToolbarName()));
				}

				TestTrue(TEXT("Spread Preview tab opens by default"), Toolkit->IsPreviewTabOpen());
				Toolkit->TogglePreviewTab();
				TestFalse(TEXT("Toolbar toggle closes foreground Spread Preview tab"), Toolkit->IsPreviewTabOpen());
				Toolkit->TogglePreviewTab();
				TestTrue(TEXT("Toolbar toggle reopens closed Spread Preview tab"), Toolkit->IsPreviewTabOpen());

				if (const TSharedPtr<SEquipmentSpreadPreviewPanel> Panel{ Toolkit->GetPreviewPanel() })
				{
					const float ZoomBeforeDisableChange{ Panel->GetCanvasPixelsPerMeter() };
					Panel->SetDistanceMeters(60.0f);
					TestEqual(TEXT("Distance change keeps zoom unchanged while Auto Zoom is off"),
						Panel->GetCanvasPixelsPerMeter(), ZoomBeforeDisableChange, 0.001f);

					Panel->SetAutoZoomOnDistanceChange(true);
					const float ZoomAt60m{ Panel->GetCanvasPixelsPerMeter() };
					Panel->SetDistanceMeters(15.0f);
					const float ZoomAt15m{ Panel->GetCanvasPixelsPerMeter() };
					TestTrue(TEXT("Auto Zoom zooms in when switching to a closer distance"), ZoomAt15m > ZoomAt60m * 2.0f);
				}
			}
		}
	});
}

#endif
