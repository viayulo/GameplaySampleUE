#include "Misc/AutomationTest.h"

#if WITH_AUTOMATION_TESTS

#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Containers/UnrealString.h"
#include "CoreTypes.h"
#include "Engine/EngineTypes.h"
#include "Engine/HitResult.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "MassArchetypeTypes.h"
#include "MassEntityConfigAsset.h"
#include "MassEntityManager.h"
#include "MassEntityTypes.h"
#include "Math/Rotator.h"
#include "Math/UnrealMathUtility.h"
#include "Math/Vector.h"
#include "PhysicalMaterials/PhysicalMaterial.h"
#include "ProjectileBallisticsTrait.h"
#include "ProjectileFragments.h"
#include "ProjectileLauncherComponent.h"
#include "ProjectileLog.h"
#include "ProjectilePenetrationTrait.h"
#include "ProjectileRicochetTrait.h"
#include "ProjectileTypes.h"
#include "ProjectileWorldSubsystem.h"
#include "Tests/ProjectileTestCommon.h"
#include "UObject/NameTypes.h"
#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"

namespace UE::MassProjectile::BallisticsTests
{
	static AActor* SpawnBlockingBoxWithPhysMat(
		UE::MassProjectile::Tests::FScopedTestWorld& TestEnv,
		const FVector& Location,
		const FVector& BoxExtent,
		UPhysicalMaterial* PhysMat)
	{
		AActor* BoxActor = TestEnv.SpawnBlockingBox(Location, BoxExtent);
		if (BoxActor && PhysMat)
		{
			if (UBoxComponent* BoxComp = Cast<UBoxComponent>(BoxActor->GetRootComponent()))
			{
				BoxComp->SetPhysMaterialOverride(PhysMat);
			}
		}
		return BoxActor;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FProjectileBallisticsArchetypeIsolationTest,
	"GameplayMassProjectile.Ballistics.ArchetypeIsolation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FProjectileBallisticsArchetypeIsolationTest::RunTest(const FString& Parameters)
{
	UE::MassProjectile::Tests::FScopedTestWorld TestEnv;
	if (!TestTrue(TEXT("Test world initialized"), TestEnv.Init())) { return false; }

	FProjectileCoreConfigSharedFragment CoreConfig;
	CoreConfig.InitialSpeed = 3000.0f;
	CoreConfig.MaxLifetime = 10.0f;
	CoreConfig.MaxRange = 1000000.0f;

	UMassEntityConfigAsset* SimpleConfig = UE::MassProjectile::Tests::MakeConfigAsset(TEXT("Ballistics_SimpleConfig"), CoreConfig);
	UMassEntityConfigAsset* FullConfig = UE::MassProjectile::Tests::MakeConfigAsset(TEXT("Ballistics_FullConfig"), CoreConfig);

	UProjectileBallisticsTrait* BallisticsTrait = NewObject<UProjectileBallisticsTrait>(FullConfig);
	FullConfig->GetMutableConfig().AddTrait(*BallisticsTrait);

	UProjectileRicochetTrait* RicochetTrait = NewObject<UProjectileRicochetTrait>(FullConfig);
	FullConfig->GetMutableConfig().AddTrait(*RicochetTrait);

	UProjectilePenetrationTrait* PenetrationTrait = NewObject<UProjectilePenetrationTrait>(FullConfig);
	FullConfig->GetMutableConfig().AddTrait(*PenetrationTrait);

	FProjectileLaunchRequest SimpleReq;
	SimpleReq.Config = SimpleConfig;
	SimpleReq.Origin = FVector(0.0, 0.0, 5000.0);
	SimpleReq.Direction = FVector::ForwardVector;
	const FProjectileHandle SimpleHandle = TestEnv.Subsystem->LaunchProjectile(SimpleReq);

	FProjectileLaunchRequest FullReq = SimpleReq;
	FullReq.Config = FullConfig;
	const FProjectileHandle FullHandle = TestEnv.Subsystem->LaunchProjectile(FullReq);

	TestEnv.Tick(1.0f / 60.0f);

	const FMassArchetypeHandle SimpleArchetype = TestEnv.EntityManager->GetArchetypeForEntity(SimpleHandle.Entity);
	const FMassArchetypeHandle FullArchetype = TestEnv.EntityManager->GetArchetypeForEntity(FullHandle.Entity);

	const FMassArchetypeCompositionDescriptor SimpleComp = TestEnv.EntityManager->GetArchetypeComposition(SimpleArchetype);
	const FMassArchetypeCompositionDescriptor FullComp = TestEnv.EntityManager->GetArchetypeComposition(FullArchetype);

	TestFalse(TEXT("Simple archetype excludes BallisticsConfig"), SimpleComp.Contains<FProjectileBallisticsConfigSharedFragment>());
	TestFalse(TEXT("Simple archetype excludes RicochetConfig"), SimpleComp.Contains<FProjectileRicochetConfigSharedFragment>());
	TestFalse(TEXT("Simple archetype excludes RicochetState"), SimpleComp.Contains<FProjectileRicochetStateFragment>());
	TestFalse(TEXT("Simple archetype excludes PenetrationConfig"), SimpleComp.Contains<FProjectilePenetrationConfigSharedFragment>());
	TestFalse(TEXT("Simple archetype excludes PenetrationState"), SimpleComp.Contains<FProjectilePenetrationStateFragment>());

	TestTrue(TEXT("Full archetype includes BallisticsConfig"), FullComp.Contains<FProjectileBallisticsConfigSharedFragment>());
	TestTrue(TEXT("Full archetype includes RicochetConfig"), FullComp.Contains<FProjectileRicochetConfigSharedFragment>());
	TestTrue(TEXT("Full archetype includes RicochetState"), FullComp.Contains<FProjectileRicochetStateFragment>());
	TestTrue(TEXT("Full archetype includes PenetrationConfig"), FullComp.Contains<FProjectilePenetrationConfigSharedFragment>());
	TestTrue(TEXT("Full archetype includes PenetrationState"), FullComp.Contains<FProjectilePenetrationStateFragment>());

	// Benchmark 2000 simple projectiles in isolation to verify zero CPU regression vs Core.
	constexpr int32 NumSimple = 1999;
	for (int32 i = 0; i < NumSimple; ++i)
	{
		FProjectileLaunchRequest Req = SimpleReq;
		Req.Origin = FVector(0.0, static_cast<double>(i + 1) * 5.0, 5000.0);
		(void)TestEnv.Subsystem->LaunchProjectile(Req);
	}

	TestEnv.Tick(1.0f / 60.0f);
	TestEnv.Tick(1.0f / 60.0f);

	double SimSum = 0.0;
	double GtSum = 0.0;
	constexpr int32 MeasuredTicks = 30;
	for (int32 i = 0; i < MeasuredTicks; ++i)
	{
		TestEnv.Tick(1.0f / 60.0f);
		SimSum += TestEnv.Subsystem->GetLastSimulationExecuteMs();
		GtSum += TestEnv.Subsystem->GetLastGameThreadProcessorsMs();
	}

	const double AvgSimMs = SimSum / MeasuredTicks;
	const double AvgGtMs = GtSum / MeasuredTicks;
	UE_LOG(LogMassProjectile, Display, TEXT("Ballistics Archetype Isolation (2000 simple): Sim Avg=%.3f ms | GT Avg=%.3f ms"), AvgSimMs, AvgGtMs);

	TestTrue(TEXT("Simple archetype Sim Avg <= 2.0 ms"), AvgSimMs <= 2.0);
	TestTrue(TEXT("Simple archetype GT Avg <= 0.5 ms"), AvgGtMs <= 0.5);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FProjectileBallisticsRicochetPriorityTest,
	"GameplayMassProjectile.Ballistics.RicochetPriorityOverPenetration",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FProjectileBallisticsRicochetPriorityTest::RunTest(const FString& Parameters)
{
	UE::MassProjectile::Tests::FScopedTestWorld TestEnv;
	if (!TestTrue(TEXT("Test world initialized"), TestEnv.Init())) { return false; }

	// Front thin wall: centered at X=210, half-extent X=10 (front face X=200, thickness=20cm).
	AActor* FrontWall = TestEnv.SpawnBlockingBox(FVector(210.0, 0.0, 100.0), FVector(10.0, 500.0, 200.0));
	// Rear thick catcher wall: centered at X=1100, half-extent X=500 (front face X=600, thickness=1000cm).
	AActor* RearWall = TestEnv.SpawnBlockingBox(FVector(1100.0, 0.0, 100.0), FVector(500.0, 500.0, 200.0));
	TestNotNull(TEXT("Front wall spawned"), FrontWall);
	TestNotNull(TEXT("Rear wall spawned"), RearWall);

	FProjectileCoreConfigSharedFragment CoreConfig;
	CoreConfig.InitialSpeed = 2000.0f;
	CoreConfig.MaxLifetime = 2.0f;
	CoreConfig.MaxRange = 50000.0f;
	CoreConfig.MaxResolveIterationsPerFrame = 4;
	CoreConfig.SkinOffsetCm = 1.0f;

	UMassEntityConfigAsset* Config = UE::MassProjectile::Tests::MakeConfigAsset(TEXT("Ballistics_RicochetPriorityConfig"), CoreConfig);

	UProjectileRicochetTrait* RicochetTrait = NewObject<UProjectileRicochetTrait>(Config);
	RicochetTrait->RicochetConfig.MaxBounces = 2;
	RicochetTrait->RicochetConfig.MaxGrazingAngleDeg = 35.0f;
	RicochetTrait->RicochetConfig.SpeedRetention = 0.85f;
	Config->GetMutableConfig().AddTrait(*RicochetTrait);

	UProjectilePenetrationTrait* PenetrationTrait = NewObject<UProjectilePenetrationTrait>(Config);
	PenetrationTrait->InitialPower = 500.0f;
	PenetrationTrait->EnergyLossPerCm = 1.0f;
	PenetrationTrait->MinExitSpeed = 100.0f;
	Config->GetMutableConfig().AddTrait(*PenetrationTrait);

	TArray<FProjectileImpactEvent> Events;
	FDelegateHandle BatchHandle = TestEnv.Subsystem->OnProjectileImpactsBatch.AddLambda(
		[&](TConstArrayView<FProjectileImpactEvent> InEvents)
		{
			Events.Append(InEvents.GetData(), InEvents.Num());
		});

	// 1. Grazing shot at 20 degrees to wall plane (should ricochet, NOT penetrate).
	{
		const double GrazingRad = FMath::DegreesToRadians(20.0);
		FProjectileLaunchRequest Req;
		Req.Config = Config;
		Req.Origin = FVector(100.0, 0.0, 100.0);
		Req.Direction = FVector(FMath::Sin(GrazingRad), FMath::Cos(GrazingRad), 0.0);
		const FProjectileHandle Handle = TestEnv.Subsystem->LaunchProjectile(Req);

		for (int32 Step = 0; Step < 30 && Events.IsEmpty(); ++Step)
		{
			TestEnv.Tick(1.0f / 60.0f);
		}
		TestEnv.Tick(1.0f / 60.0f);

		TestTrue(TEXT("Grazing shot emitted Ricocheted event"), Events.Num() >= 1);
		if (Events.Num() >= 1)
		{
			TestEqual(TEXT("First event at grazing angle is Ricocheted (not Penetrated)"), Events[0].ImpactType, EProjectileImpactType::Ricocheted);
			TestEqual(TEXT("BounceCount == 1"), Events[0].BounceCount, static_cast<uint8>(1));
			TestEqual(TEXT("PenetrationCount == 0"), Events[0].PenetrationCount, static_cast<uint8>(0));
		}

		if (TestEnv.EntityManager->IsEntityActive(Handle.Entity))
		{
			const FProjectileKinematicsFragment& Kin = TestEnv.EntityManager->GetFragmentDataChecked<FProjectileKinematicsFragment>(Handle.Entity);
			TestTrue(TEXT("Reflected velocity moves back in -X"), Kin.Velocity.X < 0.0f);
			TestTrue(TEXT("Reflected velocity speed retains 0.85x"), FMath::IsNearlyEqual(Kin.Velocity.Size(), 2000.0f * 0.85f, 5.0f));
		}
	}

	// 2. Head-on shot at 90 degrees to wall plane (should penetrate FrontWall and terminate on RearWall).
	Events.Reset();
	{
		FProjectileLaunchRequest Req;
		Req.Config = Config;
		Req.Origin = FVector(100.0, 0.0, 100.0);
		Req.Direction = FVector::ForwardVector;
		TestTrue(TEXT("Projectile launched"), TestEnv.Subsystem->LaunchProjectile(Req).IsValid());

		for (int32 Step = 0; Step < 40 && Events.Num() < 2; ++Step)
		{
			TestEnv.Tick(1.0f / 60.0f);
		}

		TestEqual(TEXT("Head-on shot produced Penetrated + TerminalHit"), Events.Num(), 2);
		if (Events.Num() == 2)
		{
			TestEqual(TEXT("First event is Penetrated"), Events[0].ImpactType, EProjectileImpactType::Penetrated);
			TestEqual(TEXT("First hit actor is FrontWall"), Events[0].Hit.GetActor(), FrontWall);
			TestEqual(TEXT("Penetrated event PenetrationCount == 1"), Events[0].PenetrationCount, static_cast<uint8>(1));
			TestEqual(TEXT("Penetrated event BounceCount == 0"), Events[0].BounceCount, static_cast<uint8>(0));

			TestEqual(TEXT("Second event is TerminalHit"), Events[1].ImpactType, EProjectileImpactType::TerminalHit);
			TestEqual(TEXT("Second hit actor is RearWall"), Events[1].Hit.GetActor(), RearWall);
			TestEqual(TEXT("TerminalHit PenetrationCount == 1"), Events[1].PenetrationCount, static_cast<uint8>(1));
		}
	}

	TestEnv.Subsystem->OnProjectileImpactsBatch.Remove(BatchHandle);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FProjectileBallisticsPenetrationSurfaceTableTest,
	"GameplayMassProjectile.Ballistics.PenetrationExitAttenuationAndSurfaceTable",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FProjectileBallisticsPenetrationSurfaceTableTest::RunTest(const FString& Parameters)
{
	UE::MassProjectile::Tests::FScopedTestWorld TestEnv;
	if (!TestTrue(TEXT("Test world initialized"), TestEnv.Init())) { return false; }

	UPhysicalMaterial* SoftMat = NewObject<UPhysicalMaterial>(GetTransientPackage(), MakeUniqueObjectName(GetTransientPackage(), UPhysicalMaterial::StaticClass(), TEXT("Ballistics_SoftMat")));
	SoftMat->SurfaceType = SurfaceType1;

	UPhysicalMaterial* HardMat = NewObject<UPhysicalMaterial>(GetTransientPackage(), MakeUniqueObjectName(GetTransientPackage(), UPhysicalMaterial::StaticClass(), TEXT("Ballistics_HardMat")));
	HardMat->SurfaceType = SurfaceType2;

	// Soft wall at Y=0, Hard wall at Y=1000, both 20 cm thick (X=200..220). Thick catcher walls behind each at X=600.
	AActor* SoftWall = UE::MassProjectile::BallisticsTests::SpawnBlockingBoxWithPhysMat(TestEnv, FVector(210.0, 0.0, 100.0), FVector(10.0, 100.0, 100.0), SoftMat);
	AActor* SoftCatcher = TestEnv.SpawnBlockingBox(FVector(1100.0, 0.0, 100.0), FVector(500.0, 100.0, 100.0));
	AActor* HardWall = UE::MassProjectile::BallisticsTests::SpawnBlockingBoxWithPhysMat(TestEnv, FVector(210.0, 1000.0, 100.0), FVector(10.0, 100.0, 100.0), HardMat);
	AActor* HardCatcher = TestEnv.SpawnBlockingBox(FVector(1100.0, 1000.0, 100.0), FVector(500.0, 100.0, 100.0));
	TestNotNull(TEXT("SoftWall spawned"), SoftWall);
	TestNotNull(TEXT("SoftCatcher spawned"), SoftCatcher);
	TestNotNull(TEXT("HardWall spawned"), HardWall);
	TestNotNull(TEXT("HardCatcher spawned"), HardCatcher);

	FProjectileCoreConfigSharedFragment CoreConfig;
	CoreConfig.InitialSpeed = 2000.0f;
	CoreConfig.MaxLifetime = 2.0f;
	CoreConfig.MaxRange = 50000.0f;
	CoreConfig.MaxResolveIterationsPerFrame = 4;

	UMassEntityConfigAsset* Config = UE::MassProjectile::Tests::MakeConfigAsset(TEXT("Ballistics_PenSurfaceConfig"), CoreConfig);
	UProjectilePenetrationTrait* PenTrait = NewObject<UProjectilePenetrationTrait>(Config);
	PenTrait->InitialPower = 100.0f;
	PenTrait->EnergyLossPerCm = 2.0f;
	PenTrait->MinExitSpeed = 100.0f;
	PenTrait->SurfaceResistanceOverrides.Add(SurfaceType1, 0.5f);  // 20cm * 2 * 0.5 = 20 cost -> sqrt(0.8) speed
	PenTrait->SurfaceResistanceOverrides.Add(SurfaceType2, 20.0f); // 20cm * 2 * 20 = 800 cost > 100 -> stops
	Config->GetMutableConfig().AddTrait(*PenTrait);

	TArray<FProjectileImpactEvent> Events;
	FDelegateHandle BatchHandle = TestEnv.Subsystem->OnProjectileImpactsBatch.AddLambda(
		[&](TConstArrayView<FProjectileImpactEvent> InEvents)
		{
			Events.Append(InEvents.GetData(), InEvents.Num());
		});

	// Soft surface shot.
	{
		FProjectileLaunchRequest Req;
		Req.Config = Config;
		Req.Origin = FVector(100.0, 0.0, 100.0);
		Req.Direction = FVector::ForwardVector;
		TestTrue(TEXT("Projectile launched"), TestEnv.Subsystem->LaunchProjectile(Req).IsValid());

		for (int32 Step = 0; Step < 40 && Events.Num() < 2; ++Step)
		{
			TestEnv.Tick(1.0f / 60.0f);
		}

		TestEqual(TEXT("Soft wall yielded Penetrated + TerminalHit"), Events.Num(), 2);
		if (Events.Num() == 2)
		{
			TestEqual(TEXT("Event 0 is Penetrated"), Events[0].ImpactType, EProjectileImpactType::Penetrated);
			TestEqual(TEXT("Event 0 hit SoftWall"), Events[0].Hit.GetActor(), SoftWall);
			TestEqual(TEXT("Event 1 is TerminalHit"), Events[1].ImpactType, EProjectileImpactType::TerminalHit);
			TestEqual(TEXT("Event 1 hit SoftCatcher"), Events[1].Hit.GetActor(), SoftCatcher);

			const float ExpectedSpeedRatio = FMath::Sqrt(0.8f);
			TestTrue(TEXT("Exit speed attenuated according to sqrt(remaining/initial power)"),
				FMath::IsNearlyEqual(Events[1].SpeedRatio, ExpectedSpeedRatio, 0.05f));
		}
	}

	// Hard surface shot.
	Events.Reset();
	{
		FProjectileLaunchRequest Req;
		Req.Config = Config;
		Req.Origin = FVector(100.0, 1000.0, 100.0);
		Req.Direction = FVector::ForwardVector;
		TestTrue(TEXT("Projectile launched"), TestEnv.Subsystem->LaunchProjectile(Req).IsValid());

		for (int32 Step = 0; Step < 40; ++Step)
		{
			TestEnv.Tick(1.0f / 60.0f);
		}

		TestEqual(TEXT("Hard wall stopped projectile with single TerminalHit"), Events.Num(), 1);
		if (Events.Num() == 1)
		{
			TestEqual(TEXT("Hard wall event is TerminalHit"), Events[0].ImpactType, EProjectileImpactType::TerminalHit);
			TestEqual(TEXT("Hard wall hit HardWall"), Events[0].Hit.GetActor(), HardWall);
			TestEqual(TEXT("Hard wall PenetrationCount == 0"), Events[0].PenetrationCount, static_cast<uint8>(0));
		}
	}

	TestEnv.Subsystem->OnProjectileImpactsBatch.Remove(BatchHandle);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FProjectileBallisticsNoDoubleHitCapsuleAndMeshTest,
	"GameplayMassProjectile.Ballistics.NoDoubleHitOnCapsuleAndMesh",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FProjectileBallisticsNoDoubleHitCapsuleAndMeshTest::RunTest(const FString& Parameters)
{
	UE::MassProjectile::Tests::FScopedTestWorld TestEnv;
	if (!TestTrue(TEXT("Test world initialized"), TestEnv.Init())) { return false; }

	// Single actor with both outer capsule and inner blocking box (simulating capsule + mesh).
	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AActor* CompoundTarget = TestEnv.World->SpawnActor<AActor>(AActor::StaticClass(), FVector(300.0, 0.0, 100.0), FRotator::ZeroRotator, SpawnParams);
	TestNotNull(TEXT("CompoundTarget spawned"), CompoundTarget);

	UCapsuleComponent* CapsuleComp = NewObject<UCapsuleComponent>(CompoundTarget, TEXT("OuterCapsule"));
	CapsuleComp->InitCapsuleSize(40.0f, 90.0f);
	CapsuleComp->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	CapsuleComp->SetCollisionObjectType(ECC_Pawn);
	CapsuleComp->SetCollisionResponseToAllChannels(ECR_Block);
	CompoundTarget->SetRootComponent(CapsuleComp);
	CapsuleComp->SetWorldLocation(FVector(300.0, 0.0, 100.0));
	CapsuleComp->RegisterComponent();

	UBoxComponent* InnerMeshProxy = NewObject<UBoxComponent>(CompoundTarget, TEXT("InnerMeshProxy"));
	InnerMeshProxy->SetBoxExtent(FVector(15.0, 15.0, 60.0), false);
	InnerMeshProxy->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	InnerMeshProxy->SetCollisionObjectType(ECC_PhysicsBody);
	InnerMeshProxy->SetCollisionResponseToAllChannels(ECR_Block);
	InnerMeshProxy->SetupAttachment(CapsuleComp);
	InnerMeshProxy->RegisterComponent();

	AActor* RearCatcher = TestEnv.SpawnBlockingBox(FVector(1200.0, 0.0, 100.0), FVector(500.0, 200.0, 200.0));
	TestNotNull(TEXT("RearCatcher spawned"), RearCatcher);

	FProjectileCoreConfigSharedFragment CoreConfig;
	CoreConfig.InitialSpeed = 2400.0f;
	CoreConfig.MaxLifetime = 2.0f;
	CoreConfig.MaxRange = 50000.0f;
	CoreConfig.MaxResolveIterationsPerFrame = 4;

	UMassEntityConfigAsset* Config = UE::MassProjectile::Tests::MakeConfigAsset(TEXT("Ballistics_NoDoubleHitConfig"), CoreConfig);
	UProjectilePenetrationTrait* PenTrait = NewObject<UProjectilePenetrationTrait>(Config);
	PenTrait->InitialPower = 500.0f;
	PenTrait->EnergyLossPerCm = 1.0f;
	PenTrait->MinExitSpeed = 100.0f;
	Config->GetMutableConfig().AddTrait(*PenTrait);

	TArray<FProjectileImpactEvent> Events;
	FDelegateHandle BatchHandle = TestEnv.Subsystem->OnProjectileImpactsBatch.AddLambda(
		[&](TConstArrayView<FProjectileImpactEvent> InEvents)
		{
			Events.Append(InEvents.GetData(), InEvents.Num());
		});

	FProjectileLaunchRequest Req;
	Req.Config = Config;
	Req.Origin = FVector(100.0, 0.0, 100.0);
	Req.Direction = FVector::ForwardVector;
	TestTrue(TEXT("Projectile launched"), TestEnv.Subsystem->LaunchProjectile(Req).IsValid());

	for (int32 Step = 0; Step < 40 && Events.Num() < 2; ++Step)
	{
		TestEnv.Tick(1.0f / 60.0f);
	}
	for (int32 Extra = 0; Extra < 5; ++Extra)
	{
		TestEnv.Tick(1.0f / 60.0f);
	}

	TestEqual(TEXT("Exactly 2 events (1 Penetrated on CompoundTarget + 1 TerminalHit on RearCatcher)"), Events.Num(), 2);
	if (Events.Num() == 2)
	{
		TestEqual(TEXT("First event is Penetrated"), Events[0].ImpactType, EProjectileImpactType::Penetrated);
		TestEqual(TEXT("First hit actor is CompoundTarget"), Events[0].Hit.GetActor(), CompoundTarget);
		TestEqual(TEXT("Second event is TerminalHit"), Events[1].ImpactType, EProjectileImpactType::TerminalHit);
		TestEqual(TEXT("Second hit actor is RearCatcher"), Events[1].Hit.GetActor(), RearCatcher);
		TestEqual(TEXT("PenetrationCount == 1 (no double hit)"), Events[1].PenetrationCount, static_cast<uint8>(1));
	}

	TestEnv.Subsystem->OnProjectileImpactsBatch.Remove(BatchHandle);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FProjectileBallisticsSubstepConsistencyTest,
	"GameplayMassProjectile.Ballistics.SubstepConsistency30vs120FPS",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FProjectileBallisticsSubstepConsistencyTest::RunTest(const FString& Parameters)
{
	auto RunTrajectory = [this](int32 NumTicks, float Dt, FVector& OutLocation, FVector& OutVelocity) -> bool
	{
		UE::MassProjectile::Tests::FScopedTestWorld TestEnv;
		if (!TestEnv.Init())
		{
			return false;
		}

		FProjectileCoreConfigSharedFragment CoreConfig;
		CoreConfig.InitialSpeed = 3000.0f;
		CoreConfig.MaxLifetime = 5.0f;
		CoreConfig.MaxRange = 500000.0f;

		UMassEntityConfigAsset* Config = UE::MassProjectile::Tests::MakeConfigAsset(TEXT("Ballistics_SubstepConfig"), CoreConfig);
		UProjectileBallisticsTrait* BallisticsTrait = NewObject<UProjectileBallisticsTrait>(Config);
		BallisticsTrait->BallisticsConfig.GravityScale = 1.0f;
		BallisticsTrait->BallisticsConfig.DragCoefficient = 0.0002f;
		Config->GetMutableConfig().AddTrait(*BallisticsTrait);

		const double PitchRad = FMath::DegreesToRadians(30.0);
		FProjectileLaunchRequest Req;
		Req.Config = Config;
		Req.Origin = FVector(0.0, 0.0, 10000.0);
		Req.Direction = FVector(FMath::Cos(PitchRad), 0.0, FMath::Sin(PitchRad));
		const FProjectileHandle Handle = TestEnv.Subsystem->LaunchProjectile(Req);

		for (int32 i = 0; i < NumTicks; ++i)
		{
			TestEnv.Tick(Dt);
		}

		if (!TestEnv.EntityManager->IsEntityActive(Handle.Entity))
		{
			return false;
		}

		const FProjectileKinematicsFragment& Kin = TestEnv.EntityManager->GetFragmentDataChecked<FProjectileKinematicsFragment>(Handle.Entity);
		OutLocation = Kin.Location;
		OutVelocity = FVector(Kin.Velocity);
		return true;
	};

	FVector Loc30 = FVector::ZeroVector;
	FVector Vel30 = FVector::ZeroVector;
	FVector Loc120 = FVector::ZeroVector;
	FVector Vel120 = FVector::ZeroVector;

	TestTrue(TEXT("30 FPS trajectory completed"), RunTrajectory(30, 1.0f / 30.0f, Loc30, Vel30));
	TestTrue(TEXT("120 FPS trajectory completed"), RunTrajectory(120, 1.0f / 120.0f, Loc120, Vel120));

	const double EndpointDiffCm = FVector::Dist(Loc30, Loc120);
	const double SpeedDiffCmPerSec = FMath::Abs(Vel30.Size() - Vel120.Size());

	UE_LOG(LogMassProjectile, Display,
		TEXT("Ballistics Substep Consistency (30 vs 120 FPS): EndpointDiff=%.3f cm | SpeedDiff=%.3f cm/s | Loc30=(%.1f, %.1f, %.1f) Loc120=(%.1f, %.1f, %.1f)"),
		EndpointDiffCm, SpeedDiffCmPerSec, Loc30.X, Loc30.Y, Loc30.Z, Loc120.X, Loc120.Y, Loc120.Z);

	TestTrue(TEXT("30 vs 120 FPS endpoint within 5.0 cm"), EndpointDiffCm < 5.0);
	TestTrue(TEXT("30 vs 120 FPS speed within 20.0 cm/s"), SpeedDiffCmPerSec < 20.0);
	TestTrue(TEXT("Gravity pulled trajectory below straight-line Z"), Loc120.Z < 11300.0);
	TestTrue(TEXT("Drag reduced speed below InitialSpeed"), Vel120.Size() < 2600.0);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FProjectileBallisticsRicochetChanceAndSpreadMathTest,
	"GameplayMassProjectile.Ballistics.RicochetChanceAndSpreadMath",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FProjectileBallisticsRicochetChanceAndSpreadMathTest::RunTest(const FString& Parameters)
{
	// 1. Ricochet chance boundaries and deterministic distribution.
	for (uint32 Seed{0}; Seed < 64; ++Seed)
	{
		TestFalse(TEXT("RicochetChance 0 never passes"), UProjectileRicochetTrait::RollDeterministicRicochetChance(0.0f, Seed, 0));
		TestTrue(TEXT("RicochetChance 1 always passes"), UProjectileRicochetTrait::RollDeterministicRicochetChance(1.0f, Seed, 0));
		TestFalse(TEXT("Negative RicochetChance clamps to 0"), UProjectileRicochetTrait::RollDeterministicRicochetChance(-0.25f, Seed, 0));
		TestTrue(TEXT("RicochetChance > 1 clamps to 1"), UProjectileRicochetTrait::RollDeterministicRicochetChance(1.5f, Seed, 0));
	}

	int32 PassCount{0};
	for (uint32 Seed{1}; Seed <= 1000; ++Seed)
	{
		const bool bFirst{UProjectileRicochetTrait::RollDeterministicRicochetChance(0.5f, Seed, 0)};
		const bool bSecond{UProjectileRicochetTrait::RollDeterministicRicochetChance(0.5f, Seed, 0)};
		TestEqual(TEXT("Ricochet chance is bit-deterministic for identical seed and attempt"), bFirst, bSecond);
		if (bFirst)
		{
			++PassCount;
		}
	}
	TestTrue(TEXT("RicochetChance 0.5 distribution is reasonably balanced across sequential seeds"), PassCount > 400 && PassCount < 600);

	bool bAttemptSawTrue{false};
	bool bAttemptSawFalse{false};
	for (uint32 Attempt{0}; Attempt < 32; ++Attempt)
	{
		const bool bPass{UProjectileRicochetTrait::RollDeterministicRicochetChance(0.5f, 12345u, Attempt)};
		bAttemptSawTrue |= bPass;
		bAttemptSawFalse |= !bPass;
	}
	TestTrue(TEXT("Different attempt indices produce varied chance outcomes"), bAttemptSawTrue && bAttemptSawFalse);

	// 2. Deterministic direction spread bounds and outgoing-hemisphere guarantee.
	const FVector SurfaceNormal{-1.0, 0.0, 0.0};
	const double ShallowRad{FMath::DegreesToRadians(5.0)};
	const FVector ShallowReflected{FVector(-FMath::Sin(ShallowRad), FMath::Cos(ShallowRad), 0.0).GetSafeNormal()};

	const FVector ZeroSpreadDir{UProjectileRicochetTrait::ApplyDeterministicRicochetSpread(ShallowReflected, SurfaceNormal, 0.0f, 42u, 0)};
	TestTrue(TEXT("Zero spread preserves exact reflected direction"), ZeroSpreadDir.Equals(ShallowReflected, 1e-6));

	constexpr float SpreadHalfAngleDeg{30.0f};
	const double MinAllowedCos{FMath::Cos(FMath::DegreesToRadians(static_cast<double>(SpreadHalfAngleDeg) + 0.15))};
	bool bAllNormalized{true};
	bool bAllOutgoing{true};
	bool bAllWithinCone{true};
	bool bSawDeviation{false};
	for (uint32 Seed{1}; Seed <= 100; ++Seed)
	{
		for (uint32 Attempt{0}; Attempt < 3; ++Attempt)
		{
			const FVector DirA{UProjectileRicochetTrait::ApplyDeterministicRicochetSpread(ShallowReflected, SurfaceNormal, SpreadHalfAngleDeg, Seed, Attempt)};
			const FVector DirB{UProjectileRicochetTrait::ApplyDeterministicRicochetSpread(ShallowReflected, SurfaceNormal, SpreadHalfAngleDeg, Seed, Attempt)};
			TestTrue(TEXT("Spread direction is bit-deterministic for same seed and attempt"), DirA.Equals(DirB, 1e-6));

			bAllNormalized &= FMath::IsNearlyEqual(DirA.Size(), 1.0, 1e-4);
			bAllOutgoing &= FVector::DotProduct(DirA, SurfaceNormal) > 0.0;
			bAllWithinCone &= FVector::DotProduct(DirA, ShallowReflected) >= MinAllowedCos;
			bSawDeviation |= !DirA.Equals(ShallowReflected, 1e-3);
		}
	}
	TestTrue(TEXT("All spread directions are unit length"), bAllNormalized);
	TestTrue(TEXT("Shallow grazing spread never points back into hit surface"), bAllOutgoing);
	TestTrue(TEXT("All spread directions remain within SpreadHalfAngleDeg cone"), bAllWithinCone);
	TestTrue(TEXT("Non-zero spread produces angular variation"), bSawDeviation);

	const FVector Attempt0Dir{UProjectileRicochetTrait::ApplyDeterministicRicochetSpread(ShallowReflected, SurfaceNormal, 20.0f, 777u, 0)};
	const FVector Attempt1Dir{UProjectileRicochetTrait::ApplyDeterministicRicochetSpread(ShallowReflected, SurfaceNormal, 20.0f, 777u, 1)};
	const FVector OtherSeedDir{UProjectileRicochetTrait::ApplyDeterministicRicochetSpread(ShallowReflected, SurfaceNormal, 20.0f, 888u, 0)};
	TestFalse(TEXT("Different attempt indices yield distinct ricochet directions"), Attempt0Dir.Equals(Attempt1Dir, 1e-3));
	TestFalse(TEXT("Different seeds yield distinct ricochet directions"), Attempt0Dir.Equals(OtherSeedDir, 1e-3));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FProjectileBallisticsRicochetChanceAndSpreadSimTest,
	"GameplayMassProjectile.Ballistics.RicochetChanceAndSpreadSimulation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FProjectileBallisticsRicochetChanceAndSpreadSimTest::RunTest(const FString& Parameters)
{
	UE::MassProjectile::Tests::FScopedTestWorld TestEnv;
	if (!TestTrue(TEXT("Test world initialized"), TestEnv.Init()))
	{
		return false;
	}

	// Front thin wall: front face X=200, back face X=220.
	AActor* FrontWall{TestEnv.SpawnBlockingBox(FVector(210.0, 0.0, 100.0), FVector(10.0, 2000.0, 400.0))};
	// Second wall behind FrontWall: front face X=350, back face X=450.
	AActor* SecondWall{TestEnv.SpawnBlockingBox(FVector(400.0, 0.0, 100.0), FVector(50.0, 2000.0, 400.0))};
	TestNotNull(TEXT("Front wall spawned"), FrontWall);
	TestNotNull(TEXT("Second wall spawned"), SecondWall);

	FProjectileCoreConfigSharedFragment CoreConfig;
	CoreConfig.InitialSpeed = 2400.0f;
	CoreConfig.MaxLifetime = 2.0f;
	CoreConfig.MaxRange = 50000.0f;
	CoreConfig.MaxResolveIterationsPerFrame = 4;
	CoreConfig.SkinOffsetCm = 1.0f;

	const double GrazingRad{FMath::DegreesToRadians(20.0)};
	const FVector GrazingDir{FVector(FMath::Sin(GrazingRad), FMath::Cos(GrazingRad), 0.0).GetSafeNormal()};

	TArray<FProjectileImpactEvent> Events;
	FDelegateHandle BatchHandle{TestEnv.Subsystem->OnProjectileImpactsBatch.AddLambda(
		[&](TConstArrayView<FProjectileImpactEvent> InEvents)
		{
			Events.Append(InEvents.GetData(), InEvents.Num());
		})};

	// 1. RicochetChance == 0.0 falls through directly to penetration -> terminal hit.
	{
		UMassEntityConfigAsset* ZeroChanceCfg{UE::MassProjectile::Tests::MakeConfigAsset(TEXT("Ballistics_ZeroChanceRicochetCfg"), CoreConfig)};
		UProjectileRicochetTrait* Ricochet{NewObject<UProjectileRicochetTrait>(ZeroChanceCfg)};
		Ricochet->RicochetConfig.MaxBounces = 2;
		Ricochet->RicochetConfig.MaxGrazingAngleDeg = 35.0f;
		Ricochet->RicochetConfig.SpeedRetention = 0.85f;
		Ricochet->RicochetConfig.RicochetChance = 0.0f;
		ZeroChanceCfg->GetMutableConfig().AddTrait(*Ricochet);

		UProjectilePenetrationTrait* Pen{NewObject<UProjectilePenetrationTrait>(ZeroChanceCfg)};
		Pen->InitialPower = 500.0f;
		Pen->EnergyLossPerCm = 1.0f;
		Pen->MinExitSpeed = 100.0f;
		ZeroChanceCfg->GetMutableConfig().AddTrait(*Pen);

		FProjectileLaunchRequest Req;
		Req.Config = ZeroChanceCfg;
		Req.Origin = FVector(100.0, 0.0, 100.0);
		Req.Direction = GrazingDir;
		Req.SpreadSeed = 101u;
		TestTrue(TEXT("Projectile launched"), TestEnv.Subsystem->LaunchProjectile(Req).IsValid());

		for (int32 Step{0}; Step < 60 && Events.Num() < 2; ++Step)
		{
			TestEnv.Tick(1.0f / 60.0f);
		}

		TestTrue(TEXT("Zero-chance grazing shot penetrated FrontWall instead of ricocheting"), Events.Num() >= 1);
		if (Events.Num() >= 1)
		{
			TestEqual(TEXT("First event is Penetrated"), Events[0].ImpactType, EProjectileImpactType::Penetrated);
			TestEqual(TEXT("BounceCount == 0"), Events[0].BounceCount, static_cast<uint8>(0));
		}
	}

	// 2. Failed chance on Wall 1 penetrates and advances AttemptCount so Wall 2 gets an independent deterministic roll.
	Events.Reset();
	{
		uint32 Fail0Pass1Seed{0};
		for (uint32 Candidate{1}; Candidate < 10000; ++Candidate)
		{
			if (!UProjectileRicochetTrait::RollDeterministicRicochetChance(0.5f, Candidate, 0)
				&& UProjectileRicochetTrait::RollDeterministicRicochetChance(0.5f, Candidate, 1))
			{
				Fail0Pass1Seed = Candidate;
				break;
			}
		}
		TestTrue(TEXT("Found deterministic seed failing attempt 0 and passing attempt 1"), Fail0Pass1Seed != 0);

		UMassEntityConfigAsset* ChanceCfg{UE::MassProjectile::Tests::MakeConfigAsset(TEXT("Ballistics_HalfChanceRicochetCfg"), CoreConfig)};
		UProjectileRicochetTrait* Ricochet{NewObject<UProjectileRicochetTrait>(ChanceCfg)};
		Ricochet->RicochetConfig.MaxBounces = 2;
		Ricochet->RicochetConfig.MaxGrazingAngleDeg = 35.0f;
		Ricochet->RicochetConfig.SpeedRetention = 0.85f;
		Ricochet->RicochetConfig.RicochetChance = 0.5f;
		ChanceCfg->GetMutableConfig().AddTrait(*Ricochet);

		UProjectilePenetrationTrait* Pen{NewObject<UProjectilePenetrationTrait>(ChanceCfg)};
		Pen->InitialPower = 500.0f;
		Pen->EnergyLossPerCm = 1.0f;
		Pen->MinExitSpeed = 100.0f;
		ChanceCfg->GetMutableConfig().AddTrait(*Pen);

		FProjectileLaunchRequest Req;
		Req.Config = ChanceCfg;
		Req.Origin = FVector(100.0, 0.0, 100.0);
		Req.Direction = GrazingDir;
		Req.SpreadSeed = Fail0Pass1Seed;
		TestTrue(TEXT("Projectile launched"), TestEnv.Subsystem->LaunchProjectile(Req).IsValid());

		for (int32 Step{0}; Step < 80 && Events.Num() < 2; ++Step)
		{
			TestEnv.Tick(1.0f / 60.0f);
		}

		TestTrue(TEXT("Fail0/Pass1 shot generated at least 2 events"), Events.Num() >= 2);
		if (Events.Num() >= 2)
		{
			TestEqual(TEXT("Wall 1 failed chance roll and penetrated"), Events[0].ImpactType, EProjectileImpactType::Penetrated);
			TestEqual(TEXT("Wall 1 hit FrontWall"), Events[0].Hit.GetActor(), FrontWall);
			TestEqual(TEXT("Wall 2 passed attempt 1 chance roll and ricocheted"), Events[1].ImpactType, EProjectileImpactType::Ricocheted);
			TestEqual(TEXT("Wall 2 hit SecondWall"), Events[1].Hit.GetActor(), SecondWall);
			TestEqual(TEXT("Wall 2 BounceCount == 1"), Events[1].BounceCount, static_cast<uint8>(1));
		}
	}

	// 3. DirectionSpreadHalfAngleDeg determinism, speed retention, outgoing direction, and seed variation.
	Events.Reset();
	{
		UMassEntityConfigAsset* SpreadCfg{UE::MassProjectile::Tests::MakeConfigAsset(TEXT("Ballistics_SpreadRicochetCfg"), CoreConfig)};
		UProjectileRicochetTrait* Ricochet{NewObject<UProjectileRicochetTrait>(SpreadCfg)};
		Ricochet->RicochetConfig.MaxBounces = 2;
		Ricochet->RicochetConfig.MaxGrazingAngleDeg = 35.0f;
		Ricochet->RicochetConfig.SpeedRetention = 0.85f;
		Ricochet->RicochetConfig.RicochetChance = 1.0f;
		Ricochet->RicochetConfig.DirectionSpreadHalfAngleDeg = 15.0f;
		SpreadCfg->GetMutableConfig().AddTrait(*Ricochet);

		auto LaunchAndCaptureReflectedVel = [&](uint32 Seed) -> FVector
		{
			Events.Reset();
			FProjectileLaunchRequest Req;
			Req.Config = SpreadCfg;
			Req.Origin = FVector(100.0, 0.0, 100.0);
			Req.Direction = GrazingDir;
			Req.SpreadSeed = Seed;
			const FProjectileHandle Handle{TestEnv.Subsystem->LaunchProjectile(Req)};

			for (int32 Step{0}; Step < 40 && Events.IsEmpty(); ++Step)
			{
				TestEnv.Tick(1.0f / 60.0f);
			}
			TestEnv.Tick(1.0f / 60.0f);

			if (TestEnv.EntityManager->IsEntityActive(Handle.Entity))
			{
				return FVector(TestEnv.EntityManager->GetFragmentDataChecked<FProjectileKinematicsFragment>(Handle.Entity).Velocity);
			}
			return FVector::ZeroVector;
		};

		const FVector VelSeedA1{LaunchAndCaptureReflectedVel(7777u)};
		const FVector VelSeedA2{LaunchAndCaptureReflectedVel(7777u)};
		const FVector VelSeedB{LaunchAndCaptureReflectedVel(8888u)};

		TestTrue(TEXT("Same SpreadSeed produces identical deflected velocity"), VelSeedA1.Equals(VelSeedA2, 1e-2));
		TestFalse(TEXT("Different SpreadSeed produces distinct deflected velocity"), VelSeedA1.Equals(VelSeedB, 1.0));
		TestTrue(TEXT("Deflected velocity stays outgoing (-X)"), VelSeedA1.X < 0.0 && VelSeedB.X < 0.0);
		TestTrue(TEXT("Deflected speed retains SpeedRetention"), FMath::IsNearlyEqual(VelSeedA1.Size(), 2400.0 * 0.85, 5.0));

		const FVector IdealReflectedDir{FVector(-GrazingDir.X, GrazingDir.Y, 0.0).GetSafeNormal()};
		const double AngleDegA{FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(VelSeedA1.GetSafeNormal(), IdealReflectedDir), -1.0, 1.0)))};
		TestTrue(TEXT("Deflection angle within configured 15 deg half-angle cone"), AngleDegA <= 15.2);
	}

	// 4. Multi-pellet LaunchBurst assigns distinct deterministic SpreadSeeds per pellet.
	{
		UMassEntityConfigAsset* BurstCfg{UE::MassProjectile::Tests::MakeConfigAsset(TEXT("Ballistics_BurstRicochetCfg"), CoreConfig)};
		UProjectileRicochetTrait* Ricochet{NewObject<UProjectileRicochetTrait>(BurstCfg)};
		Ricochet->RicochetConfig.MaxBounces = 1;
		Ricochet->RicochetConfig.MaxGrazingAngleDeg = 35.0f;
		Ricochet->RicochetConfig.RicochetChance = 1.0f;
		Ricochet->RicochetConfig.DirectionSpreadHalfAngleDeg = 12.0f;
		BurstCfg->GetMutableConfig().AddTrait(*Ricochet);

		FActorSpawnParameters SpawnParams;
		SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		AActor* LauncherActor{TestEnv.World->SpawnActor<AActor>(AActor::StaticClass(), FVector(100.0, 0.0, 100.0), FRotator::ZeroRotator, SpawnParams)};
		UProjectileLauncherComponent* Launcher{NewObject<UProjectileLauncherComponent>(LauncherActor, TEXT("BurstRicochetLauncher"))};
		LauncherActor->SetRootComponent(Launcher);
		Launcher->SetWorldLocation(FVector(100.0, 0.0, 100.0));
		Launcher->DefaultConfig = BurstCfg;
		Launcher->BurstCount = 4;
		Launcher->SpreadHalfAngleDeg = 0.0f;
		Launcher->RegisterComponent();

		const TArray<FProjectileHandle> Handles{Launcher->LaunchBurst(GrazingDir, FInstancedStruct{}, 4242)};
		TestEqual(TEXT("LaunchBurst spawned 4 pellets"), Handles.Num(), 4);
		TestEnv.Tick(1.0f / 60.0f);

		TArray<uint32> PelletSeeds;
		for (const FProjectileHandle& H : Handles)
		{
			if (TestEnv.EntityManager->IsEntityActive(H.Entity))
			{
				PelletSeeds.Add(TestEnv.EntityManager->GetFragmentDataChecked<FProjectileRicochetStateFragment>(H.Entity).Seed);
			}
		}
		TestEqual(TEXT("Captured seeds for all 4 pellets"), PelletSeeds.Num(), 4);
		if (PelletSeeds.Num() == 4)
		{
			TestEqual(TEXT("Pellet 0 uses burst seed directly"), PelletSeeds[0], 4242u);
			TestNotEqual(TEXT("Pellet 1 has distinct seed from Pellet 0"), PelletSeeds[1], PelletSeeds[0]);
			TestNotEqual(TEXT("Pellet 2 has distinct seed from Pellet 1"), PelletSeeds[2], PelletSeeds[1]);
			TestNotEqual(TEXT("Pellet 3 has distinct seed from Pellet 2"), PelletSeeds[3], PelletSeeds[2]);
		}
	}

	TestEnv.Subsystem->OnProjectileImpactsBatch.Remove(BatchHandle);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FProjectileBallisticsRicochetSurfaceOverridesTest,
	"GameplayMassProjectile.Ballistics.RicochetSurfaceOverrides",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FProjectileBallisticsRicochetSurfaceOverridesTest::RunTest(const FString& Parameters)
{
	UE::MassProjectile::Tests::FScopedTestWorld TestEnv;
	if (!TestTrue(TEXT("Test world initialized"), TestEnv.Init()))
	{
		return false;
	}

	auto MakePhysMat = [](const TCHAR* Name, EPhysicalSurface Surface) -> UPhysicalMaterial*
	{
		UPhysicalMaterial* Mat{NewObject<UPhysicalMaterial>(
			GetTransientPackage(),
			MakeUniqueObjectName(GetTransientPackage(), UPhysicalMaterial::StaticClass(), Name))};
		Mat->SurfaceType = Surface;
		return Mat;
	};

	UPhysicalMaterial* SteelMat{MakePhysMat(TEXT("Ballistics_RicochetSteelMat"), SurfaceType1)};
	UPhysicalMaterial* MudMat{MakePhysMat(TEXT("Ballistics_RicochetMudMat"), SurfaceType2)};
	UPhysicalMaterial* RockMat{MakePhysMat(TEXT("Ballistics_RicochetRockMat"), SurfaceType3)};

	// Four separated walls along Y, each with front face at X=200.
	AActor* DefaultWall{TestEnv.SpawnBlockingBox(FVector(250.0, 0.0, 100.0), FVector(50.0, 400.0, 300.0))};
	AActor* SteelWall{UE::MassProjectile::BallisticsTests::SpawnBlockingBoxWithPhysMat(TestEnv, FVector(250.0, 2000.0, 100.0), FVector(50.0, 400.0, 300.0), SteelMat)};
	AActor* MudWall{UE::MassProjectile::BallisticsTests::SpawnBlockingBoxWithPhysMat(TestEnv, FVector(250.0, 4000.0, 100.0), FVector(50.0, 400.0, 300.0), MudMat)};
	AActor* RockWall{UE::MassProjectile::BallisticsTests::SpawnBlockingBoxWithPhysMat(TestEnv, FVector(250.0, 6000.0, 100.0), FVector(50.0, 400.0, 300.0), RockMat)};
	TestNotNull(TEXT("DefaultWall spawned"), DefaultWall);
	TestNotNull(TEXT("SteelWall spawned"), SteelWall);
	TestNotNull(TEXT("MudWall spawned"), MudWall);
	TestNotNull(TEXT("RockWall spawned"), RockWall);

	FProjectileCoreConfigSharedFragment CoreConfig;
	CoreConfig.InitialSpeed = 2400.0f;
	CoreConfig.MaxLifetime = 2.0f;
	CoreConfig.MaxRange = 50000.0f;
	CoreConfig.MaxResolveIterationsPerFrame = 4;
	CoreConfig.SkinOffsetCm = 1.0f;

	UMassEntityConfigAsset* Config{UE::MassProjectile::Tests::MakeConfigAsset(TEXT("Ballistics_RicochetSurfaceOverridesCfg"), CoreConfig)};
	UProjectileRicochetTrait* Ricochet{NewObject<UProjectileRicochetTrait>(Config)};
	Ricochet->RicochetConfig.MaxBounces = 2;
	Ricochet->RicochetConfig.MaxGrazingAngleDeg = 30.0f;
	Ricochet->RicochetConfig.SpeedRetention = 0.8f;
	Ricochet->RicochetConfig.RicochetChance = 1.0f;
	Ricochet->RicochetConfig.DirectionSpreadHalfAngleDeg = 0.0f;

	// SurfaceType1 (Steel): wider grazing angle (55 deg) and high speed retention (0.95); inherits chance=1.0 and spread=0.0.
	FProjectileRicochetSurfaceOverride SteelOverride;
	SteelOverride.bOverrideMaxGrazingAngle = true;
	SteelOverride.MaxGrazingAngleDeg = 55.0f;
	SteelOverride.bOverrideSpeedRetention = true;
	SteelOverride.SpeedRetention = 0.95f;
	Ricochet->SurfaceOverrides.Add(SurfaceType1, SteelOverride);

	// SurfaceType2 (Mud): chance=0.0 disables ricochet even at shallow grazing angles.
	FProjectileRicochetSurfaceOverride MudOverride;
	MudOverride.bOverrideRicochetChance = true;
	MudOverride.RicochetChance = 0.0f;
	Ricochet->SurfaceOverrides.Add(SurfaceType2, MudOverride);

	// SurfaceType3 (Rough Rock): adds 20 deg uneven-surface spread and 0.5 speed retention; inherits 30 deg angle and 1.0 chance.
	FProjectileRicochetSurfaceOverride RockOverride;
	RockOverride.bOverrideDirectionSpread = true;
	RockOverride.DirectionSpreadHalfAngleDeg = 20.0f;
	RockOverride.bOverrideSpeedRetention = true;
	RockOverride.SpeedRetention = 0.5f;
	Ricochet->SurfaceOverrides.Add(SurfaceType3, RockOverride);

	Config->GetMutableConfig().AddTrait(*Ricochet);

	TArray<FProjectileImpactEvent> Events;
	FDelegateHandle BatchHandle{TestEnv.Subsystem->OnProjectileImpactsBatch.AddLambda(
		[&](TConstArrayView<FProjectileImpactEvent> InEvents)
		{
			Events.Append(InEvents.GetData(), InEvents.Num());
		})};

	auto FireAndWait = [&](UMassEntityConfigAsset* Cfg, double LaneY, double AngleDeg, uint32 Seed, FVector& OutPostVel) -> FProjectileImpactEvent
	{
		Events.Reset();
		OutPostVel = FVector::ZeroVector;

		const double Rad{FMath::DegreesToRadians(AngleDeg)};
		FProjectileLaunchRequest Req;
		Req.Config = Cfg;
		Req.Origin = FVector(100.0, LaneY, 100.0);
		Req.Direction = FVector(FMath::Sin(Rad), FMath::Cos(Rad), 0.0).GetSafeNormal();
		Req.SpreadSeed = Seed;
		const FProjectileHandle Handle{TestEnv.Subsystem->LaunchProjectile(Req)};

		for (int32 Step{0}; Step < 40 && Events.IsEmpty(); ++Step)
		{
			TestEnv.Tick(1.0f / 60.0f);
		}
		TestEnv.Tick(1.0f / 60.0f);

		if (TestEnv.EntityManager->IsEntityActive(Handle.Entity))
		{
			OutPostVel = FVector(TestEnv.EntityManager->GetFragmentDataChecked<FProjectileKinematicsFragment>(Handle.Entity).Velocity);
		}
		return Events.IsEmpty() ? FProjectileImpactEvent{} : Events[0];
	};

	// 1. 45 deg shot: Default surface (base max 30 deg) terminates; Steel (override 55 deg, 0.95 retention, inherited 0 spread) ricochets cleanly.
	{
		FVector DefaultPostVel{FVector::ZeroVector};
		const FProjectileImpactEvent DefaultEvt{FireAndWait(Config, 0.0, 45.0, 100u, DefaultPostVel)};
		TestEqual(TEXT("Default surface terminates at 45 deg (> 30 deg base)"), DefaultEvt.ImpactType, EProjectileImpactType::TerminalHit);
		TestEqual(TEXT("Default shot hit DefaultWall"), DefaultEvt.Hit.GetActor(), DefaultWall);

		FVector SteelPostVel{FVector::ZeroVector};
		const FProjectileImpactEvent SteelEvt{FireAndWait(Config, 2000.0, 45.0, 100u, SteelPostVel)};
		TestEqual(TEXT("Steel surface ricochets at 45 deg (<= 55 deg override)"), SteelEvt.ImpactType, EProjectileImpactType::Ricocheted);
		TestEqual(TEXT("Steel shot hit SteelWall"), SteelEvt.Hit.GetActor(), SteelWall);
		TestTrue(TEXT("Steel retains overridden 0.95x speed"), FMath::IsNearlyEqual(SteelPostVel.Size(), 2400.0 * 0.95, 5.0));

		const double Rad45{FMath::DegreesToRadians(45.0)};
		const FVector IdealSteelDir{FVector(-FMath::Sin(Rad45), FMath::Cos(Rad45), 0.0).GetSafeNormal()};
		TestTrue(TEXT("Steel inherits 0 deg spread (exact specular reflection)"), SteelPostVel.GetSafeNormal().Equals(IdealSteelDir, 1e-3));
	}

	// 2. 20 deg grazing shot on Mud (override RicochetChance = 0.0): terminates instead of ricocheting.
	{
		FVector MudPostVel{FVector::ZeroVector};
		const FProjectileImpactEvent MudEvt{FireAndWait(Config, 4000.0, 20.0, 200u, MudPostVel)};
		TestEqual(TEXT("Mud surface suppresses ricochet via RicochetChance=0 override"), MudEvt.ImpactType, EProjectileImpactType::TerminalHit);
		TestEqual(TEXT("Mud shot hit MudWall"), MudEvt.Hit.GetActor(), MudWall);
		TestEqual(TEXT("Mud shot BounceCount == 0"), MudEvt.BounceCount, static_cast<uint8>(0));
	}

	// 3. 20 deg grazing shot on Rough Rock (override 20 deg spread & 0.5 speed retention): deterministic spread within cone.
	{
		FVector RockVelA1{FVector::ZeroVector};
		FVector RockVelA2{FVector::ZeroVector};
		FVector RockVelB{FVector::ZeroVector};
		const FProjectileImpactEvent RockEvtA1{FireAndWait(Config, 6000.0, 20.0, 3001u, RockVelA1)};
		const FProjectileImpactEvent RockEvtA2{FireAndWait(Config, 6000.0, 20.0, 3001u, RockVelA2)};
		const FProjectileImpactEvent RockEvtB{FireAndWait(Config, 6000.0, 20.0, 3002u, RockVelB)};

		TestEqual(TEXT("Rock shot ricocheted"), RockEvtA1.ImpactType, EProjectileImpactType::Ricocheted);
		TestEqual(TEXT("Rock shot hit RockWall"), RockEvtA1.Hit.GetActor(), RockWall);
		TestEqual(TEXT("Rock repeat shot ricocheted"), RockEvtA2.ImpactType, EProjectileImpactType::Ricocheted);
		TestEqual(TEXT("Rock second seed ricocheted"), RockEvtB.ImpactType, EProjectileImpactType::Ricocheted);

		TestTrue(TEXT("Rock retains overridden 0.5x speed"), FMath::IsNearlyEqual(RockVelA1.Size(), 2400.0 * 0.5, 5.0));
		TestTrue(TEXT("Rock spread is deterministic for identical seed"), RockVelA1.Equals(RockVelA2, 1e-2));
		TestFalse(TEXT("Rock spread varies across different seeds"), RockVelA1.Equals(RockVelB, 1.0));
		TestTrue(TEXT("Rock deflected velocity stays outgoing (-X)"), RockVelA1.X < 0.0 && RockVelB.X < 0.0);

		const double Rad20{FMath::DegreesToRadians(20.0)};
		const FVector IdealRockDir{FVector(-FMath::Sin(Rad20), FMath::Cos(Rad20), 0.0).GetSafeNormal()};
		const double AngleDeg{FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(RockVelA1.GetSafeNormal(), IdealRockDir), -1.0, 1.0)))};
		TestTrue(TEXT("Rock deflection stays within 20 deg override cone"), AngleDeg <= 20.2);
	}

	// 4. Mass shared-fragment isolation: identical base RicochetConfig with different SurfaceOverrides must NOT alias.
	{
		UMassEntityConfigAsset* CfgAllow{UE::MassProjectile::Tests::MakeConfigAsset(TEXT("Ballistics_RicochetIsoAllowCfg"), CoreConfig)};
		UProjectileRicochetTrait* TraitAllow{NewObject<UProjectileRicochetTrait>(CfgAllow)};
		TraitAllow->RicochetConfig.MaxBounces = 1;
		TraitAllow->RicochetConfig.MaxGrazingAngleDeg = 35.0f;
		TraitAllow->RicochetConfig.RicochetChance = 1.0f;
		FProjectileRicochetSurfaceOverride AllowOverride;
		AllowOverride.bOverrideRicochetChance = true;
		AllowOverride.RicochetChance = 1.0f;
		TraitAllow->SurfaceOverrides.Add(SurfaceType1, AllowOverride);
		CfgAllow->GetMutableConfig().AddTrait(*TraitAllow);

		UMassEntityConfigAsset* CfgBlock{UE::MassProjectile::Tests::MakeConfigAsset(TEXT("Ballistics_RicochetIsoBlockCfg"), CoreConfig)};
		UProjectileRicochetTrait* TraitBlock{NewObject<UProjectileRicochetTrait>(CfgBlock)};
		TraitBlock->RicochetConfig = TraitAllow->RicochetConfig;
		FProjectileRicochetSurfaceOverride BlockOverride;
		BlockOverride.bOverrideRicochetChance = true;
		BlockOverride.RicochetChance = 0.0f;
		TraitBlock->SurfaceOverrides.Add(SurfaceType1, BlockOverride);
		CfgBlock->GetMutableConfig().AddTrait(*TraitBlock);

		FVector UnusedVel{FVector::ZeroVector};
		const FProjectileImpactEvent AllowEvt{FireAndWait(CfgAllow, 2000.0, 20.0, 555u, UnusedVel)};
		const FProjectileImpactEvent BlockEvt{FireAndWait(CfgBlock, 2000.0, 20.0, 555u, UnusedVel)};
		TestEqual(TEXT("Config with Steel chance=1.0 ricochets"), AllowEvt.ImpactType, EProjectileImpactType::Ricocheted);
		TestEqual(TEXT("Config with identical base but Steel chance=0.0 terminates (no shared-fragment aliasing)"), BlockEvt.ImpactType, EProjectileImpactType::TerminalHit);
	}

	TestEnv.Subsystem->OnProjectileImpactsBatch.Remove(BatchHandle);
	return true;
}

#endif // WITH_AUTOMATION_TESTS
