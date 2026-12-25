#include "Misc/AutomationTest.h"

#if WITH_AUTOMATION_TESTS

#include "Components/BoxComponent.h"
#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Containers/UnrealString.h"
#include "CoreTypes.h"
#include "Engine/EngineBaseTypes.h"
#include "Engine/EngineTypes.h"
#include "Engine/HitResult.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "MassEntityConfigAsset.h"
#include "MassEntityManager.h"
#include "Math/Rotator.h"
#include "Math/UnrealMathUtility.h"
#include "Math/Vector.h"
#include "NativeGameplayTags.h"
#include "ProjectileBallisticsTrait.h"
#include "ProjectileCommands.h"
#include "ProjectileDetonationTrait.h"
#include "ProjectileFragments.h"
#include "ProjectileStickyTrait.h"
#include "ProjectileTypes.h"
#include "ProjectileWorldSubsystem.h"
#include "StructUtils/InstancedStruct.h"
#include "Tests/ProjectileTestCommon.h"
#include "UObject/NameTypes.h"
#include "UObject/ObjectKey.h"
#include "UObject/UObjectGlobals.h"

UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_MassProjectile_Test_GroupC4, "Projectile.Test.GroupC4");

namespace UE::MassProjectile::StickyDetonationTests
{
	struct FPrePhysicsMoveTick : public FTickFunction
	{
		TWeakObjectPtr<AActor> TargetActor;
		FVector Velocity{FVector::ZeroVector};
		bool bMoveEnabled{false};

		virtual void ExecuteTick(float DeltaTime, ELevelTick TickType, ENamedThreads::Type CurrentThread, const FGraphEventRef& MyCompletionGraphEvent) override
		{
			if (bMoveEnabled)
			{
				if (AActor* Actor = TargetActor.Get())
				{
					Actor->AddActorWorldOffset(Velocity * static_cast<double>(DeltaTime));
				}
			}
		}

