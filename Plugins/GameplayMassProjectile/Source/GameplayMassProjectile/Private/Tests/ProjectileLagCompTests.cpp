#include "Misc/AutomationTest.h"

#if WITH_AUTOMATION_TESTS

#include "Components/SceneComponent.h"
#include "Components/SphereComponent.h"
#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Containers/UnrealString.h"
#include "CoreTypes.h"
#include "Engine/EngineBaseTypes.h"
#include "Engine/EngineTypes.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "MassEntityConfigAsset.h"
#include "MassEntityManager.h"
#include "MassEntityTypes.h"
#include "Math/Quat.h"
#include "Math/Rotator.h"
#include "Math/Transform.h"
#include "Math/UnrealMathUtility.h"
#include "Math/Vector.h"
#include "PhysicsEngine/AggregateGeom.h"
#include "PhysicsEngine/BoxElem.h"
#include "PhysicsEngine/PhysicsAsset.h"
#include "PhysicsEngine/SkeletalBodySetup.h"
#include "PhysicsEngine/SphereElem.h"
#include "PhysicsEngine/SphylElem.h"
#include "ProjectileDetonationTrait.h"
#include "ProjectileFragments.h"
#include "ProjectileLagCompHistory.h"
#include "ProjectileLagCompMath.h"
#include "ProjectileLagCompensatedComponent.h"
#include "ProjectileNetComponent.h"
#include "ProjectileNetConfigRegistry.h"
#include "ProjectileNetTypes.h"
#include "ProjectileStickyTrait.h"
#include "ProjectileTypes.h"
#include "ProjectileWorldSubsystem.h"
#include "Templates/SharedPointer.h"
#include "Tests/ProjectileTestCommon.h"
#include "UObject/NameTypes.h"
#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"

