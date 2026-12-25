#include "Misc/AutomationTest.h"

#if WITH_AUTOMATION_TESTS

#include "Components/BoxComponent.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Containers/Array.h"
#include "CoreTypes.h"
#include "Engine/EngineBaseTypes.h"
#include "Engine/EngineTypes.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Kismet/KismetRenderingLibrary.h"
#include "Mass/EntityHandle.h"
#include "MassEntityConfigAsset.h"
#include "Math/Color.h"
#include "Math/Rotator.h"
#include "Math/UnrealMathUtility.h"
#include "Math/Vector.h"
#include "ProjectileAreaEffect.h"
#include "ProjectileAreaEffectTrait.h"
#include "ProjectileDetonationTrait.h"
#include "ProjectileFragments.h"
#include "ProjectileLauncherComponent.h"
#include "ProjectileTypes.h"
#include "ProjectileWorldSubsystem.h"
#include "Tests/ProjectileTestCommon.h"
#include "UObject/UObjectGlobals.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FProjectileAreaImpactTest, "GameplayMassProjectile.Area.ImpactAndDetonation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FProjectileAreaImpactTest::RunTest(const FString& Parameters)
{
	using namespace UE::MassProjectile::Tests;
	FScopedTestWorld Env;
	if (!TestTrue(TEXT("Area world"), Env.Init())) return false;
	auto* Config{ MakeConfigAsset(TEXT("FirePool"), {}) };
	auto* Trait{ NewObject<UProjectileAreaEffectTrait>(Config) };
	auto& Settings{ Trait->AreaConfig.Settings };
	Settings.ActivationDelay = 0.2f;
	Settings.Duration = 1.f;
	Settings.PulseInterval = 0.25f;
	Settings.EdgeStrength = 0.f;
	Config->GetMutableConfig().AddTrait(*Trait);
	Config->GetMutableConfig().AddTrait(*NewObject<UProjectileDetonationTrait>(Config));
	Env.SpawnBlockingBox(FVector{ 410.0, 0.0, 0.0 }, FVector{ 10.0, 300.0, 100.0 });
	auto* Hidden{ Env.SpawnBlockingBox(FVector{ 500.0, 0.0, 0.0 }, FVector{ 10.0 }) };
	auto* Visitor{ Env.SpawnBlockingBox(FVector{ 0.0, 500.0, 0.0 }, FVector{ 10.0 }) };
	auto* Second{ NewObject<UBoxComponent>(Visitor) };
	Second->SetBoxExtent(FVector{ 5.0 });
	Second->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	Second->SetCollisionResponseToAllChannels(ECR_Block);
	Second->SetupAttachment(Visitor->GetRootComponent());
	Second->RegisterComponent();
	int32 Created{}, Pulses{}, Hits{};
	AProjectileAreaEffect* Zone{};
	Env.Subsystem->OnProjectileAreaCreated.AddLambda([&](AProjectileAreaEffect& CreatedArea, FMassEntityHandle Entity)
	{
		++Created;
		Zone = &CreatedArea;
		TestTrue(TEXT("Source entity available at creation"), Entity.IsSet());
		Zone->OnAreaScan.AddLambda([&](const TArray<FProjectileAreaContact>& Contacts, bool bPulse)
		{
			if (bPulse) ++Pulses;
			for (const auto& Target : Contacts)
			{
				TestTrue(TEXT("Wall blocks the zone"), Target.Hit.GetActor() != Hidden);
				if (bPulse && Target.Hit.GetActor() == Visitor)
				{
					++Hits;
					TestEqual(TEXT("Strength at half radius"), Target.Strength, 0.5f, 0.01f);
				}
			}
		});
	});
	FProjectileLaunchRequest Request;
	Request.Config = Config;
	Request.Direction = FVector::ForwardVector;
	const auto Shot{ Env.Subsystem->LaunchProjectile(Request) };
	if (!TestTrue(TEXT("Launched projectile"), Shot.IsValid())) return false;
	for (int32 Frame{}; !Zone && Frame < 30; ++Frame) Env.Tick();
	if (!TestNotNull(TEXT("Impact spawned persistent area"), Zone)) return false;
	TestEqual(TEXT("Impact plus detonation creates one area"), Created, 1);
	Env.Tick(0.1f);
	TestTrue(TEXT("Activation delay"), !Zone->IsAreaActive() && Pulses == 0);
	TestEqual(TEXT("Flight context released"), Env.Subsystem->GetActiveContextCount(), 0u);
	Env.Tick(0.12f);
	TestTrue(TEXT("Area stays after projectile removal"), Zone->IsAreaActive() && Pulses == 1);
	Visitor->SetActorLocation(Zone->GetActorLocation() + FVector{ 0.0, 135.0, 0.0 });
	Env.Tick(0.25f);
	TestEqual(TEXT("Late arrival with two components gets one hit"), Hits, 1);
	Visitor->SetActorLocation(FVector{ 0.0, 500.0, 0.0 });
	Env.Tick(0.25f);
	TestEqual(TEXT("No hit after leaving"), Hits, 1);
	Visitor->SetActorLocation(Zone->GetActorLocation() + FVector{ 0.0, -135.0, 0.0 });
	Env.Tick(0.25f);
	TestEqual(TEXT("Re-entry"), Hits, 2);
	Env.Tick(0.26f);
	TestEqual(TEXT("No pulse on expiry"), Pulses, 4);
	TestFalse(TEXT("Zone retired"), IsValid(Zone));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FProjectileAreaRemoteTest, "GameplayMassProjectile.Area.RemoteDetonation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FProjectileAreaRemoteTest::RunTest(const FString& Parameters)
{
	using namespace UE::MassProjectile::Tests;
	FScopedTestWorld Env;
	if (!TestTrue(TEXT("Remote area world"), Env.Init())) return false;
	FProjectileLaunchRequest Request;
	Request.Config = MakeConfigAsset(TEXT("RemoteGas"), {});
	auto* Trait{ NewObject<UProjectileAreaEffectTrait>(Request.Config) };
	Trait->AreaConfig.bOnTerminalImpact = false;
	Trait->AreaConfig.Settings.Shape = EProjectileAreaShape::Sphere;
	Trait->AreaConfig.Settings.EndScale = 0.f;
	Trait->AreaConfig.Settings.Duration = 1.f;
	Request.Config->GetMutableConfig().AddTrait(*Trait);
	Request.Config->GetMutableConfig().AddTrait(*NewObject<UProjectileDetonationTrait>(Request.Config));
	AProjectileAreaEffect* Zone{};
	Env.Subsystem->OnProjectileAreaCreated.AddLambda([&](AProjectileAreaEffect& Area, FMassEntityHandle) { Zone = &Area; });
	const auto Shot{ Env.Subsystem->LaunchProjectile(Request) };
	if (!TestTrue(TEXT("Gas canister launched"), Shot.IsValid())) return false;
	Env.Tick(0.05f);
	TestNull(TEXT("No area before remote trigger"), Zone);
	Env.Subsystem->TriggerDetonation(Shot);
	Env.Tick(0.05f);
	if (!TestNotNull(TEXT("Detonation in empty space spawns a zone"), Zone)) return false;
	TestTrue(TEXT("Zone placed along flight"), Zone->GetActorLocation().X > 0.0);
	Env.Tick(0.2f);
	TestTrue(TEXT("Shrinking cloud"), FMath::IsNearlyEqual(Zone->GetAreaExtent().X, 200.0, 0.1));
	Zone->StopArea();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FProjectileAreaShapesTest, "GameplayMassProjectile.Area.ShapesAndAuthority",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FProjectileAreaShapesTest::RunTest(const FString& Parameters)
{
	using namespace UE::MassProjectile::Tests;
	FScopedTestWorld Env;
	if (!TestTrue(TEXT("Shape world"), Env.Init())) return false;
	auto* Owner{ Env.SpawnBlockingBox(FVector::ZeroVector, FVector{ 5.0 }) };
	auto* Launcher{ NewObject<UProjectileLauncherComponent>(Owner) };
	Launcher->SetupAttachment(Owner->GetRootComponent());
	Launcher->RegisterComponent();
	Launcher->DefaultConfig = MakeConfigAsset(TEXT("ManualArea"), {});
	auto* Trait{ NewObject<UProjectileAreaEffectTrait>(Launcher->DefaultConfig) };
	Launcher->DefaultConfig->GetMutableConfig().AddTrait(*Trait);
	auto& Settings{ Trait->AreaConfig.Settings };
	Settings.Radius = 100.f;
	Settings.BoxHalfWidth = 100.f;
	Settings.HalfHeight = 20.f;
	Settings.Duration = 1.f;
	Settings.PulseInterval = 0.f;
	TestNull(TEXT("Invalid cadence rejected"), Launcher->SpawnAreaEffect(FVector::ZeroVector));
	Settings.PulseInterval = 0.2f;
	Settings.bRequireLineOfSight = false;
	auto* Corner{ Env.SpawnBlockingBox(FVector{ 90.0, 90.0, 0.0 }, FVector{ 5.0 }) };
	auto* High{ Env.SpawnBlockingBox(FVector{ 0.0, 0.0, 75.0 }, FVector{ 5.0 }) };
	auto* Outside{ Env.SpawnBlockingBox(FVector{ 135.0, 0.0, 0.0 }, FVector{ 5.0 }) };
	for (const auto Shape : { EProjectileAreaShape::Cylinder, EProjectileAreaShape::Box, EProjectileAreaShape::Sphere })
	{
		Settings.Shape = Shape;
		Settings.EndScale = Shape == EProjectileAreaShape::Sphere ? 2.f : 1.f;
		auto* Zone{ Launcher->SpawnAreaEffect(FVector::ZeroVector) };
		if (!TestNotNull(TEXT("Manual area"), Zone)) return false;
		TArray<AActor*> Inside;
		Zone->OnAreaScan.AddLambda([&](const TArray<FProjectileAreaContact>& Contacts, bool)
		{
			Inside.Reset();
			for (const auto& Contact : Contacts) Inside.Add(Contact.Hit.GetActor());
		});
		Env.Tick(0.05f);
		TestFalse(TEXT("Owner excluded"), Inside.Contains(Owner));
		TestEqual(TEXT("Only box includes the corner"), Inside.Contains(Corner), Shape == EProjectileAreaShape::Box);
		TestEqual(TEXT("Only sphere reaches upward"), Inside.Contains(High), Shape == EProjectileAreaShape::Sphere);
		TestFalse(TEXT("Initial footprint"), Inside.Contains(Outside));
		if (Shape == EProjectileAreaShape::Sphere)
		{
			Env.Tick(0.2f);
			Env.Tick(0.25f);
			TestTrue(TEXT("Expanding gas reaches new actors"), Inside.Contains(Outside));
			TestTrue(TEXT("Gas extent at half life"), FMath::IsNearlyEqual(Zone->GetAreaExtent().X, 150.0, 0.1));
		}
		Zone->StopArea();
		TestFalse(TEXT("Early stop"), IsValid(Zone));
	}
	Env.Subsystem->SetNetModeOverrideForTests(NM_Client);
	TestNull(TEXT("Client cannot spawn gameplay area"), Launcher->SpawnAreaEffect(FVector::ZeroVector));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FProjectileAreaRenderTest, "GameplayMassProjectile.Area.VisiblePoolAndCloud",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter | EAutomationTestFlags::NonNullRHI)

bool FProjectileAreaRenderTest::RunTest(const FString& Parameters)
{
	using namespace UE::MassProjectile::Tests;
	FScopedTestWorld Env;
	if (!TestTrue(TEXT("Area capture world"), Env.Init())) return false;
	auto* Owner{ Env.SpawnBlockingBox(FVector{ 0.0, 0.0, -400.0 }, FVector{ 10.0 }) };
	auto* Capture{ NewObject<USceneCaptureComponent2D>(Owner) };
	auto* Image{ NewObject<UTextureRenderTarget2D>(Capture) };
	Image->RenderTargetFormat = RTF_RGBA8;
	Image->InitAutoFormat(192, 192);
	Capture->TextureTarget = Image;
	Capture->CaptureSource = SCS_SceneColorHDR;
	Capture->bCaptureEveryFrame = false;
	Capture->bCaptureOnMovement = false;
	Capture->SetWorldLocationAndRotation(FVector{ 0.0, -410.0, 210.0 }, FRotator{ -27.0, 90.0, 0.0 });
	Capture->RegisterComponent();
	const auto CountPixels = [&](bool bGreen)
	{
		Env.World->SendAllEndOfFrameUpdates();
		Capture->CaptureScene();
		TArray<FColor> Pixels;
		if (!UKismetRenderingLibrary::ReadRenderTarget(Capture, Image, Pixels)) return -1;
		int32 Count{};
		for (const auto& Pixel : Pixels)
		{
			if (bGreen ? Pixel.G > Pixel.R + 12 : Pixel.R > Pixel.G + 12) ++Count;
		}
		return Count;
	};
	FProjectileAreaConfigSharedFragment Config;
	for (const bool bCloud : { false, true })
	{
		Config.Settings.Shape = bCloud ? EProjectileAreaShape::Sphere : EProjectileAreaShape::Cylinder;
		if (bCloud) Config.Settings.Color = FLinearColor{ 0.04f, 1.f, 0.12f, 0.85f };
		auto* Area{ AProjectileAreaEffect::Create(*Env.World, {}, Config) };
		if (!TestNotNull(TEXT("Area exists"), Area)) return false;
		Env.Tick(0.1f);
		TestTrue(bCloud ? TEXT("Green poison gas") : TEXT("Orange fire pool"), CountPixels(bCloud) > 250);
		Area->StopArea();
		Env.Tick();
		TestEqual(TEXT("Visual removed"), CountPixels(bCloud), 0);
	}
	return true;
}

#endif