		virtual FString DiagnosticMessage() override { return TEXT("FPrePhysicsMoveTick"); }
		virtual FName DiagnosticContext(bool bDetailed) override { return FName(TEXT("FPrePhysicsMoveTick")); }
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FProjectileDetonationSnappedLOSDedupeTest,
	"GameplayMassProjectile.Detonation.SnappedOriginLOSAndDedupe",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FProjectileDetonationSnappedLOSDedupeTest::RunTest(const FString& Parameters)
{
	UE::MassProjectile::Tests::FScopedTestWorld TestEnv;
	if (!TestTrue(TEXT("Test world initialized"), TestEnv.Init())) { return false; }

	// Thick wall: centered at X=550, half-extent X=100 => front face at X=450, back face at X=650.
	AActor* Wall = TestEnv.SpawnBlockingBox(FVector(550.0, 0.0, 100.0), FVector(100.0, 400.0, 300.0));
	TestNotNull(TEXT("Wall spawned"), Wall);

	// Target A in front of wall (at X=350, Y=100) with TWO overlapping blocking components (must dedupe to 1 target entry).
	AActor* TargetA = TestEnv.SpawnBlockingBox(FVector(350.0, 100.0, 100.0), FVector(30.0, 30.0, 30.0));
	TestNotNull(TEXT("TargetA spawned"), TargetA);
	UBoxComponent* TargetASecondComp = NewObject<UBoxComponent>(TargetA, TEXT("SecondComp"));
	TargetASecondComp->SetBoxExtent(FVector(25.0, 25.0, 25.0), false);
	TargetASecondComp->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	TargetASecondComp->SetCollisionObjectType(ECC_Pawn);
	TargetASecondComp->SetCollisionResponseToAllChannels(ECR_Block);
	TargetASecondComp->SetupAttachment(TargetA->GetRootComponent());
	TargetASecondComp->SetRelativeLocation(FVector(10.0, 0.0, 0.0));
	TargetASecondComp->RegisterComponent();

	// Target B behind the wall (at X=700, Y=0) within ExplosionRadius=400 of X=448, but occluded by Wall.
	AActor* TargetB = TestEnv.SpawnBlockingBox(FVector(700.0, 0.0, 100.0), FVector(20.0, 20.0, 20.0));
	TestNotNull(TEXT("TargetB spawned"), TargetB);

	FProjectileCoreConfigSharedFragment CoreConfig;
	CoreConfig.InitialSpeed = 3000.0f;
	CoreConfig.MaxLifetime = 2.0f;
	CoreConfig.SkinOffsetCm = 2.0f;

	UMassEntityConfigAsset* Config = UE::MassProjectile::Tests::MakeConfigAsset(TEXT("Detonate_LOSConfig"), CoreConfig);
	UProjectileDetonationTrait* DetTrait = NewObject<UProjectileDetonationTrait>(Config);
	DetTrait->DetonationConfig.ExplosionRadius = 400.0f;
	DetTrait->DetonationConfig.bRequireLineOfSight = true;
	DetTrait->DetonationConfig.bDetonateOnTerminalImpact = true;
	Config->GetMutableConfig().AddTrait(*DetTrait);

	TArray<FProjectileDetonationEvent> Detonations;
	FDelegateHandle DetHandle = TestEnv.Subsystem->OnProjectileDetonationsBatch.AddLambda(
		[&](TConstArrayView<FProjectileDetonationEvent> InEvents)
		{
			Detonations.Append(InEvents.GetData(), InEvents.Num());
		});

	FProjectileLaunchRequest Req;
	Req.Config = Config;
	Req.Origin = FVector(100.0, 0.0, 100.0);
	Req.Direction = FVector::ForwardVector;
	const FProjectileHandle Handle = TestEnv.Subsystem->LaunchProjectile(Req);

	for (int32 Step = 0; Step < 20 && Detonations.IsEmpty(); ++Step)
	{
		TestEnv.Tick(1.0f / 60.0f);
	}

	TestEqual(TEXT("One detonation emitted"), Detonations.Num(), 1);
	if (Detonations.Num() == 1)
	{
		const FProjectileDetonationEvent& Det = Detonations[0];
		TestTrue(TEXT("Detonation origin snapped strictly in front of wall face X=450"), Det.Origin.X <= 448.5);
		TestTrue(TEXT("Detonation origin near X=448"), FMath::IsNearlyEqual(Det.Origin.X, 448.0, 1.0));

		int32 TargetACount = 0;
		int32 TargetBCount = 0;
		for (const FProjectileDetonationTarget& Entry : Det.Targets)
		{
			if (Entry.Hit.GetActor() == TargetA)
			{
				++TargetACount;
			}
			else if (Entry.Hit.GetActor() == TargetB)
			{
				++TargetBCount;
			}
		}

		TestEqual(TEXT("TargetA deduped to exactly 1 entry despite 2 overlapping components"), TargetACount, 1);
		TestEqual(TEXT("TargetB blocked by wall LOS"), TargetBCount, 0);
	}

	TestFalse(TEXT("Detonated projectile destroyed"), TestEnv.Subsystem->IsProjectileAlive(Handle));
	TestEqual(TEXT("Zero active contexts remaining"), TestEnv.Subsystem->GetActiveContextCount(), 0u);

	TestEnv.Subsystem->OnProjectileDetonationsBatch.Remove(DetHandle);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FProjectileDetonationRemoteGroupPosthumousTest,
	"GameplayMassProjectile.Detonation.RemoteGroupPosthumous",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FProjectileDetonationRemoteGroupPosthumousTest::RunTest(const FString& Parameters)
{
	UE::MassProjectile::Tests::FScopedTestWorld TestEnv;
	if (!TestTrue(TEXT("Test world initialized"), TestEnv.Init())) { return false; }

	AActor* Wall = TestEnv.SpawnBlockingBox(FVector(500.0, 0.0, 100.0), FVector(50.0, 500.0, 300.0));
	AActor* Instigator = TestEnv.World->SpawnActor<AActor>(AActor::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator);
	TestNotNull(TEXT("Wall spawned"), Wall);
	TestNotNull(TEXT("Instigator spawned"), Instigator);
	const FObjectKey InstigatorKey(Instigator);

	FProjectileCoreConfigSharedFragment CoreConfig;
	CoreConfig.InitialSpeed = 3000.0f;
	CoreConfig.MaxLifetime = 10.0f;

	UMassEntityConfigAsset* C4Config = UE::MassProjectile::Tests::MakeConfigAsset(TEXT("Detonate_C4GroupConfig"), CoreConfig);
	UProjectileStickyTrait* Sticky = NewObject<UProjectileStickyTrait>(C4Config);
	C4Config->GetMutableConfig().AddTrait(*Sticky);
	UProjectileDetonationTrait* Det = NewObject<UProjectileDetonationTrait>(C4Config);
	Det->DetonationConfig.ExplosionRadius = 300.0f;
	Det->DetonationConfig.bDetonateOnTerminalImpact = false;
	C4Config->GetMutableConfig().AddTrait(*Det);

	TArray<FProjectileHandle> Handles;
	for (int32 i = 0; i < 3; ++i)
	{
		FProjectileLaunchRequest Req;
		Req.Config = C4Config;
		Req.Origin = FVector(100.0, static_cast<double>(i - 1) * 50.0, 100.0);
		Req.Direction = FVector::ForwardVector;
		Req.Instigator = Instigator;
		Req.GroupTag = TAG_MassProjectile_Test_GroupC4;
		Handles.Add(TestEnv.Subsystem->LaunchProjectile(Req));
	}

	TestEqual(TEXT("Group index holds 3 entities"), TestEnv.Subsystem->GetGroupEntityCount(InstigatorKey, TAG_MassProjectile_Test_GroupC4), 3);

	for (int32 Step = 0; Step < 20; ++Step)
	{
		TestEnv.Tick(1.0f / 60.0f);
	}

	Instigator->Destroy();

	int32 DetonationCount = 0;
	FDelegateHandle DetHandle = TestEnv.Subsystem->OnProjectileDetonationsBatch.AddLambda(
		[&](TConstArrayView<FProjectileDetonationEvent> InEvents)
		{
			DetonationCount += InEvents.Num();
		});

	TestEnv.Subsystem->TriggerDetonationByGroup(Instigator, TAG_MassProjectile_Test_GroupC4);
	TestEnv.Tick(1.0f / 60.0f);

	TestEqual(TEXT("All 3 grouped projectiles detonated posthumously"), DetonationCount, 3);
	for (const FProjectileHandle& Handle : Handles)
	{
		TestFalse(TEXT("Grouped projectile destroyed"), TestEnv.Subsystem->IsProjectileAlive(Handle));
	}
	TestEqual(TEXT("Group index cleaned to 0"), TestEnv.Subsystem->GetGroupEntityCount(InstigatorKey, TAG_MassProjectile_Test_GroupC4), 0);
	TestEqual(TEXT("Zero active contexts remaining"), TestEnv.Subsystem->GetActiveContextCount(), 0u);

	TestEnv.Subsystem->OnProjectileDetonationsBatch.Remove(DetHandle);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FProjectileStickySyncAndDetachTest,
	"GameplayMassProjectile.Sticky.AnimatedBoneZeroLagAndDetachPolicies",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FProjectileStickySyncAndDetachTest::RunTest(const FString& Parameters)
{
	UE::MassProjectile::Tests::FScopedTestWorld TestEnv;
	if (!TestTrue(TEXT("Test world initialized"), TestEnv.Init())) { return false; }

	// 1. Test zero-lag same-frame tracking & FallWithInheritedVelocity.
	{
		AActor* MovingHost = TestEnv.SpawnBlockingBox(FVector(250.0, 0.0, 100.0), FVector(50.0, 50.0, 50.0));
		TestNotNull(TEXT("MovingHost spawned"), MovingHost);

		UE::MassProjectile::StickyDetonationTests::FPrePhysicsMoveTick MoveTick;
		MoveTick.bCanEverTick = true;
		MoveTick.TickGroup = TG_PrePhysics;
		MoveTick.TargetActor = MovingHost;
		MoveTick.Velocity = FVector(0.0, 600.0, 0.0);
		MoveTick.bMoveEnabled = false;
		MoveTick.RegisterTickFunction(TestEnv.World->PersistentLevel);

		FProjectileCoreConfigSharedFragment CoreConfig;
		CoreConfig.InitialSpeed = 3000.0f;
		CoreConfig.MaxLifetime = 5.0f;
		CoreConfig.SkinOffsetCm = 1.0f;

		UMassEntityConfigAsset* FallConfig = UE::MassProjectile::Tests::MakeConfigAsset(TEXT("Sticky_FallConfig"), CoreConfig);
		UProjectileBallisticsTrait* Ballistics = NewObject<UProjectileBallisticsTrait>(FallConfig);
		FallConfig->GetMutableConfig().AddTrait(*Ballistics);
		UProjectileStickyTrait* Sticky = NewObject<UProjectileStickyTrait>(FallConfig);
		Sticky->StickyConfig.bStickToMovingActors = true;
		Sticky->StickyConfig.DetachPolicy = EProjectileDetachPolicy::FallWithInheritedVelocity;
		FallConfig->GetMutableConfig().AddTrait(*Sticky);

		TArray<FProjectileImpactEvent> Events;
		FDelegateHandle ImpactHandle = TestEnv.Subsystem->OnProjectileImpactsBatch.AddLambda(
			[&](TConstArrayView<FProjectileImpactEvent> InEvents)
			{
				Events.Append(InEvents.GetData(), InEvents.Num());
			});

		FProjectileLaunchRequest Req;
		Req.Config = FallConfig;
		Req.Origin = FVector(50.0, 0.0, 100.0);
		Req.Direction = FVector::ForwardVector;
		const FProjectileHandle Handle = TestEnv.Subsystem->LaunchProjectile(Req);

		for (int32 Step = 0; Step < 20 && Events.IsEmpty(); ++Step)
		{
			TestEnv.Tick(1.0f / 60.0f);
		}

		TestEqual(TEXT("Stuck event received"), Events.Num(), 1);
		if (Events.Num() == 1)
		{
			TestEqual(TEXT("ImpactType is Stuck"), Events[0].ImpactType, EProjectileImpactType::Stuck);
		}

		// Enable PrePhysics host movement and tick once: PostPhysics AttachmentSync must match on the EXACT same frame.
		MoveTick.bMoveEnabled = true;
		TestEnv.Tick(1.0f / 60.0f);
		TestEnv.Tick(1.0f / 60.0f);

		const FVector HostLoc = MovingHost->GetActorLocation();
		const FVector StuckLoc = TestEnv.EntityManager->GetFragmentDataChecked<FProjectileKinematicsFragment>(Handle.Entity).Location;
		TestTrue(TEXT("Stuck projectile Y tracks moving host with zero 1-frame lag"), FMath::IsNearlyEqual(StuckLoc.Y, HostLoc.Y, 0.1));

		// Destroy host -> triggers FallWithInheritedVelocity on PostPhysics, dispatched next PrePhysics.
		MoveTick.bMoveEnabled = false;
		MoveTick.UnRegisterTickFunction();
		Events.Reset();
		MovingHost->Destroy();

		TestEnv.Tick(1.0f / 60.0f);
		TestEnv.Tick(1.0f / 60.0f);

		bool bDetachedFound = false;
		for (const FProjectileImpactEvent& Event : Events)
		{
			if (Event.ImpactType == EProjectileImpactType::Detached)
			{
				bDetachedFound = true;
			}
		}
		TestTrue(TEXT("Detached event fired when host destroyed"), bDetachedFound);
		TestTrue(TEXT("Projectile still alive in flight after FallWithInheritedVelocity"), TestEnv.Subsystem->IsProjectileAlive(Handle));
		if (TestEnv.EntityManager->IsEntityActive(Handle.Entity))
		{
			const FProjectileKinematicsFragment& Kin = TestEnv.EntityManager->GetFragmentDataChecked<FProjectileKinematicsFragment>(Handle.Entity);
			TestTrue(TEXT("Inherited host Y velocity preserved"), FMath::IsNearlyEqual(Kin.Velocity.Y, 600.0f, 5.0f));
		}

		FProjectileCommand DestroyCmd;
		DestroyCmd.TargetHandle = Handle;
		DestroyCmd.Payload = FInstancedStruct::Make<FProjectileCmd_Destroy>();
		TestEnv.Subsystem->QueueCommand(DestroyCmd);
		TestEnv.Tick(1.0f / 60.0f);
		TestEnv.Subsystem->OnProjectileImpactsBatch.Remove(ImpactHandle);
	}

	// 2. Test Detonate detach policy.
	{
		AActor* FragileHost = TestEnv.SpawnBlockingBox(FVector(250.0, 500.0, 100.0), FVector(50.0, 50.0, 50.0));
		TestNotNull(TEXT("FragileHost spawned"), FragileHost);

		FProjectileCoreConfigSharedFragment CoreConfig;
		CoreConfig.InitialSpeed = 3000.0f;
		CoreConfig.MaxLifetime = 5.0f;

		UMassEntityConfigAsset* DetConfig = UE::MassProjectile::Tests::MakeConfigAsset(TEXT("Sticky_DetConfig"), CoreConfig);
		UProjectileStickyTrait* Sticky = NewObject<UProjectileStickyTrait>(DetConfig);
		Sticky->StickyConfig.DetachPolicy = EProjectileDetachPolicy::Detonate;
		DetConfig->GetMutableConfig().AddTrait(*Sticky);
		UProjectileDetonationTrait* Det = NewObject<UProjectileDetonationTrait>(DetConfig);
		Det->DetonationConfig.bDetonateOnTerminalImpact = false;
		DetConfig->GetMutableConfig().AddTrait(*Det);

		int32 DetCount = 0;
		FDelegateHandle DetHandle = TestEnv.Subsystem->OnProjectileDetonationsBatch.AddLambda(
			[&](TConstArrayView<FProjectileDetonationEvent> InEvents)
			{
				DetCount += InEvents.Num();
			});

		FProjectileLaunchRequest Req;
		Req.Config = DetConfig;
		Req.Origin = FVector(50.0, 500.0, 100.0);
		Req.Direction = FVector::ForwardVector;
		const FProjectileHandle Handle = TestEnv.Subsystem->LaunchProjectile(Req);

		for (int32 Step = 0; Step < 20; ++Step)
		{
			TestEnv.Tick(1.0f / 60.0f);
			if (TestEnv.EntityManager->IsEntityActive(Handle.Entity)
				&& TestEnv.EntityManager->DoesEntityHaveElement<FProjectileStuckTag>(Handle.Entity))
			{
				break;
			}
		}

		FragileHost->Destroy();
		TestEnv.Tick(1.0f / 60.0f);
		TestEnv.Tick(1.0f / 60.0f);

		TestEqual(TEXT("Detonate detach policy triggered 1 detonation"), DetCount, 1);
		TestFalse(TEXT("Projectile destroyed after detach detonation"), TestEnv.Subsystem->IsProjectileAlive(Handle));
		TestEqual(TEXT("Zero active contexts after detach detonation"), TestEnv.Subsystem->GetActiveContextCount(), 0u);
		TestEnv.Subsystem->OnProjectileDetonationsBatch.Remove(DetHandle);
	}

	return true;
}

#endif // WITH_AUTOMATION_TESTS
