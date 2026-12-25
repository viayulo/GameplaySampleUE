#include "Misc/AutomationTest.h"

#if WITH_AUTOMATION_TESTS

#include "Components/SceneCaptureComponent2D.h"
#include "Containers/Array.h"
#include "Engine/EngineTypes.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Kismet/KismetRenderingLibrary.h"
#include "MassEntityConfigAsset.h"
#include "Math/Color.h"
#include "Math/Rotator.h"
#include "Math/UnrealMathUtility.h"
#include "Math/Vector.h"
#include "ProjectileBallisticsTrait.h"
#include "ProjectileFragments.h"
#include "ProjectileLauncherComponent.h"
#include "ProjectileTypes.h"
#include "ProjectileWaterStream.h"
#include "ProjectileWorldSubsystem.h"
#include "Templates/Casts.h"
#include "Tests/ProjectileTestCommon.h"
#include "UObject/UObjectGlobals.h"

namespace UE::MassProjectile::Tests
{
	[[nodiscard]] static UProjectileLauncherComponent* MakeWaterLauncher(FScopedTestWorld& Env)
	{
		auto* Shooter{ Env.SpawnBlockingBox(FVector::ZeroVector, FVector{ 10.0 }) };
		auto* Launcher{ NewObject<UProjectileLauncherComponent>(Shooter) };
		Launcher->SetupAttachment(Shooter->GetRootComponent());
		Launcher->RegisterComponent();
		FProjectileCoreConfigSharedFragment Settings;
		Settings.InitialSpeed = 1000.f;
		Settings.MaxLifetime = 1.f;
		Settings.MaxRange = 1500.f;
		Launcher->DefaultConfig = MakeConfigAsset(TEXT("Water"), Settings);
		Launcher->BeamClass = AProjectileWaterStream::StaticClass();
		Launcher->BeamPulseInterval = 1.5f;
		return Launcher;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FProjectileWaterFlightTest, "GameplayMassProjectile.Water.FlightAndRelease",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FProjectileWaterFlightTest::RunTest(const FString& Parameters)
{
	using namespace UE::MassProjectile::Tests;
	FScopedTestWorld Env;
	if (!TestTrue(TEXT("Water world"), Env.Init())) return false;
	auto* Launcher{ MakeWaterLauncher(Env) };
	const double Drop{ Env.World->GetGravityZ() * 0.125 };
	auto* Wall{ Env.SpawnBlockingBox(FVector{ 510.0, 0.0, Drop }, FVector{ 10.0, 40.0, 40.0 }) };
	int32 Hits{};
	Launcher->OnProjectileImpactNative.AddLambda([&](const FProjectileImpactEvent& Event)
	{
		++Hits;
		TestTrue(TEXT("Water identity"), Event.ImpactType == EProjectileImpactType::WaterPulse && Event.Beam.IsValid());
		TestTrue(TEXT("No flying entity"), !Event.Handle.IsValid() && Event.bAuthoritative);
		TestTrue(TEXT("Original aim reaches wall below the sight line"), Event.Hit.GetActor() == Wall);
		TestTrue(TEXT("Analytic drop at half a second"), FMath::IsNearlyEqual(Event.Hit.ImpactPoint.Z, Drop, 0.25));
		TestTrue(TEXT("Velocity and arc distance"), Event.ImpactVelocity.Z < 0.0 && Event.DistanceTraveled > 500.f);
		TestEqual(TEXT("Blueprint pressure"), FProjectileImpactEventBP::FromNative(Event).WaterPressure, 1.f);
	});
	auto* Stream{ Cast<AProjectileWaterStream>(Launcher->StartBeam()) };
	if (!TestNotNull(TEXT("Started water"), Stream)) return false;
	TestTrue(TEXT("Held start is idempotent"), Launcher->StartBeam() == Stream);
	Env.Tick(0.2f);
	const auto Path{ Stream->GetWaterPath() };
	TestTrue(TEXT("Continuous path between pulses"), Path.Points.Num() >= 5 && Path.Points.Num() <= 24);
	TestTrue(TEXT("No instant extension to target"), Stream->GetBeamSegment().End.Equals(
		FVector{ 200.0, 0.0, Env.World->GetGravityZ() * 0.02 }, 0.25));

	Launcher->SetWorldRotation(FRotator{ 0.0, 90.0, 0.0 });
	Env.Tick(0.15f);
	TestTrue(TEXT("Turning keeps the leading water on its original trajectory"),
		FMath::IsNearlyEqual(Stream->GetBeamSegment().End.X, 350.0, 0.1));
	Launcher->StopBeam();
	TestFalse(TEXT("Release closes the nozzle"), Stream->IsEmitting());
	TestFalse(TEXT("No payment accepted after release"), Stream->FirePulse(FVector::ZeroVector, FVector::ForwardVector, {}));
	Env.Tick(0.1f);
	TestEqual(TEXT("No early impact"), Hits, 0);
	Env.Tick(0.1f);
	TestEqual(TEXT("Paid water arrives after release"), Hits, 1);
	TestTrue(TEXT("Splash replicated in path"), Stream->GetWaterPath().bHasSplash);
	for (int32 Tick{}; Tick < 12; ++Tick) Env.Tick(0.1f);
	TestEqual(TEXT("Extra visual samples apply no gameplay effects"), Hits, 1);
	TestFalse(TEXT("Tail and splash retired"), IsValid(Stream));
	TestEqual(TEXT("No Mass contexts"), Env.Subsystem->GetActiveContextCount(), 0u);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FProjectileWaterPressureTest, "GameplayMassProjectile.Water.PressureDragAndRange",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FProjectileWaterPressureTest::RunTest(const FString& Parameters)
{
	using namespace UE::MassProjectile::Tests;
	FScopedTestWorld Env;
	if (!TestTrue(TEXT("Water world"), Env.Init())) return false;
	auto* Launcher{ MakeWaterLauncher(Env) };
	auto* Ballistics{ NewObject<UProjectileBallisticsTrait>(Launcher->DefaultConfig) };
	Ballistics->BallisticsConfig.GravityScale = 0.f;
	Launcher->DefaultConfig->GetMutableConfig().AddTrait(*Ballistics);
	Launcher->BeamPulseInterval = 0.25f;
	Env.SpawnBlockingBox(FVector{ 310.0, 0.0, 0.0 }, FVector{ 10.0 });
	TArray<float> Speeds;
	Launcher->OnProjectileImpactNative.AddLambda([&](const FProjectileImpactEvent& Event)
	{
		Speeds.Add(static_cast<float>(Event.ImpactVelocity.X));
		TestEqual(TEXT("Emission pressure retained"), Event.WaterPressure, Speeds.Num() == 1 ? 1.f : 0.25f);
	});
	auto* Stream{ Cast<AProjectileWaterStream>(Launcher->StartBeam()) };
	if (!TestNotNull(TEXT("Started water"), Stream)) return false;
	TestFalse(TEXT("Reject out-of-range pressure"), Stream->SetWaterPressure(1.1f));
	TestTrue(TEXT("Quarter pressure"), Stream->SetWaterPressure(0.25f));
	Env.Tick(0.25f);
	TestTrue(TEXT("Closing valve"), Stream->SetWaterPressure(0.f));
	Env.Tick(0.1f);
	TestTrue(TEXT("First pulse keeps full speed"), Speeds.Num() == 1 && Speeds[0] == 1000.f);
	Env.Tick(0.4f);
	TestEqual(TEXT("Slow pulse still in flight"), Speeds.Num(), 1);
	Env.Tick(0.15f);
	TestTrue(TEXT("Quarter pressure gives half speed"), Speeds.Num() == 2 && Speeds[1] == 500.f);

	FProjectileCoreConfigSharedFragment Short;
	Short.InitialSpeed = 1000.f;
	Short.MaxRange = 240.f;
	Launcher->DefaultConfig = MakeConfigAsset(TEXT("ShortWater"), Short);
	auto* Drag{ NewObject<UProjectileBallisticsTrait>(Launcher->DefaultConfig) };
	Drag->BallisticsConfig.GravityScale = 0.f;
	Drag->BallisticsConfig.DragCoefficient = 0.002f;
	Launcher->DefaultConfig->GetMutableConfig().AddTrait(*Drag);
	auto* Next{ Cast<AProjectileWaterStream>(Launcher->StartBeam()) };
	if (!TestNotNull(TEXT("Restart during drain"), Next)) return false;
	Env.Tick(0.25f);
	TestTrue(TEXT("Quadratic drag shortens travel"), FMath::IsNearlyEqual(Next->GetBeamSegment().End.X, 202.73, 0.5));
	Env.Tick(0.1f);
	TestTrue(TEXT("Capped at arc range"), Next->GetBeamSegment().End.X <= 240.01);
	Launcher->StopBeam();
	Env.Tick(0.5f);
	TestEqual(TEXT("No hits past maximum range"), Speeds.Num(), 2);
	TestFalse(TEXT("Out-of-range samples retire"), IsValid(Next));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FProjectileWaterRenderTest, "GameplayMassProjectile.Water.VisibleArc",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter | EAutomationTestFlags::NonNullRHI)

bool FProjectileWaterRenderTest::RunTest(const FString& Parameters)
{
	using namespace UE::MassProjectile::Tests;
	FScopedTestWorld Env;
	if (!TestTrue(TEXT("Water world"), Env.Init())) return false;
	auto* Launcher{ MakeWaterLauncher(Env) };
	Env.SpawnBlockingBox(FVector{ 410.0, 0.0, -80.0 }, FVector{ 10.0, 50.0, 80.0 });
	auto* Capture{ NewObject<USceneCaptureComponent2D>(Launcher->GetOwner()) };
	auto* Image{ NewObject<UTextureRenderTarget2D>(Capture) };
	Image->RenderTargetFormat = RTF_RGBA8;
	Image->InitAutoFormat(256, 160);
	Capture->TextureTarget = Image;
	Capture->CaptureSource = SCS_SceneColorHDR;
	Capture->bCaptureEveryFrame = false;
	Capture->bCaptureOnMovement = false;
	Capture->SetWorldLocationAndRotation(FVector{ 200.0, -250.0, 0.0 }, FRotator{ 0.0, 90.0, 0.0 });
	Capture->RegisterComponent();
	const auto BluePixels{ [&](int32 StartRow)
	{
		Env.World->SendAllEndOfFrameUpdates();
		Capture->CaptureScene();
		TArray<FColor> Pixels;
		if (!UKismetRenderingLibrary::ReadRenderTarget(Capture, Image, Pixels)) return -1;
		int32 Count{};
		for (int32 Index{ 256 * StartRow }; Index < Pixels.Num(); ++Index)
		{
			if (Pixels[Index].B > Pixels[Index].R + 12) ++Count;
		}
		return Count;
	} };
	auto* Stream{ Cast<AProjectileWaterStream>(Launcher->StartBeam()) };
	if (!TestNotNull(TEXT("Started water"), Stream)) return false;
	for (int32 Tick{}; Tick < 10; ++Tick) Env.Tick(0.05f);
	TestTrue(TEXT("Contact drives splash"), Stream->GetWaterPath().bHasSplash);
	TestTrue(TEXT("Blue stream draws across the scene"), BluePixels(0) > 180);
	TestTrue(TEXT("The rendered jet falls below the original direction"), BluePixels(100) > 50);
	Launcher->StopBeam();
	for (int32 Tick{}; Tick < 12; ++Tick) Env.Tick(0.05f);
	TestEqual(TEXT("No residual water after drainage"), BluePixels(0), 0);
	return true;
}

#endif
