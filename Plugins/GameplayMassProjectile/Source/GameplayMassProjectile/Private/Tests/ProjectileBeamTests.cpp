#include "Misc/AutomationTest.h"

#if WITH_AUTOMATION_TESTS

#include "Components/SceneCaptureComponent2D.h"
#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Engine/EngineTypes.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Kismet/KismetRenderingLibrary.h"
#include "Math/Color.h"
#include "Math/Rotator.h"
#include "Math/Vector.h"
#include "ProjectileBeam.h"
#include "ProjectileFragments.h"
#include "ProjectileLauncherComponent.h"
#include "ProjectileTypes.h"
#include "ProjectileWorldSubsystem.h"
#include "StructUtils/InstancedStruct.h"
#include "Tests/ProjectileTestCommon.h"
#include "UObject/UObjectGlobals.h"

namespace UE::MassProjectile::Tests
{
	[[nodiscard]] static UProjectileLauncherComponent* MakeBeamLauncher(FScopedTestWorld& Env, float Radius = 0.f)
	{
		auto* Shooter{ Env.SpawnBlockingBox(FVector::ZeroVector, FVector{ 20.0 }) };
		auto* Launcher{ NewObject<UProjectileLauncherComponent>(Shooter) };
		Launcher->SetupAttachment(Shooter->GetRootComponent());
		Launcher->RegisterComponent();
		FProjectileCoreConfigSharedFragment Core;
		Core.MaxRange = 1000.f;
		Core.MaxLifetime = 0.05f;
		Core.TraceRadius = Radius;
		Launcher->DefaultConfig = MakeConfigAsset(TEXT("BeamTest"), Core);
		Launcher->BeamPulseInterval = 0.1f;
		return Launcher;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FProjectileBeamFollowTest, "GameplayMassProjectile.Beam.FollowAndPulse",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FProjectileBeamFollowTest::RunTest(const FString& Parameters)
{
	using namespace UE::MassProjectile::Tests;
	FScopedTestWorld Env;
	if (!TestTrue(TEXT("Beam world"), Env.Init())) return false;
	auto* Launcher{ MakeBeamLauncher(Env) };
	auto* Front{ Env.SpawnBlockingBox(FVector{ 300.0, 0.0, 0.0 }, FVector{ 30.0 }) };
	auto* Back{ Env.SpawnBlockingBox(FVector{ 700.0, 0.0, 0.0 }, FVector{ 30.0 }) };
	auto* Rear{ Env.SpawnBlockingBox(FVector{ 900.0, 0.0, 0.0 }, FVector{ 30.0 }) };
	TArray<AActor*> Hits;
	int32 Batches{};
	const auto BatchHandle{ Env.Subsystem->OnProjectileImpactsBatch.AddLambda([&](TConstArrayView<FProjectileImpactEvent> Events)
	{
		++Batches;
		TestEqual(TEXT("One pulse per batch"), Events.Num(), 1);
	}) };
	Launcher->OnProjectileImpactNative.AddLambda([&](const FProjectileImpactEvent& Event)
	{
		TestTrue(TEXT("Distinct contact"), Event.ImpactType == EProjectileImpactType::BeamPulse && !Event.Handle.IsValid());
		TestTrue(TEXT("Beam identity in BP"), FProjectileImpactEventBP::FromNative(Event).Beam.IsValid());
		TestTrue(TEXT("Server contact"), Event.bAuthoritative && !Event.bPredicted);
		TestTrue(TEXT("Payload retained"), Event.CustomPayload && Event.CustomPayload->GetPtr<FProjectileImpactEventBP>());
		Hits.Add(Event.Hit.GetActor());
		if (Hits.Num() == 3) Back->Destroy();
	});

	auto* Beam{ Launcher->StartBeamWithPayload(FInstancedStruct::Make<FProjectileImpactEventBP>()) };
	if (!TestNotNull(TEXT("Started beam"), Beam)) return false;
	TestTrue(TEXT("Repeated start is idempotent"), Launcher->StartBeam() == Beam);
	TestTrue(TEXT("Immediate nearest hit, owner ignored"), Hits.Num() == 1 && Hits[0] == Front);
	TestTrue(TEXT("Endpoint is on surface"), Beam->GetBeamSegment().End.Equals(FVector{ 270.0, 0.0, 0.0 }, 0.1));
	Front->SetActorLocation(FVector{ 300.0, 300.0, 0.0 });
	Env.Tick(0.05f);
	TestEqual(TEXT("No tick-rate damage"), Hits.Num(), 1);
	TestTrue(TEXT("Follows changing blockers between pulses"), Beam->GetBeamSegment().End.Equals(FVector{ 670.0, 0.0, 0.0 }, 0.1));
	Env.Tick(0.05f);
	TestTrue(TEXT("Second pulse reaches rear target"), Hits.Num() == 2 && Hits.Last() == Back);

	Launcher->SetWorldLocationAndRotation(FVector{ 5.0, 20.0, 0.0 }, FRotator{ 0.0, 90.0, 0.0 });
	Env.Tick(0.2f);
	const auto Miss{ Beam->GetBeamSegment() };
	TestTrue(TEXT("Tracks muzzle and clips a miss to range"), !Miss.bBlockingHit
		&& Miss.Start.Equals(FVector{ 5.0, 20.0, 0.0 }, 0.1) && Miss.End.Equals(FVector{ 5.0, 1020.0, 0.0 }, 0.1));
	Launcher->SetWorldRotation(FRotator::ZeroRotator);
	Env.Tick(0.025f);
	TestEqual(TEXT("Missed pulses are never banked"), Hits.Num(), 2);
	Env.Tick(0.175f);
	TestEqual(TEXT("Catch up at fixed cadence"), Hits.Num(), 4);
	TestTrue(TEXT("A destroyed blocker exposes the next target during catch-up"), Hits.Num() == 4 && Hits.Last() == Rear);
	TestEqual(TEXT("World received each launcher hit"), Batches, Hits.Num());
	TestEqual(TEXT("No flight contexts allocated"), Env.Subsystem->GetActiveContextCount(), 0u);
	Launcher->StopBeam();
	Launcher->StopBeam();
	Env.Tick(0.2f);
	TestFalse(TEXT("Stopped actor destroyed"), IsValid(Beam));
	TestEqual(TEXT("Release stops all pulses"), Hits.Num(), 4);
	Env.Subsystem->OnProjectileImpactsBatch.Remove(BatchHandle);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FProjectileBeamControlTest, "GameplayMassProjectile.Beam.AuthoritySweepAndStop",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FProjectileBeamControlTest::RunTest(const FString& Parameters)
{
	using namespace UE::MassProjectile::Tests;
	FScopedTestWorld Env;
	if (!TestTrue(TEXT("Beam world"), Env.Init(NM_Client))) return false;
	auto* Launcher{ MakeBeamLauncher(Env, 8.f) };
	TestNull(TEXT("No client-authoritative beams"), Launcher->StartBeam());
	Env.Subsystem->ClearNetModeOverrideForTests();
	const auto Config{ Launcher->DefaultConfig };
	Launcher->DefaultConfig = nullptr;
	TestNull(TEXT("A beam requires projectile collision settings"), Launcher->StartBeam());
	Launcher->DefaultConfig = Config;
	Launcher->BeamPulseInterval = 0.f;
	TestNull(TEXT("Reject a zero automatic interval"), Launcher->StartBeam());
	Launcher->BeamPulseInterval = 0.1f;
	Env.SpawnBlockingBox(FVector{ 300.0, 15.0, 0.0 }, FVector{ 10.0 });
	int32 Count{};
	Launcher->OnProjectileImpactNative.AddLambda([&](const FProjectileImpactEvent&)
	{
		if (++Count == 2) Launcher->StopBeam();
	});
	auto* Beam{ Launcher->StartBeam() };
	if (!TestNotNull(TEXT("Started sphere sweep"), Beam)) return false;
	TestTrue(TEXT("Radius reaches target off axis"), Beam->GetBeamSegment().bBlockingHit);
	Env.Tick(0.35f);
	TestEqual(TEXT("Stop during first catch-up pulse interrupts remaining work"), Count, 2);
	TestFalse(TEXT("Callback destroyed beam"), IsValid(Beam));
	auto* Next{ Launcher->StartBeam() };
	if (!TestNotNull(TEXT("Restart"), Next)) return false;
	Launcher->GetOwner()->Destroy();
	Env.Tick(0.2f);
	TestFalse(TEXT("No orphan after owner destruction"), IsValid(Next));
	TestEqual(TEXT("No orphan hits"), Count, 3);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FProjectileBeamRenderTest, "GameplayMassProjectile.Beam.VisibleSegment",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter | EAutomationTestFlags::NonNullRHI)

bool FProjectileBeamRenderTest::RunTest(const FString& Parameters)
{
	using namespace UE::MassProjectile::Tests;
	FScopedTestWorld Env;
	if (!TestTrue(TEXT("Beam world"), Env.Init())) return false;
	auto* Launcher{ MakeBeamLauncher(Env) };
	Env.SpawnBlockingBox(FVector{ 410.0, 0.0, 0.0 }, FVector{ 10.0 });
	auto* Capture{ NewObject<USceneCaptureComponent2D>(Launcher->GetOwner()) };
	auto* Image{ NewObject<UTextureRenderTarget2D>(Capture) };
	Image->RenderTargetFormat = RTF_RGBA8;
	Image->InitAutoFormat(256, 64);
	Capture->TextureTarget = Image;
	Capture->CaptureSource = SCS_SceneColorHDR;
	Capture->bCaptureEveryFrame = false;
	Capture->bCaptureOnMovement = false;
	Capture->SetWorldLocationAndRotation(FVector{ 200.0, -250.0, 0.0 }, FRotator{ 0.0, 90.0, 0.0 });
	Capture->RegisterComponent();
	const auto RedPixels{ [&]()
	{
		Env.World->SendAllEndOfFrameUpdates();
		Capture->CaptureScene();
		TArray<FColor> Pixels;
		if (!UKismetRenderingLibrary::ReadRenderTarget(Capture, Image, Pixels)) return -1;
		int32 Count{};
		for (const FColor& Pixel : Pixels)
		{
			if (Pixel.R > Pixel.G + 12 && Pixel.R > Pixel.B + 12) ++Count;
		}
		return Count;
	} };
	if (!TestNotNull(TEXT("Visible beam"), Launcher->StartBeam())) return false;
	TestTrue(TEXT("Default beam draws a red segment in the scene"), RedPixels() > 100);
	Launcher->StopBeam();
	TestEqual(TEXT("The scene clears when released"), RedPixels(), 0);
	return true;
}

#endif
