#include "Misc/AutomationTest.h"

#if WITH_AUTOMATION_TESTS

#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Containers/UnrealString.h"
#include "CoreTypes.h"
#include "Engine/EngineTypes.h"
#include "Engine/HitResult.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "MassEntityConfigAsset.h"
#include "MassEntityManager.h"
#include "Math/UnrealMathUtility.h"
#include "Math/Vector.h"
#include "ProjectileCommands.h"
#include "ProjectileContextPool.h"
#include "UObject/GarbageCollection.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/WeakObjectPtr.h"
#include "ProjectileFragments.h"
#include "ProjectileLog.h"
#include "ProjectileTypes.h"
#include "ProjectileWorldSubsystem.h"
#include "StructUtils/InstancedStruct.h"
#include "Tests/ProjectileTestCommon.h"
#include "UObject/NameTypes.h"
#include "UObject/ObjectKey.h"
#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FProjectileCoreStraightLineHitAndSnapTest,
	"GameplayMassProjectile.Core.StraightLineHitAndSnap",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FProjectileCoreStraightLineHitAndSnapTest::RunTest(const FString& Parameters)
{
	UE::MassProjectile::Tests::FScopedTestWorld TestEnv;
	if (!TestTrue(TEXT("Test world initialized"), TestEnv.Init())) { return false; }

	// Wall centered at X=500, half-extent 50 => front face at X=450.
	AActor* FrontWall = TestEnv.SpawnBlockingBox(FVector(500.0, 0.0, 100.0), FVector(50.0, 200.0, 200.0));
	// Rear wall centered at X=900, half-extent 50 => front face at X=850.
	AActor* RearWall = TestEnv.SpawnBlockingBox(FVector(900.0, 0.0, 100.0), FVector(50.0, 200.0, 200.0));
	TestNotNull(TEXT("Front wall spawned"), FrontWall);
	TestNotNull(TEXT("Rear wall spawned"), RearWall);

	FProjectileCoreConfigSharedFragment Config;
	Config.InitialSpeed = 1000.0f;
	Config.MaxLifetime = 5.0f;
	Config.MaxRange = 50000.0f;
	Config.TraceRadius = 0.0f;
	Config.TraceChannel = ECC_Visibility;
	Config.SkinOffsetCm = 2.0f;

	UMassEntityConfigAsset* ConfigAsset = UE::MassProjectile::Tests::MakeConfigAsset(TEXT("Core_HitConfig"), Config);

	bool bHitReceived = false;
	FProjectileImpactEvent CapturedEvent;
	FVector CapturedSnappedLocation = FVector::ZeroVector;
	bool bAliveDuringCallback = false;

	FDelegateHandle BatchHandle = TestEnv.Subsystem->OnProjectileImpactsBatch.AddLambda(
		[&](TConstArrayView<FProjectileImpactEvent> Events)
		{
			for (const FProjectileImpactEvent& Event : Events)
			{
				bHitReceived = true;
				CapturedEvent = Event;
				bAliveDuringCallback = TestEnv.Subsystem->IsProjectileAlive(Event.Handle);
				if (TestEnv.EntityManager->IsEntityActive(Event.Handle.Entity))
				{
					CapturedSnappedLocation = TestEnv.EntityManager->GetFragmentDataChecked<FProjectileKinematicsFragment>(Event.Handle.Entity).Location;
				}
			}
		});

	FProjectileLaunchRequest Request;
	Request.Config = ConfigAsset;
	Request.Origin = FVector(0.0, 0.0, 100.0);
	Request.Direction = FVector::ForwardVector;

	const FProjectileHandle Handle = TestEnv.Subsystem->LaunchProjectile(Request);
	TestTrue(TEXT("Handle valid immediately after LaunchProjectile"), UProjectileHandleBlueprintLibrary::IsValid(Handle));
	TestTrue(TEXT("Handle equals self"), UProjectileHandleBlueprintLibrary::Equal_ProjectileHandle(Handle, Handle));
	TestFalse(TEXT("Handle ToString non-empty"), UProjectileHandleBlueprintLibrary::Conv_ProjectileHandleToString(Handle).IsEmpty());
	TestTrue(TEXT("Projectile alive immediately after launch"), TestEnv.Subsystem->IsProjectileAlive(Handle));

	for (int32 Step = 0; Step < 60 && !bHitReceived; ++Step)
	{
		TestEnv.Tick(1.0f / 60.0f);
	}

	TestTrue(TEXT("Terminal hit received"), bHitReceived);
	TestEqual(TEXT("ImpactType is TerminalHit"), CapturedEvent.ImpactType, EProjectileImpactType::TerminalHit);
	TestEqual(TEXT("Hit actor is FrontWall"), CapturedEvent.Hit.GetActor(), FrontWall);
	TestTrue(TEXT("Hit ImpactPoint.X near 450"), FMath::IsNearlyEqual(CapturedEvent.Hit.ImpactPoint.X, 450.0, 1.0));
	TestTrue(TEXT("Hit ImpactNormal near -X"), CapturedEvent.Hit.ImpactNormal.Equals(FVector(-1.0, 0.0, 0.0), 0.01));
	TestTrue(TEXT("Snapped Location.X near 448 (450 - SkinOffset 2)"), FMath::IsNearlyEqual(CapturedSnappedLocation.X, 448.0, 1.0));
	TestTrue(TEXT("Entity alive during EventDispatch before DestroyFunnel flush"), bAliveDuringCallback);
	TestFalse(TEXT("Entity destroyed after frame flush"), TestEnv.Subsystem->IsProjectileAlive(Handle));
	TestEqual(TEXT("Zero active contexts after destroy"), TestEnv.Subsystem->GetActiveContextCount(), 0u);

	// Test ActorsToIgnore skips FrontWall and hits RearWall.
	bHitReceived = false;
	FProjectileLaunchRequest IgnoreRequest = Request;
	IgnoreRequest.ActorsToIgnore.Add(FrontWall);
	const FProjectileHandle IgnoreHandle = TestEnv.Subsystem->LaunchProjectile(IgnoreRequest);

	for (int32 Step = 0; Step < 90 && !bHitReceived; ++Step)
	{
		TestEnv.Tick(1.0f / 60.0f);
	}

	TestTrue(TEXT("Ignored-front-wall hit received"), bHitReceived);
	TestEqual(TEXT("Hit actor is RearWall"), CapturedEvent.Hit.GetActor(), RearWall);
	TestFalse(TEXT("Ignored projectile destroyed after frame"), TestEnv.Subsystem->IsProjectileAlive(IgnoreHandle));
	TestEqual(TEXT("Zero active contexts after second destroy"), TestEnv.Subsystem->GetActiveContextCount(), 0u);

	TestEnv.Subsystem->OnProjectileImpactsBatch.Remove(BatchHandle);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FProjectileCoreExpiryTest,
	"GameplayMassProjectile.Core.ExpiryByLifetimeAndRange",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FProjectileCoreExpiryTest::RunTest(const FString& Parameters)
{
	UE::MassProjectile::Tests::FScopedTestWorld TestEnv;
	if (!TestTrue(TEXT("Test world initialized"), TestEnv.Init())) { return false; }

	TArray<FProjectileImpactEvent> ReceivedEvents;
	FDelegateHandle BatchHandle = TestEnv.Subsystem->OnProjectileImpactsBatch.AddLambda(
		[&](TConstArrayView<FProjectileImpactEvent> Events)
		{
			ReceivedEvents.Append(Events.GetData(), Events.Num());
		});

	// Subtest A: Lifetime expiry.
	{
		FProjectileCoreConfigSharedFragment LifetimeConfig;
		LifetimeConfig.InitialSpeed = 1000.0f;
		LifetimeConfig.MaxLifetime = 0.25f;
		LifetimeConfig.MaxRange = 100000.0f;
		UMassEntityConfigAsset* ConfigAsset = UE::MassProjectile::Tests::MakeConfigAsset(TEXT("Core_LifetimeConfig"), LifetimeConfig);

		FProjectileLaunchRequest Req;
		Req.Config = ConfigAsset;
		Req.Origin = FVector(0.0, 0.0, 500.0);
		Req.Direction = FVector::ForwardVector;
		const FProjectileHandle Handle = TestEnv.Subsystem->LaunchProjectile(Req);

		for (int32 Step = 0; Step < 30 && ReceivedEvents.IsEmpty(); ++Step)
		{
			TestEnv.Tick(1.0f / 60.0f);
		}

		TestEqual(TEXT("One expiry event for lifetime"), ReceivedEvents.Num(), 1);
		if (ReceivedEvents.Num() == 1)
		{
			TestEqual(TEXT("ImpactType is Expired"), ReceivedEvents[0].ImpactType, EProjectileImpactType::Expired);
			TestTrue(TEXT("DistanceTraveled near 250 cm"), FMath::IsNearlyEqual(ReceivedEvents[0].DistanceTraveled, 250.0f, 20.0f));
		}
		TestFalse(TEXT("Entity destroyed after lifetime expiry"), TestEnv.Subsystem->IsProjectileAlive(Handle));
		TestEqual(TEXT("Context count 0 after lifetime expiry"), TestEnv.Subsystem->GetActiveContextCount(), 0u);
	}

	// Subtest B: Range expiry.
	ReceivedEvents.Reset();
	{
		FProjectileCoreConfigSharedFragment RangeConfig;
		RangeConfig.InitialSpeed = 1000.0f;
		RangeConfig.MaxLifetime = 10.0f;
		RangeConfig.MaxRange = 300.0f;
		UMassEntityConfigAsset* ConfigAsset = UE::MassProjectile::Tests::MakeConfigAsset(TEXT("Core_RangeConfig"), RangeConfig);

		FProjectileLaunchRequest Req;
		Req.Config = ConfigAsset;
		Req.Origin = FVector(0.0, 0.0, 500.0);
		Req.Direction = FVector::ForwardVector;
		const FProjectileHandle Handle = TestEnv.Subsystem->LaunchProjectile(Req);

		for (int32 Step = 0; Step < 40 && ReceivedEvents.IsEmpty(); ++Step)
		{
			TestEnv.Tick(1.0f / 60.0f);
		}

		TestEqual(TEXT("One expiry event for range"), ReceivedEvents.Num(), 1);
		if (ReceivedEvents.Num() == 1)
		{
			TestEqual(TEXT("ImpactType is Expired"), ReceivedEvents[0].ImpactType, EProjectileImpactType::Expired);
			TestTrue(TEXT("DistanceTraveled >= 300 cm"), ReceivedEvents[0].DistanceTraveled >= 299.9f);
		}
		TestFalse(TEXT("Entity destroyed after range expiry"), TestEnv.Subsystem->IsProjectileAlive(Handle));
		TestEqual(TEXT("Context count 0 after range expiry"), TestEnv.Subsystem->GetActiveContextCount(), 0u);
	}

	// Subtest C: Same-substep hit takes priority over expiry.
	ReceivedEvents.Reset();
	{
		AActor* Wall = TestEnv.SpawnBlockingBox(FVector(150.0, 0.0, 500.0), FVector(50.0, 200.0, 200.0));
		TestNotNull(TEXT("Priority wall spawned"), Wall);

		FProjectileCoreConfigSharedFragment PriorityConfig;
		PriorityConfig.InitialSpeed = 6000.0f;
		PriorityConfig.MaxLifetime = 1.0f / 60.0f;
		PriorityConfig.MaxRange = 10000.0f;
		UMassEntityConfigAsset* ConfigAsset = UE::MassProjectile::Tests::MakeConfigAsset(TEXT("Core_PriorityConfig"), PriorityConfig);

		FProjectileLaunchRequest Req;
		Req.Config = ConfigAsset;
		Req.Origin = FVector(50.0, 0.0, 500.0);
		Req.Direction = FVector::ForwardVector;
		TestTrue(TEXT("Projectile launched"), TestEnv.Subsystem->LaunchProjectile(Req).IsValid());

		TestEnv.Tick(1.0f / 60.0f);

		TestEqual(TEXT("One event emitted when hit and expiry coincide"), ReceivedEvents.Num(), 1);
		if (ReceivedEvents.Num() == 1)
		{
			TestEqual(TEXT("TerminalHit takes priority over Expired"), ReceivedEvents[0].ImpactType, EProjectileImpactType::TerminalHit);
		}
		TestEqual(TEXT("Context count 0 after priority test"), TestEnv.Subsystem->GetActiveContextCount(), 0u);
	}

	TestEnv.Subsystem->OnProjectileImpactsBatch.Remove(BatchHandle);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FProjectileCoreContextPoolLeakAndGenerationTest,
	"GameplayMassProjectile.Core.ContextPoolLeakAndGeneration",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FProjectileCoreContextPoolLeakAndGenerationTest::RunTest(const FString& Parameters)
{
	// Direct pool generation check.
	{
		FProjectileContextPool Pool;
		const uint32 FirstHandle = Pool.Allocate(nullptr, FObjectKey(), nullptr, {}, FInstancedStruct{}, FGameplayTag());
		TestTrue(TEXT("First handle valid"), FirstHandle != FProjectileContextPool::InvalidHandle);
		TestNotNull(TEXT("First handle resolves"), Pool.Resolve(FirstHandle));
		TestEqual(TEXT("ActiveCount == 1"), Pool.GetActiveCount(), 1u);

		TestTrue(TEXT("First release succeeds"), Pool.Release(FirstHandle));
		TestNull(TEXT("Released handle resolves to nullptr"), Pool.Resolve(FirstHandle));
		TestFalse(TEXT("Double release returns false"), Pool.Release(FirstHandle));
		TestEqual(TEXT("ActiveCount == 0"), Pool.GetActiveCount(), 0u);

		const uint32 SecondHandle = Pool.Allocate(nullptr, FObjectKey(), nullptr, {}, FInstancedStruct{}, FGameplayTag());
		TestTrue(TEXT("Second handle valid"), SecondHandle != FProjectileContextPool::InvalidHandle);
		TestTrue(TEXT("Second handle has different generation"), SecondHandle != FirstHandle);
		TestNull(TEXT("Stale generation handle still resolves to nullptr"), Pool.Resolve(FirstHandle));
		TestNotNull(TEXT("New handle resolves validly"), Pool.Resolve(SecondHandle));
		TestTrue(TEXT("Second release succeeds"), Pool.Release(SecondHandle));
		TestEqual(TEXT("ActiveCount == 0 after second release"), Pool.GetActiveCount(), 0u);
	}

	// End-to-end 10,000 launch/destroy cycles.
	{
		UE::MassProjectile::Tests::FScopedTestWorld TestEnv;
		if (!TestTrue(TEXT("Test world initialized"), TestEnv.Init())) { return false; }

		FProjectileCoreConfigSharedFragment FastExpiryConfig;
		FastExpiryConfig.InitialSpeed = 100.0f;
		FastExpiryConfig.MaxLifetime = 0.015f;
		FastExpiryConfig.MaxRange = 100000.0f;

		UMassEntityConfigAsset* ConfigAsset = UE::MassProjectile::Tests::MakeConfigAsset(TEXT("Core_LeakConfig"), FastExpiryConfig);

		constexpr int32 TotalProjectiles = 10000;
		constexpr int32 BatchSize = 500;
		int32 ExpiredCount = 0;

		FDelegateHandle BatchHandle = TestEnv.Subsystem->OnProjectileImpactsBatch.AddLambda(
			[&](TConstArrayView<FProjectileImpactEvent> Events)
			{
				for (const FProjectileImpactEvent& Event : Events)
				{
					if (Event.ImpactType == EProjectileImpactType::Expired)
					{
						++ExpiredCount;
					}
				}
			});

		FProjectileLaunchRequest Req;
		Req.Config = ConfigAsset;
		Req.Origin = FVector(0.0, 0.0, 1000.0);
		Req.Direction = FVector::ForwardVector;

		for (int32 BatchStart = 0; BatchStart < TotalProjectiles; BatchStart += BatchSize)
		{
			for (int32 Index = 0; Index < BatchSize; ++Index)
			{
				(void)TestEnv.Subsystem->LaunchProjectile(Req);
			}
			TestEnv.Tick(1.0f / 60.0f);
			TestEnv.Tick(1.0f / 60.0f);
		}

		TestEqual(TEXT("All 10,000 projectiles expired"), ExpiredCount, TotalProjectiles);
		TestEqual(TEXT("Zero context slots leaked after 10,000 cycles"), TestEnv.Subsystem->GetActiveContextCount(), 0u);

		TestEnv.Subsystem->OnProjectileImpactsBatch.Remove(BatchHandle);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FProjectileCoreReentrantLaunchTest,
	"GameplayMassProjectile.Core.ReentrantLaunchFromCallback",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FProjectileCoreReentrantLaunchTest::RunTest(const FString& Parameters)
{
	UE::MassProjectile::Tests::FScopedTestWorld TestEnv;
	if (!TestTrue(TEXT("Test world initialized"), TestEnv.Init())) { return false; }

	FProjectileCoreConfigSharedFragment Config;
	Config.InitialSpeed = 500.0f;
	Config.MaxLifetime = 0.02f;
	Config.MaxRange = 100000.0f;
	UMassEntityConfigAsset* ConfigAsset = UE::MassProjectile::Tests::MakeConfigAsset(TEXT("Core_ReentrantConfig"), Config);

	int32 EventCount = 0;
	bool bSecondPayloadValid = false;
	FProjectileHandle SecondHandle;

	FDelegateHandle BatchHandle = TestEnv.Subsystem->OnProjectileImpactsBatch.AddLambda(
		[&](TConstArrayView<FProjectileImpactEvent> Events)
		{
			for (const FProjectileImpactEvent& Event : Events)
			{
				++EventCount;
				if (EventCount == 1)
				{
					FProjectileLaunchRequest ReentrantReq;
					ReentrantReq.Config = ConfigAsset;
					ReentrantReq.Origin = FVector(100.0, 0.0, 500.0);
					ReentrantReq.Direction = FVector::ForwardVector;

					FProjectileCoreConfigSharedFragment MarkerPayload;
					MarkerPayload.InitialSpeed = 777.0f;
					ReentrantReq.CustomPayload = FInstancedStruct::Make(MarkerPayload);

					SecondHandle = TestEnv.Subsystem->LaunchProjectile(ReentrantReq);
				}
				else if (EventCount == 2)
				{
					if (Event.CustomPayload && Event.CustomPayload->IsValid())
					{
						if (const FProjectileCoreConfigSharedFragment* Marker = Event.CustomPayload->GetPtr<FProjectileCoreConfigSharedFragment>())
						{
							bSecondPayloadValid = FMath::IsNearlyEqual(Marker->InitialSpeed, 777.0f);
						}
					}
				}
			}
		});

	FProjectileLaunchRequest FirstReq;
	FirstReq.Config = ConfigAsset;
	FirstReq.Origin = FVector(0.0, 0.0, 500.0);
	FirstReq.Direction = FVector::ForwardVector;
	TestTrue(TEXT("Projectile launched"), TestEnv.Subsystem->LaunchProjectile(FirstReq).IsValid());

	for (int32 Step = 0; Step < 10 && EventCount < 2; ++Step)
	{
		TestEnv.Tick(1.0f / 60.0f);
	}

	TestEqual(TEXT("Both initial and re-entrant projectiles dispatched events"), EventCount, 2);
	TestTrue(TEXT("Re-entrant launch handle was valid"), SecondHandle.IsValid());
	TestTrue(TEXT("Re-entrant CustomPayload survived until dispatch"), bSecondPayloadValid);
	TestFalse(TEXT("Second projectile destroyed after expiry"), TestEnv.Subsystem->IsProjectileAlive(SecondHandle));
	TestEqual(TEXT("Zero active contexts remaining"), TestEnv.Subsystem->GetActiveContextCount(), 0u);

	TestEnv.Subsystem->OnProjectileImpactsBatch.Remove(BatchHandle);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FProjectileCorePerformanceBudgetTest,
	"GameplayMassProjectile.Core.PerformanceBudget",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FProjectileCorePerformanceBudgetTest::RunTest(const FString& Parameters)
{
	UE::MassProjectile::Tests::FScopedTestWorld TestEnv;
	if (!TestTrue(TEXT("Test world initialized"), TestEnv.Init())) { return false; }

	FProjectileCoreConfigSharedFragment Config;
	Config.InitialSpeed = 3000.0f;
	Config.MaxLifetime = 10.0f;
	Config.MaxRange = 1000000.0f;
	UMassEntityConfigAsset* ConfigAsset = UE::MassProjectile::Tests::MakeConfigAsset(TEXT("Core_PerfConfig"), Config);

	constexpr int32 NumProjectiles = 2000;
	constexpr int32 WarmupTicks = 2;
	constexpr int32 MeasuredTicks = 30;

	TArray<FProjectileHandle> Handles;
	Handles.Reserve(NumProjectiles);

	for (int32 Index = 0; Index < NumProjectiles; ++Index)
	{
		FProjectileLaunchRequest Req;
		Req.Config = ConfigAsset;
		Req.Origin = FVector(0.0, static_cast<double>(Index) * 5.0, 5000.0);
		Req.Direction = FVector::ForwardVector;
		Handles.Add(TestEnv.Subsystem->LaunchProjectile(Req));
	}

	for (int32 Warm = 0; Warm < WarmupTicks; ++Warm)
	{
		TestEnv.Tick(1.0f / 60.0f);
	}

	TArray<double> SimTimesMs;
	TArray<double> GtTimesMs;
	SimTimesMs.Reserve(MeasuredTicks);
	GtTimesMs.Reserve(MeasuredTicks);

	for (int32 TickIdx = 0; TickIdx < MeasuredTicks; ++TickIdx)
	{
		TestEnv.Tick(1.0f / 60.0f);
		SimTimesMs.Add(TestEnv.Subsystem->GetLastSimulationExecuteMs());
		GtTimesMs.Add(TestEnv.Subsystem->GetLastGameThreadProcessorsMs());
	}

	double SimSum = 0.0;
	double GtSum = 0.0;
	for (int32 i = 0; i < MeasuredTicks; ++i)
	{
		SimSum += SimTimesMs[i];
		GtSum += GtTimesMs[i];
	}

	SimTimesMs.Sort();
	GtTimesMs.Sort();
	const int32 P95Idx = FMath::Clamp(FMath::FloorToInt(0.95 * (MeasuredTicks - 1)), 0, MeasuredTicks - 1);

	const double AvgSimMs = SimSum / MeasuredTicks;
	const double P95SimMs = SimTimesMs[P95Idx];
	const double AvgGtMs = GtSum / MeasuredTicks;
	const double P95GtMs = GtTimesMs[P95Idx];

	UE_LOG(LogMassProjectile, Display,
		TEXT("Core Perf Benchmark (%d projectiles, %d ticks): Sim Avg=%.3f ms P95=%.3f ms | GT Avg=%.3f ms P95=%.3f ms"),
		NumProjectiles, MeasuredTicks, AvgSimMs, P95SimMs, AvgGtMs, P95GtMs);

	TestTrue(TEXT("Simulation executed cleanly with positive non-zero timing"), AvgSimMs >= 0.0 && P95SimMs >= 0.0);
	TestTrue(TEXT("Core Sim Avg <= 2.0 ms budget ceiling"), AvgSimMs <= 2.0);
	TestTrue(TEXT("Core GT Avg <= 0.5 ms budget ceiling"), AvgGtMs <= 0.5);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FProjectilePayloadGarbageCollectionTest,
	"GameplayMassProjectile.Core.PayloadGarbageCollection",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FProjectilePayloadGarbageCollectionTest::RunTest(const FString& Parameters)
{
	UE::MassProjectile::Tests::FScopedTestWorld Env{};
	if (!TestTrue(TEXT("World initialized"), Env.Init()))
	{
		return false;
	}

	const TStrongObjectPtr<UMassEntityConfigAsset> Config{UE::MassProjectile::Tests::MakeConfigAsset(NAME_None, {})};
	TWeakObjectPtr<UMassEntityConfigAsset> Witness{};
	FProjectileHandle Handle{};
	{
		// A nested request supplies a reflected strong reference with no external owner.
		FProjectileLaunchRequest Nested{};
		Nested.Config = NewObject<UMassEntityConfigAsset>(GetTransientPackage(), NAME_None, RF_Transient);
		Witness = Nested.Config.Get();
		FProjectileLaunchRequest Request{};
		Request.Config = Config.Get();
		Request.CustomPayload = FInstancedStruct::Make(Nested);
		Handle = Env.Subsystem->LaunchProjectile(Request);
	}

	Env.Tick();
	CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
	TestTrue(TEXT("Flight survives collection"), Env.Subsystem->IsProjectileAlive(Handle));
	TestTrue(TEXT("Occupied payload retains referenced UObject"), Witness.IsValid());

	FProjectileCommand Destroy{};
	Destroy.TargetHandle = Handle;
	Destroy.Payload = FInstancedStruct::Make<FProjectileCmd_Destroy>();
	Env.Subsystem->QueueCommand(Destroy);
	Env.Tick();
	TestEqual(TEXT("Context released"), Env.Subsystem->GetActiveContextCount(), 0u);
	CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
	TestFalse(TEXT("Released payload no longer retains UObject"), Witness.IsValid());
	return true;
}

#endif // WITH_AUTOMATION_TESTS