namespace UE::MassProjectile::LagCompTests
{
	static UMassEntityConfigAsset* CreateLagCompConfig(
		const FProjectileCoreConfigSharedFragment& CoreCfg,
		const FProjectileNetConfigSharedFragment& NetCfg,
		const TCHAR* Name,
		const FProjectileDetonationConfigSharedFragment* OptionalDetonation = nullptr,
		const FProjectileStickyConfigSharedFragment* OptionalSticky = nullptr)
	{
		auto* Config{ UE::MassProjectile::Tests::MakeConfigAsset(Name, CoreCfg, NetCfg) };

		if (OptionalDetonation)
		{
			UProjectileDetonationTrait* DetTrait = NewObject<UProjectileDetonationTrait>(Config, TEXT("DetonationTrait"), RF_Transient);
			DetTrait->DetonationConfig = *OptionalDetonation;
			Config->GetMutableConfig().AddTrait(*DetTrait);
		}

		if (OptionalSticky)
		{
			UProjectileStickyTrait* StickyTrait = NewObject<UProjectileStickyTrait>(Config, TEXT("StickyTrait"), RF_Transient);
			StickyTrait->StickyConfig = *OptionalSticky;
			Config->GetMutableConfig().AddTrait(*StickyTrait);
		}

		return Config;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FProjectileLagCompHistoryInterpolationTest,
	"GameplayMassProjectile.LagComp.HistoryInterpolationAndBoundaries",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FProjectileLagCompHistoryInterpolationTest::RunTest(const FString& Parameters)
{
	FProjectileLagCompActorHistory History;
	History.ActorUniqueId = 1001u;
	History.HistorySeconds = 0.5f;
	History.Configure(4, 2);

	TArray<FProjectileLagCompHitboxPose> EmptyOut;
	FVector OutCenter = FVector::ZeroVector;
	float OutRadius = 0.0f;
	FVector OutOrigin = FVector::ZeroVector;
	FVector OutMuzzle = FVector::ZeroVector;
	TestFalse(TEXT("Empty history returns false"), History.SampleAtTime(1.0, OutCenter, OutRadius, OutOrigin, OutMuzzle, nullptr));

	auto MakePoses = [](double BaseX, double YawDeg) -> TArray<FProjectileLagCompHitboxPose>
	{
		TArray<FProjectileLagCompHitboxPose> Poses;
		FProjectileLagCompHitboxPose& SpherePose = Poses.AddDefaulted_GetRef();
		SpherePose.Shape = EProjectileHitboxShape::Sphere;
		SpherePose.BoneName = TEXT("head");
		SpherePose.Radius = 15.0f;
		SpherePose.WorldCenter = FVector(BaseX, 0.0, 180.0);
		SpherePose.WorldRotation = FRotator(0.0, YawDeg, 0.0).Quaternion();
		SpherePose.BoneWorldTransform = FTransform(SpherePose.WorldRotation, SpherePose.WorldCenter);

		FProjectileLagCompHitboxPose& CapPose = Poses.AddDefaulted_GetRef();
		CapPose.Shape = EProjectileHitboxShape::Capsule;
		CapPose.BoneName = TEXT("spine_03");
		CapPose.Radius = 20.0f;
		CapPose.HalfLength = 30.0f;
		CapPose.WorldCenter = FVector(BaseX, 0.0, 120.0);
		CapPose.WorldRotation = FRotator(0.0, YawDeg, 0.0).Quaternion();
		CapPose.BoneWorldTransform = FTransform(CapPose.WorldRotation, CapPose.WorldCenter);
		return Poses;
	};

	History.RecordSample(1.00, FVector(0.0, 0.0, 0.0), FVector(50.0, 0.0, 150.0), MakePoses(0.0, 0.0));
	History.RecordSample(1.10, FVector(100.0, 0.0, 0.0), FVector(150.0, 0.0, 150.0), MakePoses(100.0, 90.0));
	History.RecordSample(1.20, FVector(200.0, 0.0, 0.0), FVector(250.0, 0.0, 150.0), MakePoses(200.0, 180.0));

	// Clamp before oldest.
	TArray<FProjectileLagCompHitboxPose, TInlineAllocator<16>> Poses;
	TestTrue(TEXT("Query before oldest succeeds with clamping"), History.SampleAtTime(0.50, OutCenter, OutRadius, OutOrigin, OutMuzzle, &Poses));
	TestTrue(TEXT("Clamped to oldest ActorOrigin"), OutOrigin.Equals(FVector(0.0, 0.0, 0.0), 0.01));
	TestTrue(TEXT("Clamped to oldest MuzzleOrigin"), OutMuzzle.Equals(FVector(50.0, 0.0, 150.0), 0.01));
	TestEqual(TEXT("Clamped poses count == 2"), Poses.Num(), 2);
	TestTrue(TEXT("Oldest head center"), Poses[0].WorldCenter.Equals(FVector(0.0, 0.0, 180.0), 0.01));

	// Clamp after newest.
	Poses.Reset();
	TestTrue(TEXT("Query after newest succeeds with clamping"), History.SampleAtTime(2.00, OutCenter, OutRadius, OutOrigin, OutMuzzle, &Poses));
	TestTrue(TEXT("Clamped to newest ActorOrigin"), OutOrigin.Equals(FVector(200.0, 0.0, 0.0), 0.01));
	TestTrue(TEXT("Clamped to newest MuzzleOrigin"), OutMuzzle.Equals(FVector(250.0, 0.0, 150.0), 0.01));
	TestTrue(TEXT("Newest head center"), Poses[0].WorldCenter.Equals(FVector(200.0, 0.0, 180.0), 0.01));

	// Midpoint linear + Slerp interpolation at t = 1.05 (midpoint between t=1.00 Yaw=0 and t=1.10 Yaw=90).
	Poses.Reset();
	TestTrue(TEXT("Midpoint interpolation succeeds"), History.SampleAtTime(1.05, OutCenter, OutRadius, OutOrigin, OutMuzzle, &Poses));
	TestTrue(TEXT("Midpoint ActorOrigin == 50"), OutOrigin.Equals(FVector(50.0, 0.0, 0.0), 0.01));
	TestTrue(TEXT("Midpoint MuzzleOrigin == 100"), OutMuzzle.Equals(FVector(100.0, 0.0, 150.0), 0.01));
	TestTrue(TEXT("Midpoint head WorldCenter == 50"), Poses[0].WorldCenter.Equals(FVector(50.0, 0.0, 180.0), 0.01));
	const FQuat ExpectedMidRot = FRotator(0.0, 45.0, 0.0).Quaternion();
	TestTrue(TEXT("Midpoint Slerp matches 45 deg yaw"), FMath::Abs(Poses[0].WorldRotation.AngularDistance(ExpectedMidRot)) < 0.01f);

	// Ring wrap-around overwrite: capacity is 4, record t=1.30 and t=1.40 -> oldest becomes 1.10.
	History.RecordSample(1.30, FVector(300.0, 0.0, 0.0), FVector(350.0, 0.0, 150.0), MakePoses(300.0, 0.0));
	History.RecordSample(1.40, FVector(400.0, 0.0, 0.0), FVector(450.0, 0.0, 150.0), MakePoses(400.0, 0.0));
	TestEqual(TEXT("Ring buffer capped at Capacity=4"), History.SampleCount, 4);

	TestTrue(TEXT("Post-wrap query before new oldest clamps to 1.10"), History.SampleAtTime(1.05, OutCenter, OutRadius, OutOrigin, OutMuzzle, nullptr));
	TestTrue(TEXT("Clamped to overwritten oldest X=100"), OutOrigin.Equals(FVector(100.0, 0.0, 0.0), 0.01));

	History.ResetSamples();
	TestEqual(TEXT("ResetSamples clears count"), History.SampleCount, 0);
	TestFalse(TEXT("SampleAtTime false after ResetSamples"), History.SampleAtTime(1.20, OutCenter, OutRadius, OutOrigin, OutMuzzle, nullptr));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FProjectileLagCompAnalyticNarrowphaseTest,
	"GameplayMassProjectile.LagComp.AnalyticSegmentNarrowphase",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FProjectileLagCompAnalyticNarrowphaseTest::RunTest(const FString& Parameters)
{
	using namespace UE::MassProjectile::LagCompMath;

	// 1. Sphere: hit, exit point, miss, start-inside.
	{
		FProjectileAnalyticHit Hit;
		TestTrue(TEXT("Sphere hit"), IntersectSegmentSphere(FVector(-100.0, 0.0, 0.0), FVector(100.0, 0.0, 0.0), FVector::ZeroVector, 20.0f, Hit));
		TestFalse(TEXT("Sphere hit not start inside"), Hit.bStartInside);
		TestTrue(TEXT("Sphere entry at X=-20"), Hit.EntryPoint.Equals(FVector(-20.0, 0.0, 0.0), 0.05));
		TestTrue(TEXT("Sphere exit at X=+20"), Hit.ExitPoint.Equals(FVector(20.0, 0.0, 0.0), 0.05));
		TestTrue(TEXT("Sphere entry normal -X"), Hit.EntryNormal.Equals(FVector(-1.0, 0.0, 0.0), 0.01));

		TestFalse(TEXT("Sphere miss"), IntersectSegmentSphere(FVector(-100.0, 30.0, 0.0), FVector(100.0, 30.0, 0.0), FVector::ZeroVector, 20.0f, Hit));

		TestTrue(TEXT("Sphere start inside"), IntersectSegmentSphere(FVector(0.0, 0.0, 0.0), FVector(100.0, 0.0, 0.0), FVector::ZeroVector, 20.0f, Hit));
		TestTrue(TEXT("Sphere bStartInside flag true"), Hit.bStartInside);
		TestTrue(TEXT("Sphere start-inside exit at X=+20"), Hit.ExitPoint.Equals(FVector(20.0, 0.0, 0.0), 0.05));
	}

	// 2. Oriented Capsule (rotated 90 deg around Y -> axis lies along X, half-length 40, radius 15 -> span [-55, 55] along X).
	{
		const FQuat CapRot = FRotator(0.0, 0.0, 0.0).Quaternion() * FQuat(FVector::YAxisVector, UE_HALF_PI);
		FProjectileAnalyticHit Hit;
		// Perpendicular sweep across axis at X=30.
		TestTrue(TEXT("Capsule hit"), IntersectSegmentCapsule(FVector(30.0, -50.0, 0.0), FVector(30.0, 50.0, 0.0), FVector::ZeroVector, CapRot, 15.0f, 40.0f, Hit));
		TestFalse(TEXT("Capsule hit not start inside"), Hit.bStartInside);
		TestTrue(TEXT("Capsule entry at Y=-15"), FMath::IsNearlyEqual(Hit.EntryPoint.Y, -15.0, 0.1));
		TestTrue(TEXT("Capsule exit at Y=+15"), FMath::IsNearlyEqual(Hit.ExitPoint.Y, 15.0, 0.1));

		// End-cap hit near X=50.
		TestTrue(TEXT("Capsule end-cap hit"), IntersectSegmentCapsule(FVector(50.0, -50.0, 0.0), FVector(50.0, 50.0, 0.0), FVector::ZeroVector, CapRot, 15.0f, 40.0f, Hit));

		// Miss beyond end-cap (X=60, radius=15, halfLength=40 -> max X=55).
		TestFalse(TEXT("Capsule miss beyond cap"), IntersectSegmentCapsule(FVector(60.0, -50.0, 0.0), FVector(60.0, 50.0, 0.0), FVector::ZeroVector, CapRot, 15.0f, 40.0f, Hit));

		// Start inside capsule.
		TestTrue(TEXT("Capsule start inside"), IntersectSegmentCapsule(FVector(20.0, 0.0, 0.0), FVector(20.0, 50.0, 0.0), FVector::ZeroVector, CapRot, 15.0f, 40.0f, Hit));
		TestTrue(TEXT("Capsule bStartInside flag true"), Hit.bStartInside);
		TestTrue(TEXT("Capsule start-inside exit at Y=+15"), FMath::IsNearlyEqual(Hit.ExitPoint.Y, 15.0, 0.1));
	}

	// 3. Oriented Box (45-deg yaw, half extents 20x10x30).
	{
		const FQuat BoxRot = FRotator(0.0, 45.0, 0.0).Quaternion();
		const FVector HalfExtents(20.0, 10.0, 30.0);
		FProjectileAnalyticHit Hit;

		// Along local X axis in world space: dir = (cos45, sin45, 0) hits +/-20 faces.
		const FVector AxisDir = BoxRot.RotateVector(FVector::ForwardVector);
		TestTrue(TEXT("OBB hit along rotated local X"), IntersectSegmentBox(-AxisDir * 50.0, AxisDir * 50.0, FVector::ZeroVector, BoxRot, HalfExtents, Hit));
		TestFalse(TEXT("OBB hit not start inside"), Hit.bStartInside);
		TestTrue(TEXT("OBB thickness equals 40cm"), FMath::IsNearlyEqual(FVector::Dist(Hit.EntryPoint, Hit.ExitPoint), 40.0, 0.1));

		// Miss above Z half-extent (Z=35 > 30).
		TestFalse(TEXT("OBB miss above Z"), IntersectSegmentBox(FVector(-50.0, 0.0, 35.0), FVector(50.0, 0.0, 35.0), FVector::ZeroVector, BoxRot, HalfExtents, Hit));

		// Start inside box.
		TestTrue(TEXT("OBB start inside"), IntersectSegmentBox(FVector::ZeroVector, AxisDir * 50.0, FVector::ZeroVector, BoxRot, HalfExtents, Hit));
		TestTrue(TEXT("OBB bStartInside flag true"), Hit.bStartInside);
		TestTrue(TEXT("OBB exit at +20 along local X"), FMath::IsNearlyEqual(FVector::Dist(FVector::ZeroVector, Hit.ExitPoint), 20.0, 0.1));
	}

	// 4. Closest point queries.
	{
		const FVector SpherePt = ClosestPointOnSphere(FVector(50.0, 0.0, 0.0), FVector::ZeroVector, 15.0f);
		TestTrue(TEXT("ClosestPointOnSphere clamped to surface"), SpherePt.Equals(FVector(15.0, 0.0, 0.0), 0.01));

		const FVector InsideBoxPt = ClosestPointOnBox(FVector(5.0, 2.0, -3.0), FVector::ZeroVector, FQuat::Identity, FVector(20.0, 10.0, 30.0));
		TestTrue(TEXT("ClosestPointOnBox inside returns point itself"), InsideBoxPt.Equals(FVector(5.0, 2.0, -3.0), 0.01));

		const FVector CapsulePt = ClosestPointOnCapsule(FVector(0.0, 50.0, 20.0), FVector::ZeroVector, FQuat::Identity, 10.0f, 30.0f);
		TestTrue(TEXT("ClosestPointOnCapsule clamped radially"), CapsulePt.Equals(FVector(0.0, 10.0, 20.0), 0.01));
	}

	// 5. PhysicsAsset auto-generation (verifies full box dimensions -> half-extents conversion).
	{
		UPhysicsAsset* PhysAsset = NewObject<UPhysicsAsset>(GetTransientPackage(), TEXT("LagCompTestPhysAsset"), RF_Transient);
		USkeletalBodySetup* Body = NewObject<USkeletalBodySetup>(PhysAsset, TEXT("HeadBody"), RF_Transient);
		Body->BoneName = TEXT("head");

		FKSphereElem SphereElem;
		SphereElem.Center = FVector(0.0, 0.0, 10.0);
		SphereElem.Radius = 12.5f;
		Body->AggGeom.SphereElems.Add(SphereElem);

		FKSphylElem SphylElem;
		SphylElem.Center = FVector(0.0, 0.0, -20.0);
		SphylElem.Rotation = FRotator(0.0, 0.0, 0.0);
		SphylElem.Radius = 14.0f;
		SphylElem.Length = 40.0f;
		Body->AggGeom.SphylElems.Add(SphylElem);

		FKBoxElem BoxElem;
		BoxElem.Center = FVector(5.0, -5.0, 0.0);
		BoxElem.Rotation = FRotator(0.0, 30.0, 0.0);
		BoxElem.X = 20.0f;
		BoxElem.Y = 40.0f;
		BoxElem.Z = 60.0f;
		Body->AggGeom.BoxElems.Add(BoxElem);

		PhysAsset->SkeletalBodySetups.Add(Body);

		UProjectileLagCompensatedComponent* Comp = NewObject<UProjectileLagCompensatedComponent>(GetTransientPackage(), TEXT("LagCompGenComp"), RF_Transient);
		const int32 NumGenerated = Comp->PopulateHitboxesFromPhysicsAsset(PhysAsset);
		TestEqual(TEXT("Generated 3 hitboxes from PhysicsAsset"), NumGenerated, 3);

		if (Comp->Hitboxes.Num() == 3)
		{
			TestEqual(TEXT("Hitbox 0 Sphere"), Comp->Hitboxes[0].Shape, EProjectileHitboxShape::Sphere);
			TestEqual(TEXT("Hitbox 0 BoneName head"), Comp->Hitboxes[0].BoneName, FName(TEXT("head")));
			TestTrue(TEXT("Hitbox 0 Radius 12.5"), FMath::IsNearlyEqual(Comp->Hitboxes[0].Radius, 12.5f, 0.01f));

			TestEqual(TEXT("Hitbox 1 Capsule"), Comp->Hitboxes[1].Shape, EProjectileHitboxShape::Capsule);
			TestTrue(TEXT("Hitbox 1 Radius 14"), FMath::IsNearlyEqual(Comp->Hitboxes[1].Radius, 14.0f, 0.01f));
			TestTrue(TEXT("Hitbox 1 HalfLength 20"), FMath::IsNearlyEqual(Comp->Hitboxes[1].HalfLength, 20.0f, 0.01f));

			TestEqual(TEXT("Hitbox 2 Box"), Comp->Hitboxes[2].Shape, EProjectileHitboxShape::Box);
			TestTrue(TEXT("Hitbox 2 HalfExtents (10,20,30)"), Comp->Hitboxes[2].HalfExtents.Equals(FVector(10.0, 20.0, 30.0), 0.01));
		}
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FProjectileLagCompRewindModesTest,
	"GameplayMassProjectile.LagComp.RewindModesDecayAndMaxClamp",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FProjectileLagCompRewindModesTest::RunTest(const FString& Parameters)
{
	using namespace UE::MassProjectile::LagCompMath;

	const float InitialRewind = 0.20f;
	const float DecayDuration = 0.40f;

	// None
	TestEqual(TEXT("None returns 0 on catch-up"), ComputeRewindSeconds(ELagCompMode::None, InitialRewind, DecayDuration, 0.0f, true), 0.0f);
	TestEqual(TEXT("None returns 0 post catch-up"), ComputeRewindSeconds(ELagCompMode::None, InitialRewind, DecayDuration, 0.1f, false), 0.0f);

	// CatchUpOnly
	TestEqual(TEXT("CatchUpOnly full rewind on catch-up"), ComputeRewindSeconds(ELagCompMode::CatchUpOnly, InitialRewind, DecayDuration, 0.0f, true), InitialRewind);
	TestEqual(TEXT("CatchUpOnly 0 after catch-up"), ComputeRewindSeconds(ELagCompMode::CatchUpOnly, InitialRewind, DecayDuration, 0.05f, false), 0.0f);

	// Decay
	TestTrue(TEXT("Decay at age=0 equals full rewind"), FMath::IsNearlyEqual(ComputeRewindSeconds(ELagCompMode::Decay, InitialRewind, DecayDuration, 0.0f, false), 0.20f, 0.001f));
	TestTrue(TEXT("Decay at midpoint equals 50%"), FMath::IsNearlyEqual(ComputeRewindSeconds(ELagCompMode::Decay, InitialRewind, DecayDuration, 0.20f, false), 0.10f, 0.001f));
	TestEqual(TEXT("Decay at >=DecayDuration equals 0"), ComputeRewindSeconds(ELagCompMode::Decay, InitialRewind, DecayDuration, 0.50f, false), 0.0f);

	// FullFlight
	TestEqual(TEXT("FullFlight maintains rewind throughout flight"), ComputeRewindSeconds(ELagCompMode::FullFlight, InitialRewind, DecayDuration, 2.5f, false), InitialRewind);

	// Integration test for MaxRewind clamp on PlayerRttSeconds + ProxyInterpDelay via NetComponent.
	UE::MassProjectile::Tests::FScopedTestWorld WorldCtx;
	if (!WorldCtx.Init(NM_DedicatedServer))
	{
		AddError(TEXT("Failed to initialize LagComp test world."));
		return false;
	}

	TSharedPtr<UE::MassProjectile::Tests::FMockNetClock> MockClock = MakeShared<UE::MassProjectile::Tests::FMockNetClock>();
	MockClock->CurrentServerTime = 5.0;
	MockClock->PlayerRttSeconds = 0.600f; // Excessive RTT + ProxyInterpDelay should clamp to MaxRewind=0.25s.
	WorldCtx.Subsystem->SetNetClock(MockClock);

	FProjectileCoreConfigSharedFragment CoreCfg;
	CoreCfg.InitialSpeed = 2000.0f;
	FProjectileNetConfigSharedFragment NetCfg;
	NetCfg.LagCompMode = ELagCompMode::FullFlight;
	NetCfg.MaxRewind = 0.25f;
	NetCfg.ProxyInterpDelay = 0.05f;
	NetCfg.MaxOriginErrorCm = 1000.0f;

	UMassEntityConfigAsset* Cfg = UE::MassProjectile::LagCompTests::CreateLagCompConfig(CoreCfg, NetCfg, TEXT("LagCompClampConfig"));
	UProjectileNetConfigRegistry* Registry = UProjectileNetConfigRegistry::GetMutableDefaultRegistry();
	const uint16 ConfigIdx = Registry->RegisterTransientConfigForTests(Cfg);

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AActor* ShooterActor = WorldCtx.World->SpawnActor<AActor>(AActor::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams);
	UProjectileNetComponent* NetComp = NewObject<UProjectileNetComponent>(ShooterActor, TEXT("NetComp"));
	NetComp->RegisterComponent();

	FProjectileNetLaunch Launch;
	Launch.PredictionId = 77;
	Launch.ConfigIndex = ConfigIdx;
	Launch.Origin = FVector::ZeroVector;
	Launch.Direction = FVector::ForwardVector;
	Launch.FireServerTime = 5.0;

	NetComp->HandleServerLaunchProjectiles(MakeArrayView(&Launch, 1));
	WorldCtx.Tick(1.0f / 60.0f);

	const FProjectileHandle AuthHandle = WorldCtx.Subsystem->GetHandleByPredictionIdUInt(77);
	TestTrue(TEXT("Server spawned authoritative handle"), AuthHandle.IsValid() && AuthHandle.Entity.IsSet());
	if (AuthHandle.Entity.IsSet())
	{
		const FProjectileNetFragment* NetFrag = WorldCtx.EntityManager->GetFragmentDataPtr<FProjectileNetFragment>(AuthHandle.Entity);
		TestNotNull(TEXT("Entity has FProjectileNetFragment"), NetFrag);
		if (NetFrag)
		{
			TestTrue(TEXT("InitialRewindMs clamped at MaxRewind (250 ms)"), FMath::IsNearlyEqual(NetFrag->InitialRewindMs, 250.0f, 0.1f));
		}
	}

	Registry->ClearTransientConfigsForTests();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FProjectileLagCompStrafingTargetTest,
	"GameplayMassProjectile.LagComp.StrafingTargetAndOriginValidation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FProjectileLagCompStrafingTargetTest::RunTest(const FString& Parameters)
{
	UE::MassProjectile::Tests::FScopedTestWorld WorldCtx;
	if (!WorldCtx.Init(NM_DedicatedServer))
	{
		AddError(TEXT("Failed to initialize LagComp strafing test world."));
		return false;
	}

	TSharedPtr<UE::MassProjectile::Tests::FMockNetClock> MockClock = MakeShared<UE::MassProjectile::Tests::FMockNetClock>();
	MockClock->CurrentServerTime = 1.0;
	MockClock->PlayerRttSeconds = 0.150f;
	WorldCtx.Subsystem->SetNetClock(MockClock);

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	// Spawn strafing target with 25 cm sphere physics + lag-comp hitbox.
	AActor* TargetActor = WorldCtx.World->SpawnActor<AActor>(AActor::StaticClass(), FVector(500.0, 0.0, 100.0), FRotator::ZeroRotator, SpawnParams);
	USphereComponent* TargetSphere = NewObject<USphereComponent>(TargetActor, TEXT("TargetSphere"));
	TargetSphere->InitSphereRadius(25.0f);
	TargetSphere->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	TargetSphere->SetCollisionObjectType(ECC_Pawn);
	TargetSphere->SetCollisionResponseToAllChannels(ECR_Block);
	TargetActor->SetRootComponent(TargetSphere);
	TargetSphere->SetWorldLocation(FVector(500.0, 0.0, 100.0));
	TargetSphere->RegisterComponent();

	UProjectileLagCompensatedComponent* TargetLagComp = NewObject<UProjectileLagCompensatedComponent>(TargetActor, TEXT("TargetLagComp"));
	TargetLagComp->bAutoPopulateFromPhysicsAsset = false;
	TargetLagComp->HistorySeconds = 1.0f;
	FProjectileHitboxDesc TargetBox;
	TargetBox.Shape = EProjectileHitboxShape::Sphere;
	TargetBox.BoneName = NAME_None;
	TargetBox.Radius = 25.0f;
	TargetLagComp->Hitboxes.Add(TargetBox);
	TargetLagComp->RegisterComponent();

	// Spawn strafing shooter with lag-comp history + NetComponent for origin validation.
	AActor* ShooterActor = WorldCtx.World->SpawnActor<AActor>(AActor::StaticClass(), FVector(0.0, 0.0, 100.0), FRotator::ZeroRotator, SpawnParams);
	USceneComponent* ShooterRoot = NewObject<USceneComponent>(ShooterActor, TEXT("ShooterRoot"));
	ShooterActor->SetRootComponent(ShooterRoot);
	ShooterRoot->SetWorldLocation(FVector(0.0, 0.0, 100.0));
	ShooterRoot->RegisterComponent();

	UProjectileLagCompensatedComponent* ShooterLagComp = NewObject<UProjectileLagCompensatedComponent>(ShooterActor, TEXT("ShooterLagComp"));
	ShooterLagComp->bAutoPopulateFromPhysicsAsset = false;
	ShooterLagComp->HistorySeconds = 1.0f;
	FProjectileHitboxDesc ShooterBox;
	ShooterBox.Shape = EProjectileHitboxShape::Sphere;
	ShooterBox.Radius = 20.0f;
	ShooterLagComp->Hitboxes.Add(ShooterBox);
	ShooterLagComp->RegisterComponent();

	UProjectileNetComponent* NetComp = NewObject<UProjectileNetComponent>(ShooterActor, TEXT("ShooterNetComp"));
	NetComp->RegisterComponent();

	TestEqual(TEXT("Both lag comp components registered"), WorldCtx.Subsystem->GetRegisteredLagCompComponentCount(), 2);

	// Advance 18 frames @ 60Hz (0.30s) strafing both shooter & target at 1000 cm/s along +Y.
	const float StepDt = 1.0f / 60.0f;
	const double StrafeSpeedY = 1000.0;
	for (int32 Frame = 0; Frame <= 18; ++Frame)
	{
		const double Elapsed = static_cast<double>(Frame) * static_cast<double>(StepDt);
		MockClock->CurrentServerTime = 1.0 + Elapsed;
		const double PosY = StrafeSpeedY * Elapsed;
		TargetActor->SetActorLocation(FVector(500.0, PosY, 100.0));
		ShooterActor->SetActorLocation(FVector(0.0, PosY, 100.0));
		WorldCtx.Tick(StepDt);
	}

	const double ServerNow = MockClock->CurrentServerTime; // ~1.30s
	const double RewindSec = 0.150;
	const double RewoundTime = ServerNow - RewindSec;     // ~1.15s

	FVector RewoundShooterOrigin = FVector::ZeroVector;
	FVector RewoundTargetOrigin = FVector::ZeroVector;
	TestTrue(TEXT("Query shooter rewound origin succeeds"), WorldCtx.Subsystem->QueryLagCompActorOriginAtTime(ShooterActor->GetUniqueID(), RewoundTime, RewoundShooterOrigin));
	TestTrue(TEXT("Query target rewound origin succeeds"), WorldCtx.Subsystem->QueryLagCompActorOriginAtTime(TargetActor->GetUniqueID(), RewoundTime, RewoundTargetOrigin));

	// Current positions are ~150 cm ahead of rewound positions along +Y (far larger than 25 cm hitbox radius).
	TestTrue(TEXT("Target moved >= 140 cm from rewound Y"), (TargetActor->GetActorLocation().Y - RewoundTargetOrigin.Y) > 140.0);

	// Register configs for: (A) fast lag-comp hit, (B) lag-comp detonation, (C) lag-comp sticky hit.
	FProjectileCoreConfigSharedFragment BulletCore;
	BulletCore.InitialSpeed = 60000.0f;
	BulletCore.MaxLifetime = 0.5f;
	BulletCore.MaxRange = 5000.0f;

	FProjectileNetConfigSharedFragment NetCfg;
	NetCfg.LagCompMode = ELagCompMode::FullFlight;
	NetCfg.MaxRewind = 0.25f;
	NetCfg.ProxyInterpDelay = 0.0f;
	NetCfg.MaxCatchUp = 0.25f;
	NetCfg.MaxOriginErrorCm = 30.0f;
	NetCfg.MinFireInterval = 0.01f;
	NetCfg.BurstBudget = 8;

	UMassEntityConfigAsset* BulletCfg = UE::MassProjectile::LagCompTests::CreateLagCompConfig(BulletCore, NetCfg, TEXT("LagCompBulletConfig"));

	FProjectileCoreConfigSharedFragment DetCore = BulletCore;
	DetCore.InitialSpeed = 60000.0f;
	FProjectileDetonationConfigSharedFragment DetCfg;
	DetCfg.ExplosionRadius = 40.0f;
	DetCfg.bRequireLineOfSight = false;
	DetCfg.bDetonateOnTerminalImpact = true;
	DetCfg.bLagCompensateDetonation = true;
	UMassEntityConfigAsset* DetAsset = UE::MassProjectile::LagCompTests::CreateLagCompConfig(DetCore, NetCfg, TEXT("LagCompDetConfig"), &DetCfg);

	FProjectileCoreConfigSharedFragment StickyCore = BulletCore;
	FProjectileStickyConfigSharedFragment StickyCfg;
	StickyCfg.bStickToMovingActors = true;
	StickyCfg.MaxStuckLifetime = 1.0f;
	StickyCfg.StickableSurfaceMask = ~0ULL;
	UMassEntityConfigAsset* StickyAsset = UE::MassProjectile::LagCompTests::CreateLagCompConfig(StickyCore, NetCfg, TEXT("LagCompStickyConfig"), nullptr, &StickyCfg);

	UProjectileNetConfigRegistry* Registry = UProjectileNetConfigRegistry::GetMutableDefaultRegistry();
	const uint16 BulletCfgIdx = Registry->RegisterTransientConfigForTests(BulletCfg);

	// 1. Shooter-origin validation: reject launch from current far-ahead origin when FireServerTime = RewoundTime, accept from rewound origin.
	FProjectileNetLaunch RejectedLaunch;
	RejectedLaunch.PredictionId = 101;
	RejectedLaunch.ConfigIndex = BulletCfgIdx;
	RejectedLaunch.Origin = ShooterActor->GetActorLocation(); // ~150 cm away from rewound origin > MaxOriginErrorCm (30 cm)
	RejectedLaunch.Direction = FVector::ForwardVector;
	RejectedLaunch.FireServerTime = RewoundTime;
	NetComp->HandleServerLaunchProjectiles(MakeArrayView(&RejectedLaunch, 1));
	TestFalse(TEXT("Current (un-rewound) shooter origin rejected against FireServerTime when error > MaxOriginErrorCm"),
		WorldCtx.Subsystem->GetHandleByPredictionIdUInt(101).IsValid());

	int32 TerminalHitCount = 0;
	bool bTerminalFromHitbox = false;
	AActor* HitActorPtr = nullptr;
	FVector HitImpactPoint = FVector::ZeroVector;
	int32 StuckCount = 0;
	bool bStuckFromHitbox = false;
	FProjectileHandle StickyHandle;

	WorldCtx.Subsystem->OnAnyProjectileImpactNative.AddLambda([&](const FProjectileImpactEvent& Event)
	{
		if (Event.ImpactType == EProjectileImpactType::TerminalHit)
		{
			++TerminalHitCount;
			bTerminalFromHitbox = Event.bFromHitbox;
			HitActorPtr = Event.Hit.GetActor();
			HitImpactPoint = FVector(Event.Hit.ImpactPoint);
		}
		else if (Event.ImpactType == EProjectileImpactType::Stuck)
		{
			++StuckCount;
			bStuckFromHitbox = Event.bFromHitbox;
			StickyHandle = Event.Handle;
		}
	});

	int32 DetonationEvents = 0;
	int32 DetonationTargets = 0;
	AActor* DetTargetActor = nullptr;
	WorldCtx.Subsystem->OnAnyProjectileDetonationNative.AddLambda([&](const FProjectileDetonationEvent& Event)
	{
		++DetonationEvents;
		DetonationTargets += Event.Targets.Num();
		if (Event.Targets.Num() > 0)
		{
			DetTargetActor = Event.Targets[0].Hit.GetActor();
		}
	});

	// Accepted launch via HandleServerLaunchProjectiles targeting RewoundTargetOrigin!
	const FVector AimAtRewound = (RewoundTargetOrigin - RewoundShooterOrigin).GetSafeNormal();
	FProjectileNetLaunch AcceptedLaunch;
	AcceptedLaunch.PredictionId = 102;
	AcceptedLaunch.ConfigIndex = BulletCfgIdx;
	AcceptedLaunch.Origin = RewoundShooterOrigin;
	AcceptedLaunch.Direction = AimAtRewound;
	AcceptedLaunch.FireServerTime = RewoundTime;
	NetComp->HandleServerLaunchProjectiles(MakeArrayView(&AcceptedLaunch, 1));

	const FProjectileHandle AcceptedHandle = WorldCtx.Subsystem->GetHandleByPredictionIdUInt(102);
	TestTrue(TEXT("Rewound shooter origin accepted"), AcceptedHandle.IsValid());

	// Advance time + 1 frame so simulation traces from rewound shooter -> rewound target while target physics sphere has moved far away.
	MockClock->CurrentServerTime += StepDt;
	WorldCtx.Tick(StepDt);

	TestEqual(TEXT("Strafing target hit once via lag compensation"), TerminalHitCount, 1);
	TestTrue(TEXT("Hit came from analytic hitbox"), bTerminalFromHitbox);
	TestEqual(TEXT("Hit actor matches TargetActor"), HitActorPtr, TargetActor);
	const double HitDistFromRewoundCenter = FVector::Dist(HitImpactPoint, RewoundTargetOrigin);
	TestTrue(TEXT("Hit point lies within 1 hitbox radius (25 cm) of rewound target center"), HitDistFromRewoundCenter <= 25.5);

	// 2. Lag-compensated radial detonation hitting rewound target at QueryTime even though target's current location is far away (> 40 cm ExplosionRadius).
	{
		MockClock->CurrentServerTime += StepDt;
		FVector DetRewoundTarget = FVector::ZeroVector;
		TestTrue(TEXT("Query rewound target for detonation tick"),
			WorldCtx.Subsystem->QueryLagCompActorOriginAtTime(TargetActor->GetUniqueID(), MockClock->CurrentServerTime - RewindSec, DetRewoundTarget));

		FProjectileLaunchRequest DetReq;
		DetReq.Config = DetAsset;
		DetReq.Origin = DetRewoundTarget + FVector(-50.0, 0.0, 0.0);
		DetReq.Direction = FVector::ForwardVector;
		DetReq.Instigator = ShooterActor;
		DetReq.ActorsToIgnore.Add(ShooterActor);

		const FProjectileHandle DetHandle = WorldCtx.Subsystem->LaunchAuthoritativeNetworkedProjectile(
			DetReq,
			WorldCtx.Subsystem->AllocateNetworkId(),
			0,
			0.0f,
			static_cast<float>(RewindSec * 1000.0),
			0);
		TestTrue(TEXT("Detonation projectile launched"), DetHandle.IsValid());

		WorldCtx.Tick(StepDt);
		TestEqual(TEXT("Detonation event fired"), DetonationEvents, 1);
		TestEqual(TEXT("Lag-compensated detonation overlapped rewound target (outside live physics sphere)"), DetonationTargets, 1);
		TestEqual(TEXT("Lag-compensated detonation target matches TargetActor"), DetTargetActor, TargetActor);
	}

	// 3. Rewound sticky attachment uses RewoundBoneTransform so relative offset stays fixed on TargetActor instead of jumping.
	{
		MockClock->CurrentServerTime += StepDt;
		FVector StickyRewoundTarget = FVector::ZeroVector;
		TestTrue(TEXT("Query rewound target for sticky tick"),
			WorldCtx.Subsystem->QueryLagCompActorOriginAtTime(TargetActor->GetUniqueID(), MockClock->CurrentServerTime - RewindSec, StickyRewoundTarget));

		FProjectileLaunchRequest StickyReq;
		StickyReq.Config = StickyAsset;
		StickyReq.Origin = StickyRewoundTarget + FVector(-50.0, 0.0, 0.0);
		StickyReq.Direction = FVector::ForwardVector;
		StickyReq.Instigator = ShooterActor;
		StickyReq.ActorsToIgnore.Add(ShooterActor);

		TestTrue(TEXT("Authoritative projectile launched"), WorldCtx.Subsystem->LaunchAuthoritativeNetworkedProjectile(
			StickyReq,
			WorldCtx.Subsystem->AllocateNetworkId(),
			0,
			0.0f,
			static_cast<float>(RewindSec * 1000.0),
			0).IsValid());

		WorldCtx.Tick(StepDt);
		TestEqual(TEXT("Sticky hit fired"), StuckCount, 1);
		TestTrue(TEXT("Sticky hit came from hitbox"), bStuckFromHitbox);

		if (StickyHandle.Entity.IsSet() && WorldCtx.EntityManager->IsEntityActive(StickyHandle.Entity))
		{
			const FProjectileKinematicsFragment* KinBeforeMove = WorldCtx.EntityManager->GetFragmentDataPtr<FProjectileKinematicsFragment>(StickyHandle.Entity);
			const FVector LocBeforeMove = KinBeforeMove ? KinBeforeMove->Location : FVector::ZeroVector;

			const FVector DeltaMove(100.0, 25.0, 0.0);
			MockClock->CurrentServerTime += StepDt;
			TargetActor->SetActorLocation(TargetActor->GetActorLocation() + DeltaMove);
			WorldCtx.Tick(StepDt);

			if (WorldCtx.EntityManager->IsEntityActive(StickyHandle.Entity))
			{
				const FProjectileKinematicsFragment* KinAfterMove = WorldCtx.EntityManager->GetFragmentDataPtr<FProjectileKinematicsFragment>(StickyHandle.Entity);
				const FVector LocAfterMove = KinAfterMove ? KinAfterMove->Location : FVector::ZeroVector;
				TestTrue(TEXT("Stuck projectile follows TargetActor translation via rewound bone offset"),
					(LocAfterMove - LocBeforeMove).Equals(DeltaMove, 2.0));
			}
		}
	}

	// Allow all projectiles (including sticky lifetime 1.0s) to expire cleanly.
	for (int32 CleanupTick = 0; CleanupTick < 75; ++CleanupTick)
	{
		MockClock->CurrentServerTime += StepDt;
		WorldCtx.Tick(StepDt);
	}

	TestEqual(TEXT("No leaked contexts after LagComp test"), WorldCtx.Subsystem->GetActiveContextCount(), 0u);
	Registry->ClearTransientConfigsForTests();
	return true;
}

#endif // WITH_AUTOMATION_TESTS
