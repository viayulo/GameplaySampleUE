#include "Misc/AutomationTest.h"

#if WITH_AUTOMATION_TESTS

#include "Components/BoxComponent.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "CoreTypes.h"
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
#include "ProjectileBeam.h"
#include "ProjectileFragments.h"
#include "ProjectileLauncherComponent.h"
#include "ProjectileSpray.h"
#include "ProjectileTypes.h"
#include "ProjectileWorldSubsystem.h"
#include "StructUtils/InstancedStruct.h"
#include "Templates/Casts.h"
#include "Tests/ProjectileTestCommon.h"
#include "UObject/UObjectGlobals.h"

namespace UE::MassProjectile::Tests
{
	[[nodiscard]] static UProjectileLauncherComponent* MakeSprayLauncher(FScopedTestWorld& Env)
	{
		auto* Shooter{ Env.SpawnBlockingBox(FVector::ZeroVector, FVector{ 12.0 }) };
		auto* Launcher{ NewObject<UProjectileLauncherComponent>(Shooter) };
		Launcher->SetupAttachment(Shooter->GetRootComponent());
		Launcher->RegisterComponent();
		FProjectileCoreConfigSharedFragment Settings;
		Settings.MaxRange = 600.f;
		Launcher->DefaultConfig = MakeConfigAsset(TEXT("Spray"), Settings);
		Launcher->BeamClass = AProjectileSpray::StaticClass();
		return Launcher;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FProjectileSprayCoverageTest, "GameplayMassProjectile.Spray.CoverageAndCover",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FProjectileSprayCoverageTest::RunTest(const FString& Parameters)
{
	using namespace UE::MassProjectile::Tests;
	FScopedTestWorld Env;
	if (!TestTrue(TEXT("Spray world"), Env.Init())) return false;
	auto* Launcher{ MakeSprayLauncher(Env) };
	auto* Cover{ Env.SpawnBlockingBox(FVector{ 210.0, 0.0, 0.0 }, FVector{ 10.0, 12.0, 50.0 }) };
	auto* Left{ Env.SpawnBlockingBox(FVector{ 450.0, -110.0, 0.0 }, FVector{ 10.0 }) };
	auto* Right{ Env.SpawnBlockingBox(FVector{ 450.0, 110.0, 0.0 }, FVector{ 10.0 }) };
	auto* Hidden{ Env.SpawnBlockingBox(FVector{ 400.0, 0.0, 0.0 }, FVector{ 10.0 }) };
	auto* Wide{ Env.SpawnBlockingBox(FVector{ 280.0, 180.0, 0.0 }, FVector{ 10.0 }) };
	auto* High{ Env.SpawnBlockingBox(FVector{ 300.0, 0.0, 175.0 }, FVector{ 10.0 }) };
	auto* Far{ Env.SpawnBlockingBox(FVector{ 675.0, 100.0, 80.0 }, FVector{ 10.0 }) };
	auto* Behind{ Env.SpawnBlockingBox(FVector{ -320.0, 0.0, 0.0 }, FVector{ 10.0 }) };

	TArray<AActor*> Targets;
	int32 Batches{};
	Env.Subsystem->OnProjectileImpactsBatch.AddLambda([&](TConstArrayView<FProjectileImpactEvent> Events)
	{
		++Batches;
		TestEqual(TEXT("One batch for every committed spray pulse with contacts"), Events.Num(), Targets.Num());
	});
	Launcher->OnProjectileImpactNative.AddLambda([&](const FProjectileImpactEvent& Event)
	{
		TestTrue(TEXT("Authoritative spray identity"), Event.ImpactType == EProjectileImpactType::SprayPulse
			&& Event.bAuthoritative && Event.Beam.IsValid() && !Event.Handle.IsValid());
		TestTrue(TEXT("No duplicate actor"), !Targets.Contains(Event.Hit.GetActor()));
		Targets.Add(Event.Hit.GetActor());
	});

	auto* Spray{ Cast<AProjectileSpray>(Launcher->StartBeam()) };
	if (!TestNotNull(TEXT("Start spray"), Spray)) return false;
	TestTrue(TEXT("Holding reuses the spray"), Launcher->StartBeam() == Spray);
	TestEqual(TEXT("One batch"), Batches, 1);
	TestTrue(TEXT("Both sides remain open"), Targets.Contains(Left) && Targets.Contains(Right) && Targets.Contains(Cover));
	TestTrue(TEXT("Cover, angle, range and ignored owner"), Targets.Num() == 3 && !Targets.Contains(Hidden)
		&& !Targets.Contains(Wide) && !Targets.Contains(High) && !Targets.Contains(Far) && !Targets.Contains(Behind));
	TestEqual(TEXT("Core range cap"), Spray->GetSprayCone().Range, 600.f);
	const auto Tips{ Spray->GetSprayTips() };
	TestTrue(TEXT("Center is clipped but rim reaches full range"), Tips.Num() == 19
		&& FMath::IsNearlyEqual(Tips[0].X, 200.0, 3.0) && Tips.Last().X > 599.0);
	Targets.Reset();
	Launcher->SetWorldRotation(FRotator{ 0.0, 180.0, 0.0 });
	Env.Tick(0.06f);
	TestTrue(TEXT("Cosmetic aim tracks between payments"), Spray->GetSprayCone().Direction.X < -0.99 && Targets.IsEmpty());
	Env.Tick(0.05f);
	TestTrue(TEXT("Next pulse uses new pose"), Targets.Num() == 1 && Targets[0] == Behind);
	Launcher->StopBeam();
	Env.Tick(0.25f);
	TestFalse(TEXT("No residual spray after release"), IsValid(Spray));
	TestEqual(TEXT("No unpaid contacts"), Batches, 2);
	TestEqual(TEXT("No Mass contexts"), Env.Subsystem->GetActiveContextCount(), 0u);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FProjectileSprayIntervalTest, "GameplayMassProjectile.Spray.FalloffAndTargetInterval",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FProjectileSprayIntervalTest::RunTest(const FString& Parameters)
{
	using namespace UE::MassProjectile::Tests;
	FScopedTestWorld Env;
	if (!TestTrue(TEXT("Externally paced spray world"), Env.Init())) return false;
	auto* Launcher{ MakeSprayLauncher(Env) };
	auto* Near{ Env.SpawnBlockingBox(FVector{ 210.0, 0.0, 0.0 }, FVector{ 10.0 }) };
	CastChecked<UBoxComponent>(Near->GetRootComponent())->SetCollisionResponseToChannel(ECC_Visibility, ECR_Overlap);
	auto* Extra{ NewObject<UBoxComponent>(Near) };
	Extra->InitBoxExtent(FVector{ 8.0 });
	Extra->SetWorldLocation(FVector{ 240.0, 25.0, 0.0 });
	Extra->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	Extra->SetCollisionResponseToAllChannels(ECR_Overlap);
	Extra->RegisterComponent();
	auto* Far{ Env.SpawnBlockingBox(FVector{ 410.0, 0.0, 0.0 }, FVector{ 10.0 }) };
	FProjectileLaunchRequest Request;
	Request.Config = Launcher->DefaultConfig;
	Request.Instigator = Launcher->GetOwner();
	Request.ActorsToIgnore.Add(Launcher->GetOwner());
	Request.Launcher = Launcher;
	auto* Spray{ Cast<AProjectileSpray>(AProjectileBeam::Create(Request, AProjectileSpray::StaticClass(), 0.f,
		FProjectileBeamAim::CreateLambda([](FVector& Origin, FVector& Direction)
		{
			Origin = FVector::ZeroVector;
			Direction = FVector::ForwardVector;
			return true;
		}))) };
	if (!TestNotNull(TEXT("Create paid spray"), Spray)) return false;
	Spray->SprayRange = 500.f;
	Spray->HalfAngleDeg = 12.f;
	Spray->EndStrength = 0.25f;
	Spray->TargetInterval = 0.2f;
	TArray<AActor*> Targets;
	Launcher->OnProjectileImpactNative.AddLambda([&](const FProjectileImpactEvent& Event)
	{
		Targets.Add(Event.Hit.GetActor());
		const auto BP{ FProjectileImpactEventBP::FromNative(Event) };
		if (Event.Hit.GetActor() == Near)
		{
			TestEqual(TEXT("Near contact distance"), BP.DistanceTraveled, 200.f, 0.01f);
			TestEqual(TEXT("Near falloff"), BP.SprayStrength, 0.7f);
		}
		if (Event.Hit.GetActor() == Far)
		{
			TestEqual(TEXT("Far contact distance"), BP.DistanceTraveled, 400.f, 0.01f);
			TestEqual(TEXT("Far falloff"), BP.SprayStrength, 0.4f);
		}
	});
	const auto Pay = [&]()
	{
		Targets.Reset();
		TestTrue(TEXT("Pulse committed"), Spray->FirePulse(FVector::ZeroVector, FVector::ForwardVector, {}));
	};
	Pay();
	TestTrue(TEXT("Overlapping ally, multiple components and target behind"), Targets.Num() == 2 && Targets.Contains(Near) && Targets.Contains(Far));
	Env.Tick(0.1f);
	TestEqual(TEXT("No unpaid damage"), Targets.Num(), 2);
	auto* NewTarget{ Env.SpawnBlockingBox(FVector{ 360.0, -60.0, 0.0 }, FVector{ 8.0 }) };
	Env.SpawnBlockingBox(FVector{ 360.0, -100.0, 0.0 }, FVector{ 8.0 });
	Pay();
	TestTrue(TEXT("New actor eligible during other actors' cooldowns"), Targets.Num() == 1 && Targets[0] == NewTarget);
	Env.Tick(0.1f);
	Pay();
	TestTrue(TEXT("Individual cooldowns expire independently"), Targets.Num() == 2 && Targets.Contains(Near) && Targets.Contains(Far));
	Spray->StopBeam();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FProjectileSprayRenderTest, "GameplayMassProjectile.Spray.VisibleCone",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter | EAutomationTestFlags::NonNullRHI)

bool FProjectileSprayRenderTest::RunTest(const FString& Parameters)
{
	using namespace UE::MassProjectile::Tests;
	FScopedTestWorld Env;
	if (!TestTrue(TEXT("Spray capture world"), Env.Init())) return false;
	auto* Launcher{ MakeSprayLauncher(Env) };
	auto* Capture{ NewObject<USceneCaptureComponent2D>(Launcher->GetOwner()) };
	auto* Image{ NewObject<UTextureRenderTarget2D>(Capture) };
	Image->RenderTargetFormat = RTF_RGBA8;
	Image->InitAutoFormat(256, 192);
	Capture->TextureTarget = Image;
	Capture->CaptureSource = SCS_SceneColorHDR;
	Capture->bCaptureEveryFrame = false;
	Capture->bCaptureOnMovement = false;
	Capture->SetWorldLocationAndRotation(FVector{ 300.0, -420.0, 0.0 }, FRotator{ 0.0, 90.0, 0.0 });
	Capture->RegisterComponent();
	const auto CountPlume = [&](int32& Above, int32& Below)
	{
		Env.World->SendAllEndOfFrameUpdates();
		Capture->CaptureScene();
		TArray<FColor> Pixels;
		Above = Below = 0;
		if (!UKismetRenderingLibrary::ReadRenderTarget(Capture, Image, Pixels)) return -1;
		int32 Total{};
		for (int32 Index{}; Index < Pixels.Num(); ++Index)
		{
			if (Pixels[Index].R <= Pixels[Index].B + 12) continue;
			if (Index / 256 < 75) ++Above;
			if (Index / 256 > 117) ++Below;
			++Total;
		}
		return Total;
	};
	if (!TestNotNull(TEXT("Visible spray started"), Launcher->StartBeam())) return false;
	Env.Tick(0.15f);
	int32 Above{}, Below{};
	TestTrue(TEXT("Warm plume"), CountPlume(Above, Below) > 350);
	TestTrue(TEXT("Spray expands above and below its axis"), Above > 55 && Below > 55);
	Launcher->StopBeam();
	Env.Tick(0.1f);
	TestEqual(TEXT("Plume removed"), CountPlume(Above, Below), 0);
	return true;
}

#endif
