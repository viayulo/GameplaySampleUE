#include "Misc/AutomationTest.h"

#if WITH_AUTOMATION_TESTS

#include "Async/Async.h"
#include "Containers/ArrayView.h"
#include "Containers/UnrealString.h"
#include "CoreTypes.h"
#include "GameFramework/Actor.h"
#include "MassEntityConfigAsset.h"
#include "MassEntityManager.h"
#include "Math/Vector.h"
#include "ProjectileCommands.h"
#include "ProjectileFragments.h"
#include "ProjectileGuidanceTrait.h"
#include "ProjectileTypes.h"
#include "ProjectileWorldSubsystem.h"
#include "StructUtils/InstancedStruct.h"
#include "Tests/ProjectileTestCommon.h"
#include "UObject/UObjectGlobals.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FProjectileGuidanceStaleChannelTest,
	"GameplayMassProjectile.Guidance.StaleChannelAndLockLoss",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FProjectileGuidanceStaleChannelTest::RunTest(const FString& Parameters)
{
	UE::MassProjectile::Tests::FScopedTestWorld TestEnv;
	if (!TestTrue(TEXT("Test world initialized"), TestEnv.Init())) { return false; }

	const uint32 ChannelId = TestEnv.Subsystem->AcquireGuidanceChannel(FVector(2000.0, 2000.0, 500.0));
	TestTrue(TEXT("ChannelId valid"), ChannelId != 0);

	FProjectileCoreConfigSharedFragment CoreConfig;
	CoreConfig.InitialSpeed = 2000.0f;
	CoreConfig.MaxLifetime = 5.0f;

	UMassEntityConfigAsset* DropConfig = UE::MassProjectile::Tests::MakeConfigAsset(TEXT("Guide_DropConfig"), CoreConfig);
	UProjectileGuidanceTrait* DropGuide = NewObject<UProjectileGuidanceTrait>(DropConfig);
	DropGuide->GuidanceConfig.GuidanceLaw = EProjectileGuidanceLaw::PurePursuit;
	DropGuide->GuidanceConfig.TurnRateDegPerSec = 180.0f;
	DropGuide->GuidanceConfig.LockLossPolicy = EProjectileLockLossPolicy::DropToNone;
	DropConfig->GetMutableConfig().AddTrait(*DropGuide);

	UMassEntityConfigAsset* HoldConfig = UE::MassProjectile::Tests::MakeConfigAsset(TEXT("Guide_HoldConfig"), CoreConfig);
	UProjectileGuidanceTrait* HoldGuide = NewObject<UProjectileGuidanceTrait>(HoldConfig);
	HoldGuide->GuidanceConfig.GuidanceLaw = EProjectileGuidanceLaw::PurePursuit;
	HoldGuide->GuidanceConfig.TurnRateDegPerSec = 180.0f;
	HoldGuide->GuidanceConfig.LockLossPolicy = EProjectileLockLossPolicy::HoldLastLocation;
	HoldConfig->GetMutableConfig().AddTrait(*HoldGuide);

	FProjectileLaunchRequest Req;
	Req.Origin = FVector(0.0, 0.0, 500.0);
	Req.Direction = FVector::ForwardVector;
	Req.InitialGuidanceMode = EProjectileGuidanceMode::SharedChannel;
	Req.GuidanceChannelId = ChannelId;

	Req.Config = DropConfig;
	const FProjectileHandle DropHandle = TestEnv.Subsystem->LaunchProjectile(Req);

	Req.Config = HoldConfig;
	const FProjectileHandle HoldHandle = TestEnv.Subsystem->LaunchProjectile(Req);

	TestEnv.Tick(1.0f / 60.0f);
	TestEnv.Subsystem->ReleaseGuidanceChannel(ChannelId);
	const uint32 NewChannelId = TestEnv.Subsystem->AcquireGuidanceChannel(FVector(-5000.0, -5000.0, 500.0));
	TestTrue(TEXT("Reused channel has new generation ID"), NewChannelId != ChannelId);

	for (int32 i = 0; i < 15; ++i)
	{
		TestEnv.Tick(1.0f / 60.0f);
	}

	const FProjectileGuidanceStateFragment& DropState = TestEnv.EntityManager->GetFragmentDataChecked<FProjectileGuidanceStateFragment>(DropHandle.Entity);
	const FProjectileGuidanceStateFragment& HoldState = TestEnv.EntityManager->GetFragmentDataChecked<FProjectileGuidanceStateFragment>(HoldHandle.Entity);

	TestEqual(TEXT("Stale channel DropToNone switched mode to None"), DropState.Mode, EProjectileGuidanceMode::None);
	TestEqual(TEXT("Stale channel HoldLastLocation switched mode to WorldLocation"), HoldState.Mode, EProjectileGuidanceMode::WorldLocation);
	TestTrue(TEXT("HoldLastLocation kept previous valid target (not overwritten by new generation)"),
		HoldState.TargetLocation.Equals(FVector(2000.0, 2000.0, 500.0), 1.0));

	TFuture<void> WorkerPush = Async(EAsyncExecution::ThreadPool, [Subsystem = TestEnv.Subsystem, DropHandle, HoldHandle]()
	{
		FProjectileCommand Cmd1;
		Cmd1.TargetHandle = DropHandle;
		Cmd1.Payload = FInstancedStruct::Make<FProjectileCmd_Destroy>();
		Subsystem->QueueCommand(Cmd1);

		FProjectileCommand Cmd2;
		Cmd2.TargetHandle = HoldHandle;
		Cmd2.Payload = FInstancedStruct::Make<FProjectileCmd_Destroy>();
		Subsystem->QueueCommand(Cmd2);
	});
	WorkerPush.Wait();

	TestEnv.Tick(1.0f / 60.0f);
	TestFalse(TEXT("DropHandle destroyed by worker QueueCommand"), TestEnv.Subsystem->IsProjectileAlive(DropHandle));
	TestFalse(TEXT("HoldHandle destroyed by worker QueueCommand"), TestEnv.Subsystem->IsProjectileAlive(HoldHandle));
	TestEqual(TEXT("Zero active contexts remaining"), TestEnv.Subsystem->GetActiveContextCount(), 0u);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FProjectileGuidancePNInterceptTest,
	"GameplayMassProjectile.Guidance.PNInterceptsConstantVelocityTarget",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FProjectileGuidancePNInterceptTest::RunTest(const FString& Parameters)
{
	UE::MassProjectile::Tests::FScopedTestWorld TestEnv;
	if (!TestTrue(TEXT("Test world initialized"), TestEnv.Init())) { return false; }

	AActor* MovingTarget = TestEnv.SpawnBlockingBox(FVector(2000.0, -300.0, 500.0), FVector(40.0, 40.0, 40.0));
	TestNotNull(TEXT("MovingTarget spawned"), MovingTarget);

	FProjectileCoreConfigSharedFragment CoreConfig;
	CoreConfig.InitialSpeed = 2500.0f;
	CoreConfig.MaxLifetime = 3.0f;
	CoreConfig.MaxRange = 50000.0f;

	UMassEntityConfigAsset* PNConfig = UE::MassProjectile::Tests::MakeConfigAsset(TEXT("Guide_PNConfig"), CoreConfig);
	UProjectileGuidanceTrait* Guide = NewObject<UProjectileGuidanceTrait>(PNConfig);
	Guide->GuidanceConfig.GuidanceLaw = EProjectileGuidanceLaw::ProportionalNavigation;
	Guide->GuidanceConfig.NavigationConstant = 3.5f;
	Guide->GuidanceConfig.TurnRateDegPerSec = 360.0f;
	Guide->GuidanceConfig.MaxSeekerHalfAngleDeg = 90.0f;
	Guide->GuidanceConfig.MaxSpeed = 2500.0f;
	PNConfig->GetMutableConfig().AddTrait(*Guide);

	bool bHitTarget = false;
	AActor* HitActor = nullptr;
	FDelegateHandle ImpactHandle = TestEnv.Subsystem->OnProjectileImpactsBatch.AddLambda(
		[&](TConstArrayView<FProjectileImpactEvent> InEvents)
		{
			for (const FProjectileImpactEvent& Event : InEvents)
			{
				if (Event.ImpactType == EProjectileImpactType::TerminalHit)
				{
					bHitTarget = true;
					HitActor = Event.Hit.GetActor();
				}
			}
		});

	FProjectileLaunchRequest Req;
	Req.Config = PNConfig;
	Req.Origin = FVector(0.0, 0.0, 500.0);
	Req.Direction = FVector::ForwardVector;
	Req.InitialGuidanceMode = EProjectileGuidanceMode::TargetComponent;
	Req.GuidanceTargetComponent = MovingTarget->GetRootComponent();
	TestTrue(TEXT("Projectile launched"), TestEnv.Subsystem->LaunchProjectile(Req).IsValid());

	const FVector TargetVelocity(0.0, 600.0, 0.0);
	const float Dt = 1.0f / 60.0f;
	for (int32 Step = 0; Step < 180 && !bHitTarget; ++Step)
	{
		MovingTarget->AddActorWorldOffset(TargetVelocity * static_cast<double>(Dt));
		TestEnv.Tick(Dt);
	}

	TestTrue(TEXT("PN-guided projectile intercepted moving target"), bHitTarget);
	TestEqual(TEXT("Intercepted actor is MovingTarget"), HitActor, MovingTarget);
	TestEqual(TEXT("Zero active contexts remaining"), TestEnv.Subsystem->GetActiveContextCount(), 0u);

	TestEnv.Subsystem->OnProjectileImpactsBatch.Remove(ImpactHandle);
	return true;
}

#endif // WITH_AUTOMATION_TESTS
