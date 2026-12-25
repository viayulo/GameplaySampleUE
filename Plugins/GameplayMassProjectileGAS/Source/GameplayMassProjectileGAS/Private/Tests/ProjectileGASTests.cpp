#include "Misc/AutomationTest.h"
#include "Tests/ProjectileGASTestHelpers.h"

#include "AbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "Components/SphereComponent.h"
#include "Engine/EngineTypes.h"
#include "GameplayEffectExtension.h"
#include "GameplayEffectTypes.h"
#include "NativeGameplayTags.h"
#include "ProjectileGASTags.h"
#include "ScalableFloat.h"

namespace UE::MassProjectile::GASTestTags
{
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Tag_TestSourceTag, "Projectile.GASTest.SourceActive");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Tag_TestReactionCue, "GameplayCue.Projectile.GASTest.Reaction");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Tag_TestHeal, "Projectile.GASTest.Heal");
}

UProjectileGASTestAttributeSet::UProjectileGASTestAttributeSet()
{
	InitHealth(100.0f);
}

void UProjectileGASTestAttributeSet::PostGameplayEffectExecute(const FGameplayEffectModCallbackData& Data)
{
	Super::PostGameplayEffectExecute(Data);

	FProjectileGASRecordedEffect& Entry = RecordedEffects.AddDefaulted_GetRef();
	const FGameplayEffectContextHandle& CtxHandle = Data.EffectSpec.GetContext();
	Entry.Context = CtxHandle; // Hold both contexts while checking their identities.
	if (const FHitResult* HitPtr = CtxHandle.GetHitResult())
	{
		Entry.HitResult = *HitPtr;
		Entry.BoneName = HitPtr->BoneName;
	}
	Entry.bHasOrigin = CtxHandle.HasOrigin();
	Entry.Origin = CtxHandle.GetOrigin();
	Entry.Instigator = CtxHandle.GetInstigator();
	Entry.SourceObject = CtxHandle.GetSourceObject();

	if (ExpectedSourceTag.IsValid())
	{
		if (const FGameplayTagContainer* AggTags = Data.EffectSpec.CapturedSourceTags.GetAggregatedTags())
		{
			Entry.bHasCapturedTag = AggTags->HasTagExact(ExpectedSourceTag);
		}
	}

	Entry.Distance = Data.EffectSpec.GetSetByCallerMagnitude(UE::MassProjectile::GASTags::SetByCaller_Projectile_Distance, false, -1.0f);
	Entry.SpeedRatio = Data.EffectSpec.GetSetByCallerMagnitude(UE::MassProjectile::GASTags::SetByCaller_Projectile_SpeedRatio, false, -1.0f);
	Entry.PenetrationCount = Data.EffectSpec.GetSetByCallerMagnitude(UE::MassProjectile::GASTags::SetByCaller_Projectile_PenetrationCount, false, -1.0f);
	Entry.BounceCount = Data.EffectSpec.GetSetByCallerMagnitude(UE::MassProjectile::GASTags::SetByCaller_Projectile_BounceCount, false, -1.0f);
	Entry.ExplosionDistanceRatio = Data.EffectSpec.GetSetByCallerMagnitude(UE::MassProjectile::GASTags::SetByCaller_Projectile_ExplosionDistanceRatio, false, -1.0f);
	Entry.SprayStrength = Data.EffectSpec.GetSetByCallerMagnitude(UE::MassProjectile::GASTags::SetByCaller_Projectile_SprayStrength, false, -1.f);
	Entry.AreaStrength = Data.EffectSpec.GetSetByCallerMagnitude(UE::MassProjectile::GASTags::SetByCaller_Projectile_AreaStrength, false, -1.f);
}

UProjectileGASTestDamageGE::UProjectileGASTestDamageGE()
{
	DurationPolicy = EGameplayEffectDurationType::Instant;

	FGameplayModifierInfo ModInfo;
	ModInfo.Attribute = UProjectileGASTestAttributeSet::GetHealthAttribute();
	ModInfo.ModifierOp = EGameplayModOp::Additive;
	ModInfo.ModifierMagnitude = FGameplayEffectModifierMagnitude(FScalableFloat(-10.0f));
	Modifiers.Add(ModInfo);
}

UProjectileGASTestAreaGE::UProjectileGASTestAreaGE()
{
	DurationPolicy = EGameplayEffectDurationType::Infinite;
	auto& Modifier{ Modifiers.AddDefaulted_GetRef() };
	Modifier.Attribute = UProjectileGASTestAttributeSet::GetHealthAttribute();
	Modifier.ModifierOp = EGameplayModOp::Additive;
	Modifier.ModifierMagnitude = FGameplayEffectModifierMagnitude{ FScalableFloat{ -5.f } };
}

UProjectileGASTestHealGE::UProjectileGASTestHealGE()
{
	DurationPolicy = EGameplayEffectDurationType::Instant;
	auto& Modifier{ Modifiers.AddDefaulted_GetRef() };
	Modifier.Attribute = UProjectileGASTestAttributeSet::GetHealthAttribute();
	Modifier.ModifierOp = EGameplayModOp::Additive;
	FSetByCallerFloat Heal;
	Heal.DataTag = UE::MassProjectile::GASTestTags::Tag_TestHeal;
	Modifier.ModifierMagnitude = FGameplayEffectModifierMagnitude{ Heal };
}

UProjectileGASTestInvalidCueGE::UProjectileGASTestInvalidCueGE()
{
	DurationPolicy = EGameplayEffectDurationType::Instant;

	FGameplayModifierInfo ModInfo;
	ModInfo.Attribute = UProjectileGASTestAttributeSet::GetHealthAttribute();
	ModInfo.ModifierOp = EGameplayModOp::Additive;
	ModInfo.ModifierMagnitude = FGameplayEffectModifierMagnitude(FScalableFloat(-10.0f));
	Modifiers.Add(ModInfo);

	FGameplayEffectCue InvalidCue;
	InvalidCue.GameplayCueTags.AddTag(UE::MassProjectile::GASTestTags::Tag_TestReactionCue);
	GameplayCues.Add(InvalidCue);
}

AProjectileGASTestActor::AProjectileGASTestActor()
{
	CollisionSphere = CreateDefaultSubobject<USphereComponent>(TEXT("CollisionSphere"));
	CollisionSphere->InitSphereRadius(30.0f);
	CollisionSphere->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	CollisionSphere->SetCollisionObjectType(ECC_Pawn);
	CollisionSphere->SetCollisionResponseToAllChannels(ECR_Block);
	SetRootComponent(CollisionSphere);

	OwnedASC = CreateDefaultSubobject<UAbilitySystemComponent>(TEXT("OwnedASC"));
	AttributeSet = CreateDefaultSubobject<UProjectileGASTestAttributeSet>(TEXT("AttributeSet"));
}

UAbilitySystemComponent* AProjectileGASTestActor::GetAbilitySystemComponent() const
{
	return ExternalASCOverride ? ExternalASCOverride.Get() : OwnedASC.Get();
}

bool UProjectileGASTestTargetFilter::ShouldAffectTarget_Implementation(AActor* Instigator, AActor* TargetActor, UObject* SourceObject) const
{
	return TargetActor != BlockedActor.Get();
}

#if WITH_AUTOMATION_TESTS

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "CoreTypes.h"
#include "Engine/EngineBaseTypes.h"
#include "Engine/World.h"
#include "MassEntityConfigAsset.h"
#include "MassEntityManager.h"
#include "MassEntitySubsystem.h"
#include "Math/UnrealMathUtility.h"
#include "Math/Vector.h"
#include "ProjectileAreaEffect.h"
#include "ProjectileAreaEffectTrait.h"
#include "ProjectileBeam.h"
#include "ProjectileSpray.h"
#include "ProjectileWaterStream.h"
#include "ProjectileCoreTrait.h"
#include "ProjectileDetonationTrait.h"
#include "ProjectileFragments.h"
#include "ProjectileGASBridgeSubsystem.h"
#include "ProjectileGASEffectTrait.h"
#include "ProjectileGASTypes.h"
#include "ProjectileLagCompensatedComponent.h"
#include "ProjectileNetClock.h"
#include "Containers/ArrayView.h"
#include "ProjectileNetComponent.h"
#include "ProjectileNetConfigRegistry.h"
#include "ProjectileNetTypes.h"
#include "ProjectilePenetrationTrait.h"
#include "ProjectileTypes.h"
#include "ProjectileWorldSubsystem.h"
#include "StructUtils/InstancedStruct.h"
#include "Templates/Casts.h"
#include "Templates/SharedPointer.h"
#include "Tests/AutomationCommon.h"
#include "UObject/NameTypes.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"
#if WITH_EDITOR
#include "Misc/DataValidation.h"
#endif

namespace UE::MassProjectile::GASTests
{
	class FGASMockNetClock final : public IProjectileNetClock
	{
	public:
		double CurrentServerTime{1.0};
		float PlayerRttSeconds{0.0f};

		virtual double GetServerTimeSeconds(const UWorld*) const override { return CurrentServerTime; }
		virtual float GetPlayerRttSeconds(const APlayerController*) const override { return PlayerRttSeconds; }
	};

	[[nodiscard]] static UMassEntityConfigAsset* MakeConfig(const FProjectileCoreConfigSharedFragment& Core,
		const FProjectileNetConfigSharedFragment& Net = {})
	{
		auto* Config{ NewObject<UMassEntityConfigAsset>() };
		auto* Trait{ NewObject<UProjectileCoreTrait>(Config) };
		Trait->CoreConfig = Core;
		Trait->NetConfig = Net;
		Config->GetMutableConfig().AddTrait(*Trait);
		return Config;
	}

	struct [[nodiscard]] FScopedGASWorld
	{
		FTestWorldWrapper Wrapper;
		UWorld* World{nullptr};
		UProjectileWorldSubsystem* ProjectileSubsystem{nullptr};
		UProjectileGASBridgeSubsystem* GASBridge{nullptr};
		FMassEntityManager* EntityManager{nullptr};

		[[nodiscard]] bool Init(ENetMode InNetMode = NM_Standalone)
		{
			UAbilitySystemGlobals& Globals = UAbilitySystemGlobals::Get();
			if (!Globals.IsAbilitySystemGlobalsInitialized())
			{
				Globals.InitGlobalData();
			}

			if (!Wrapper.CreateTestWorld(EWorldType::Game) || !Wrapper.BeginPlayInTestWorld())
			{
				return false;
			}
			World = Wrapper.GetTestWorld();
			if (!World)
			{
				return false;
			}

			ProjectileSubsystem = World->GetSubsystem<UProjectileWorldSubsystem>();
			GASBridge = World->GetSubsystem<UProjectileGASBridgeSubsystem>();
			UMassEntitySubsystem* MassEntitySubsystem = World->GetSubsystem<UMassEntitySubsystem>();
			EntityManager = MassEntitySubsystem ? &MassEntitySubsystem->GetMutableEntityManager() : nullptr;
			if (ProjectileSubsystem && InNetMode != NM_Standalone)
			{
				ProjectileSubsystem->SetNetModeOverrideForTests(InNetMode);
			}
			return ProjectileSubsystem != nullptr && GASBridge != nullptr && EntityManager != nullptr;
		}

		~FScopedGASWorld()
		{
			if (GASBridge)
			{
				GASBridge->SetTargetFilter(nullptr);
				GASBridge->ResetExecutedCueStatsForTests();
			}
			if (ProjectileSubsystem)
			{
				ProjectileSubsystem->SetNetClock(nullptr);
				ProjectileSubsystem->ClearNetModeOverrideForTests();
				ProjectileSubsystem->SetSimulateDedicatedServerForTests(false);
			}
		}

		bool Tick(float DeltaTime = 1.0f / 60.0f)
		{
			const bool bOk = Wrapper.TickTestWorld(DeltaTime);
			if (bOk && ProjectileSubsystem && EntityManager && ProjectileSubsystem->IsNetworkedWorld() && World && World->GetNetMode() == NM_Standalone)
			{
				if (ProjectileSubsystem->IsAuthoritativeWorld())
				{
					ProjectileSubsystem->RecordLagCompFrame();
				}
				ProjectileSubsystem->FlushNetworkSend(*EntityManager, DeltaTime);
			}
			return bOk;
		}

		AProjectileGASTestActor* SpawnGASActor(const FVector& Location, float InitialHealth = 100.0f, UAbilitySystemComponent* SharedASC = nullptr)
		{
			FActorSpawnParameters SpawnParams;
			SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			AProjectileGASTestActor* Actor = World->SpawnActor<AProjectileGASTestActor>(AProjectileGASTestActor::StaticClass(), Location, FRotator::ZeroRotator, SpawnParams);
			if (Actor)
			{
				if (SharedASC)
				{
					Actor->ExternalASCOverride = SharedASC;
				}
				else if (Actor->OwnedASC)
				{
					Actor->OwnedASC->InitAbilityActorInfo(Actor, Actor);
					Actor->AttributeSet->InitHealth(InitialHealth);
				}
			}
			return Actor;
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FProjectileGASAreaTest, "GameplayMassProjectile.GAS.Area.EntryPulseExit",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FProjectileGASAreaTest::RunTest(const FString& Parameters)
{
	using namespace UE::MassProjectile::GASTests;
	FScopedGASWorld Env;
	if (!TestTrue(TEXT("Gas world"), Env.Init())) return false;
	auto* Shooter{ Env.SpawnGASActor(FVector::ZeroVector) };
	auto* Target{ Env.SpawnGASActor(FVector{ 150.0, 0.0, 0.0 }) };
	auto* Shared{ Env.SpawnGASActor(FVector{ 150.0, 100.0, 0.0 }, 100.f, Target->OwnedASC) };
	auto* Excluded{ Env.SpawnGASActor(FVector{ 100.0, -100.0, 0.0 }) };
	auto* Filter{ NewObject<UProjectileGASTestTargetFilter>() };
	Filter->BlockedActor = Excluded;
	Env.GASBridge->SetTargetFilter(Filter);
	FProjectileCoreConfigSharedFragment Core;
	Core.InitialSpeed = 1000.f;
	Core.MaxLifetime = 0.05f;
	FProjectileLaunchRequest Request;
	Request.Config = MakeConfig(Core);
	Request.Instigator = Shooter;
	Request.SourceObject = Shooter;
	Request.ActorsToIgnore.Add(Shooter);
	auto* Trait{ NewObject<UProjectileAreaEffectTrait>(Request.Config) };
	Trait->AreaConfig.bOnExpiry = true;
	Trait->AreaConfig.Settings.Shape = EProjectileAreaShape::Sphere;
	Trait->AreaConfig.Settings.bRequireLineOfSight = false;
	Trait->AreaConfig.Settings.Duration = 0.42f;
	Trait->AreaConfig.Settings.PulseInterval = 0.5f;
	Request.Config->GetMutableConfig().AddTrait(*Trait);
	auto* Effects{ NewObject<UProjectileGASEffectTrait>(Request.Config) };
	Effects->EffectConfig.AreaEnterEffectClass = UProjectileGASTestAreaGE::StaticClass();
	Effects->EffectConfig.AreaPulseEffectClass = UProjectileGASTestDamageGE::StaticClass();
	Request.Config->GetMutableConfig().AddTrait(*Effects);
	auto& Payload{ Request.CustomPayload.InitializeAs<FProjectileGASPayload>() };
	Payload.AreaExitSpec = Shooter->OwnedASC->MakeOutgoingSpec(UProjectileGASTestHealGE::StaticClass(), 1.f, Shooter->OwnedASC->MakeEffectContext());
	if (!TestTrue(TEXT("Exit spec"), Payload.AreaExitSpec.IsValid())) return false;
	Payload.AreaExitSpec.Data->SetSetByCallerMagnitude(UE::MassProjectile::GASTestTags::Tag_TestHeal, 2.f);
	AProjectileAreaEffect* Zone{};
	Env.ProjectileSubsystem->OnProjectileAreaCreated.AddLambda([&](AProjectileAreaEffect& Area, FMassEntityHandle) { Zone = &Area; });
	const auto Shot{ Env.ProjectileSubsystem->LaunchProjectile(Request) };
	if (!TestTrue(TEXT("Gas projectile launched"), Shot.IsValid())) return false;
	Request.CustomPayload.Reset();
	for (int32 Frame{}; !Zone && Frame < 15; ++Frame) Env.Tick();
	if (!TestNotNull(TEXT("Expiry creates gas"), Zone)) return false;
	Env.Tick(0.04f);
	TestEqual(TEXT("One enter modifier and one pulse per ASC"), Target->AttributeSet->GetHealth(), 85.f);
	TestEqual(TEXT("Filter respected"), Excluded->AttributeSet->GetHealth(), 100.f);
	TestEqual(TEXT("Shooter ignored"), Shooter->AttributeSet->GetHealth(), 100.f);
	TestEqual(TEXT("Payload outlives flight context"), Env.ProjectileSubsystem->GetActiveContextCount(), 0u);
	Target->SetActorLocation(FVector{ 600.0, 0.0, 0.0 });
	Env.Tick(0.11f);
	TestEqual(TEXT("Remaining shared actor keeps enter effect"), Target->AttributeSet->GetHealth(), 85.f);
	Shared->SetActorLocation(FVector{ 650.0, 0.0, 0.0 });
	Env.Tick(0.11f);
	TestEqual(TEXT("Exit removes modifier and adds 2 health"), Target->AttributeSet->GetHealth(), 92.f);
	Target->SetActorLocation(FVector{ 150.0, 0.0, 0.0 });
	Env.Tick(0.11f);
	TestEqual(TEXT("Re-entry without extra pulse"), Target->AttributeSet->GetHealth(), 87.f);
	Env.Tick(0.11f);
	TestFalse(TEXT("Expired gas removed"), IsValid(Zone));
	TestEqual(TEXT("Expiry removes enter handle and executes exit once"), Target->AttributeSet->GetHealth(), 94.f);
	const auto& Recorded{ Target->AttributeSet->RecordedEffects };
	TestTrue(TEXT("Area strength, origin and shooter preserved"), Recorded.Num() == 3 && Recorded[0].AreaStrength == 1.f
		&& Recorded[0].bHasOrigin && Recorded[0].Instigator == Shooter && Recorded[0].SourceObject == Shooter);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FProjectileGASAreaOverlapTest, "GameplayMassProjectile.GAS.Area.OverlappingZones",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FProjectileGASAreaOverlapTest::RunTest(const FString& Parameters)
{
	using namespace UE::MassProjectile::GASTests;
	FScopedGASWorld Env;
	if (!TestTrue(TEXT("Overlap world"), Env.Init())) return false;
	auto* Shooter{ Env.SpawnGASActor(FVector::ZeroVector) };
	auto* Target{ Env.SpawnGASActor(FVector{ 130.0, 0.0, 0.0 }, 50.f) };
	FProjectileLaunchRequest Request;
	Request.Instigator = Shooter;
	Request.SourceObject = Shooter;
	FProjectileAreaConfigSharedFragment Config;
	Config.Settings.Radius = 200.f;
	Config.Settings.EdgeStrength = 0.f;
	auto& Payload{ Request.CustomPayload.InitializeAs<FProjectileGASPayload>() };
	Payload.AreaEnterSpec = Shooter->OwnedASC->MakeOutgoingSpec(UProjectileGASTestAreaGE::StaticClass(), 1.f, Shooter->OwnedASC->MakeEffectContext());
	auto* First{ AProjectileAreaEffect::Create(*Env.World, Request, Config) };
	Payload.AreaPulseSpec = Shooter->OwnedASC->MakeOutgoingSpec(UProjectileGASTestHealGE::StaticClass(), 1.f, Shooter->OwnedASC->MakeEffectContext());
	if (!TestTrue(TEXT("Pulse spec"), Payload.AreaPulseSpec.IsValid())) return false;
	Payload.AreaMagnitudeTag = UE::MassProjectile::GASTestTags::Tag_TestHeal;
	Payload.AreaPulseSpec.Data->SetSetByCallerMagnitude(Payload.AreaMagnitudeTag, 8.f);
	auto* Second{ AProjectileAreaEffect::Create(*Env.World, Request, Config) };
	if (!TestTrue(TEXT("Two zones"), First && Second && First != Second)) return false;
	Env.Tick(0.05f);
	TestEqual(TEXT("Two independent modifiers and half-strength pulse"), Target->AttributeSet->GetHealth(), 44.f);
	First->StopArea();
	TestEqual(TEXT("Stopping one leaves the other active"), Target->AttributeSet->GetHealth(), 49.f);
	Second->StopArea();
	TestEqual(TEXT("Only permanent healing remains"), Target->AttributeSet->GetHealth(), 54.f);
	TestEqual(TEXT("Template spec unchanged"), Payload.AreaPulseSpec.Data->GetSetByCallerMagnitude(Payload.AreaMagnitudeTag), 8.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FProjectileGASSprayTest, "GameplayMassProjectile.GAS.Spray.DamageAndHealing",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FProjectileGASSprayTest::RunTest(const FString& Parameters)
{
	using namespace UE::MassProjectile::GASTests;
	FScopedGASWorld Env;
	if (!TestTrue(TEXT("Spray GAS world"), Env.Init())) return false;
	auto* Shooter{ Env.SpawnGASActor(FVector::ZeroVector) };
	auto* Near{ Env.SpawnGASActor(FVector{ 230.0, 0.0, 0.0 }, 50.f) };
	auto* Far{ Env.SpawnGASActor(FVector{ 410.0, 100.0, 0.0 }, 50.f) };
	Env.SpawnGASActor(FVector{ 600.0, -120.0, 0.0 }, 50.f, Near->OwnedASC);
	auto* Blocked{ Env.SpawnGASActor(FVector{ 450.0, 0.0, 120.0 }, 50.f) };
	auto* Filter{ NewObject<UProjectileGASTestTargetFilter>() };
	Filter->BlockedActor = Blocked;
	Env.GASBridge->SetTargetFilter(Filter);

	FProjectileLaunchRequest Request;
	Request.Config = MakeConfig({});
	Request.Instigator = Shooter;
	Request.SourceObject = Shooter;
	Request.ActorsToIgnore.Add(Shooter);
	auto* Trait{ NewObject<UProjectileGASEffectTrait>(Request.Config) };
	Trait->EffectConfig.ImpactEffectClass = UProjectileGASTestDamageGE::StaticClass();
	Request.Config->GetMutableConfig().AddTrait(*Trait);
	auto* Spray{ Cast<AProjectileSpray>(AProjectileBeam::Create(Request, AProjectileSpray::StaticClass(), 0.f,
		FProjectileBeamAim::CreateLambda([](FVector& Origin, FVector& Direction)
		{
			Origin = FVector::ZeroVector;
			Direction = FVector::ForwardVector;
			return true;
		}))) };
	if (!TestNotNull(TEXT("Held spray"), Spray)) return false;
	TestTrue(TEXT("Flame pulse"), Spray->FirePulse(FVector::ZeroVector, FVector::ForwardVector, {}));
	Env.Tick(0.2f);
	TestEqual(TEXT("One damage application per ASC"), Near->AttributeSet->GetHealth(), 40.f);
	TestEqual(TEXT("Both visible targets damaged"), Far->AttributeSet->GetHealth(), 40.f);
	TestEqual(TEXT("Excluded target untouched"), Blocked->AttributeSet->GetHealth(), 50.f);

	Spray->EndStrength = 0.5f;
	FProjectileGASPayload Heal;
	Heal.SprayMagnitudeTag = UE::MassProjectile::GASTestTags::Tag_TestHeal;
	Heal.ImpactEffectSpec = Shooter->OwnedASC->MakeOutgoingSpec(UProjectileGASTestHealGE::StaticClass(), 1.f, Shooter->OwnedASC->MakeEffectContext());
	if (!TestTrue(TEXT("Healing spec"), Heal.ImpactEffectSpec.IsValid())) return false;
	Heal.ImpactEffectSpec.Data->SetSetByCallerMagnitude(Heal.SprayMagnitudeTag, 16.f);
	TestTrue(TEXT("Healing pulse"), Spray->FirePulse(FVector::ZeroVector, FVector::ForwardVector, FInstancedStruct::Make(Heal)));
	Spray->StopBeam();
	TestEqual(TEXT("Closest contact gets 87.5 percent healing"), Near->AttributeSet->GetHealth(), 54.f);
	TestTrue(TEXT("Less healing with depth"), Far->AttributeSet->GetHealth() > 51.f && Far->AttributeSet->GetHealth() < 53.f);
	TestEqual(TEXT("Healing respects filter"), Blocked->AttributeSet->GetHealth(), 50.f);
	TestEqual(TEXT("Source magnitude preserved"), Heal.ImpactEffectSpec.Data->GetSetByCallerMagnitude(Heal.SprayMagnitudeTag), 16.f);
	const auto& Effects{ Near->AttributeSet->RecordedEffects };
	TestTrue(TEXT("One independent strength per contact"), Effects.Num() == 2 && Effects[0].SprayStrength == 1.f
		&& FMath::IsNearlyEqual(Effects[1].SprayStrength, 0.875f) && Effects[1].HitResult.GetActor() == Near);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FProjectileGASWaterTest,
	"GameplayMassProjectile.GAS.Water.PaidFlight",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FProjectileGASWaterTest::RunTest(const FString& Parameters)
{
	using namespace UE::MassProjectile::GASTests;
	FScopedGASWorld Env;
	if (!TestTrue(TEXT("Water GAS world"), Env.Init())) return false;
	auto* Shooter{ Env.SpawnGASActor(FVector::ZeroVector) };
	auto* Target{ Env.SpawnGASActor(FVector{ 300.0, 0.0, -50.0 }) };
	FProjectileCoreConfigSharedFragment Settings;
	Settings.InitialSpeed = 1000.f;
	FProjectileLaunchRequest Request;
	Request.Config = MakeConfig(Settings);
	Request.Instigator = Shooter;
	Request.SourceObject = Shooter;
	Request.ActorsToIgnore.Add(Shooter);
	auto* Trait{ NewObject<UProjectileGASEffectTrait>(Request.Config) };
	Trait->EffectConfig.ImpactEffectClass = UProjectileGASTestDamageGE::StaticClass();
	Request.Config->GetMutableConfig().AddTrait(*Trait);
	auto* Stream{ AProjectileBeam::Create(Request, AProjectileWaterStream::StaticClass(), 0.f,
		FProjectileBeamAim::CreateLambda([](FVector& Origin, FVector& Direction)
		{
			Origin = FVector::ZeroVector;
			Direction = FVector::ForwardVector;
			return true;
		})) };
	if (!TestNotNull(TEXT("Externally paced water"), Stream)) return false;
	TestTrue(TEXT("First paid packet"), Stream->FirePulse(Request.Origin, Request.Direction, {}));
	Env.Tick(0.15f);
	FProjectileGASPayload Payload;
	Payload.AdditionalEffectSpecs.Add(Shooter->OwnedASC->MakeOutgoingSpec(
		UProjectileGASTestDamageGE::StaticClass(), 1.f, Shooter->OwnedASC->MakeEffectContext()));
	TestTrue(TEXT("Second packet with independent payload"),
		Stream->FirePulse(Request.Origin, Request.Direction, FInstancedStruct::Make(Payload)));
	Stream->StopBeam();
	TestEqual(TEXT("No hitscan effects"), Target->AttributeSet->GetHealth(), 100.f);
	Env.Tick(0.18f);
	TestEqual(TEXT("Fallback on first arrival"), Target->AttributeSet->GetHealth(), 90.f);
	Env.Tick(0.16f);
	TestEqual(TEXT("Additional spec only on second arrival"), Target->AttributeSet->GetHealth(), 70.f);
	Env.Tick(0.2f);
	TestEqual(TEXT("No effects from cosmetic samples"), Target->AttributeSet->RecordedEffects.Num(), 3);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FProjectileGASBeamTest,
	"GameplayMassProjectile.GAS.Beam.CommittedPulses",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FProjectileGASBeamTest::RunTest(const FString& Parameters)
{
	using namespace UE::MassProjectile::GASTests;
	FScopedGASWorld Env;
	if (!TestTrue(TEXT("Beam GAS world"), Env.Init())) return false;
	auto* Shooter{ Env.SpawnGASActor(FVector::ZeroVector) };
	auto* Target{ Env.SpawnGASActor(FVector{ 250.0, 0.0, 0.0 }) };
	auto* Config{ MakeConfig({}) };
	auto* Trait{ NewObject<UProjectileGASEffectTrait>(Config) };
	Trait->EffectConfig.ImpactEffectClass = UProjectileGASTestDamageGE::StaticClass();
	Config->GetMutableConfig().AddTrait(*Trait);
	FProjectileLaunchRequest Request;
	Request.Config = Config;
	Request.Instigator = Shooter;
	Request.SourceObject = Shooter;
	Request.ActorsToIgnore.Add(Shooter);
	auto* Beam{ AProjectileBeam::Create(Request, nullptr, 0.f, FProjectileBeamAim::CreateLambda(
		[](FVector& Origin, FVector& Direction)
		{
			Origin = FVector::ZeroVector;
			Direction = FVector::ForwardVector;
			return true;
		})) };
	if (!TestNotNull(TEXT("Externally paced beam"), Beam)) return false;
	TestTrue(TEXT("Paid pulse"), Beam->FirePulse(Request.Origin, Request.Direction, {}));
	TestEqual(TEXT("Trait effect without a flight entity"), Target->AttributeSet->GetHealth(), 90.f);
	Env.Tick(0.25f);
	TestEqual(TEXT("Visual tracking does not apply effects"), Target->AttributeSet->GetHealth(), 90.f);

	auto* Filter{ NewObject<UProjectileGASTestTargetFilter>() };
	Filter->BlockedActor = Target;
	Env.GASBridge->SetTargetFilter(Filter);
	TestTrue(TEXT("Filtered contact"), Beam->FirePulse(Request.Origin, Request.Direction, {}));
	TestEqual(TEXT("Filter respected"), Target->AttributeSet->GetHealth(), 90.f);
	Env.GASBridge->SetTargetFilter(nullptr);

	FProjectileGASPayload Payload;
	Payload.ImpactEffectSpec = Shooter->OwnedASC->MakeOutgoingSpec(
		UProjectileGASTestDamageGE::StaticClass(), 1.f, Shooter->OwnedASC->MakeEffectContext());
	TestTrue(TEXT("Payload pulse"), Beam->FirePulse(Request.Origin, Request.Direction, FInstancedStruct::Make(Payload)));
	TestEqual(TEXT("Payload replaces fallback exactly once"), Target->AttributeSet->GetHealth(), 80.f);
	const auto& Records{ Target->AttributeSet->RecordedEffects };
	if (TestEqual(TEXT("Two applied effects"), Records.Num(), 2))
	{
		TestTrue(TEXT("Independent spec contexts"), Records[0].Context.Get() != Records[1].Context.Get());
		TestTrue(TEXT("Distance at beam contact"), FMath::IsNearlyEqual(Records[1].Distance, 220.f, 0.1f));
		TestTrue(TEXT("Source identity"), Records[1].SourceObject == Shooter);
	}
	Beam->StopBeam();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FProjectileGASMultiTargetIsolationTest,
	"GameplayMassProjectile.GAS.MultiTargetPenetrationAndAoEIsolation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FProjectileGASMultiTargetIsolationTest::RunTest(const FString& Parameters)
{
	UE::MassProjectile::GASTests::FScopedGASWorld WorldCtx;
	if (!WorldCtx.Init(NM_Standalone))
	{
		AddError(TEXT("Failed to initialize GAS world."));
		return false;
	}

	AProjectileGASTestActor* Shooter = WorldCtx.SpawnGASActor(FVector::ZeroVector);
	AProjectileGASTestActor* TargetA = WorldCtx.SpawnGASActor(FVector(250.0, 0.0, 0.0), 100.0f);
	AProjectileGASTestActor* TargetB = WorldCtx.SpawnGASActor(FVector(550.0, 0.0, 0.0), 100.0f);

	// Part 1: Multi-target penetration spec & context isolation.
	FProjectileCoreConfigSharedFragment PenCore;
	PenCore.InitialSpeed = 30000.0f;
	PenCore.MaxRange = 2000.0f;
	PenCore.MaxResolveIterationsPerFrame = 4;

	auto* PenConfigAsset{ UE::MassProjectile::GASTests::MakeConfig(PenCore) };

	UProjectilePenetrationTrait* PenTrait = NewObject<UProjectilePenetrationTrait>(PenConfigAsset, TEXT("PenTrait"), RF_Transient);
	PenTrait->InitialPower = 500.0f;
	PenTrait->EnergyLossPerCm = 0.5f;
	PenTrait->MinExitSpeed = 50.0f;
	PenConfigAsset->GetMutableConfig().AddTrait(*PenTrait);

	FGameplayEffectContextHandle OriginalCtx = Shooter->OwnedASC->MakeEffectContext();
	FGameplayEffectSpecHandle ImpactSpecHandle = Shooter->OwnedASC->MakeOutgoingSpec(UProjectileGASTestDamageGE::StaticClass(), 1.0f, OriginalCtx);
	TestTrue(TEXT("ImpactSpecHandle valid"), ImpactSpecHandle.IsValid());

	FProjectileGASPayload Payload;
	Payload.ImpactEffectSpec = ImpactSpecHandle;

	FProjectileLaunchRequest PenReq;
	PenReq.Config = PenConfigAsset;
	PenReq.Origin = FVector::ZeroVector;
	PenReq.Direction = FVector::ForwardVector;
	PenReq.Instigator = Shooter;
	PenReq.ActorsToIgnore.Add(Shooter);
	PenReq.CustomPayload = FInstancedStruct::Make(Payload);

	TestTrue(TEXT("Projectile launched"), WorldCtx.ProjectileSubsystem->LaunchProjectile(PenReq).IsValid());
	WorldCtx.Tick(0.05f);

	TestEqual(TEXT("TargetA recorded 1 impact effect"), TargetA->AttributeSet->RecordedEffects.Num(), 1);
	TestEqual(TEXT("TargetB recorded 1 impact effect"), TargetB->AttributeSet->RecordedEffects.Num(), 1);
	TestTrue(TEXT("TargetA health reduced to 90"), FMath::IsNearlyEqual(TargetA->AttributeSet->GetHealth(), 90.0f, 0.1f));
	TestTrue(TEXT("TargetB health reduced to 90"), FMath::IsNearlyEqual(TargetB->AttributeSet->GetHealth(), 90.0f, 0.1f));

	if (TargetA->AttributeSet->RecordedEffects.Num() == 1 && TargetB->AttributeSet->RecordedEffects.Num() == 1)
	{
		const FProjectileGASRecordedEffect& RecA = TargetA->AttributeSet->RecordedEffects[0];
		const FProjectileGASRecordedEffect& RecB = TargetB->AttributeSet->RecordedEffects[0];

		TestTrue(TEXT("TargetA context differs from original"), RecA.Context.Get() != OriginalCtx.Get() && RecA.Context.Get() != nullptr);
		TestTrue(TEXT("TargetB context differs from original"), RecB.Context.Get() != OriginalCtx.Get() && RecB.Context.Get() != nullptr);
		TestTrue(TEXT("TargetA and TargetB have independent cloned contexts"), RecA.Context.Get() != RecB.Context.Get());
		TestNull(TEXT("Original template spec context was not mutated with a HitResult"), ImpactSpecHandle.Data->GetContext().GetHitResult());
		TestEqual(TEXT("TargetA hit actor is TargetA"), RecA.HitResult.GetActor(), static_cast<AActor*>(TargetA));
		TestEqual(TEXT("TargetB hit actor is TargetB"), RecB.HitResult.GetActor(), static_cast<AActor*>(TargetB));
		TestTrue(TEXT("TargetB traveled farther than TargetA"), RecB.Distance > RecA.Distance);
		TestEqual(TEXT("TargetA PenetrationCount == 1"), RecA.PenetrationCount, 1.0f);
		TestEqual(TEXT("TargetB PenetrationCount == 2"), RecB.PenetrationCount, 2.0f);
	}

	// Part 2: AoE detonation: ASC dedupe, IProjectileTargetFilter, radial falloff, and context isolation.
	TargetA->AttributeSet->RecordedEffects.Reset();
	TargetB->AttributeSet->RecordedEffects.Reset();

	AProjectileGASTestActor* AoEClose = WorldCtx.SpawnGASActor(FVector(2000.0, 50.0, 0.0), 100.0f);
	AProjectileGASTestActor* AoEFar = WorldCtx.SpawnGASActor(FVector(2000.0, 200.0, 0.0), 100.0f);
	AProjectileGASTestActor* AoEBlocked = WorldCtx.SpawnGASActor(FVector(2000.0, -50.0, 0.0), 100.0f);
	AProjectileGASTestActor* AoESharedASC = WorldCtx.SpawnGASActor(FVector(2000.0, 75.0, 0.0), 100.0f, AoEClose->OwnedASC);

	UProjectileGASTestTargetFilter* TargetFilter = NewObject<UProjectileGASTestTargetFilter>(GetTransientPackage(), TEXT("GASFilter"), RF_Transient);
	TargetFilter->BlockedActor = AoEBlocked;
	WorldCtx.GASBridge->SetTargetFilter(TargetFilter);

	FProjectileCoreConfigSharedFragment DetCore;
	DetCore.InitialSpeed = 6000.0f;
	DetCore.MaxRange = 5000.0f;

	FProjectileDetonationConfigSharedFragment DetCfg;
	DetCfg.ExplosionRadius = 300.0f;
	DetCfg.bRequireLineOfSight = false;
	DetCfg.bDetonateOnTerminalImpact = true;

	FProjectileGASEffectConfigSharedFragment DetGAS;
	DetGAS.DetonationEffectClass = UProjectileGASTestDamageGE::StaticClass();

	auto* DetConfigAsset{ UE::MassProjectile::GASTests::MakeConfig(DetCore) };

	UProjectileDetonationTrait* DetTrait = NewObject<UProjectileDetonationTrait>(DetConfigAsset, TEXT("DetTrait"), RF_Transient);
	DetTrait->DetonationConfig = DetCfg;
	DetConfigAsset->GetMutableConfig().AddTrait(*DetTrait);

	UProjectileGASEffectTrait* DetGASTrait = NewObject<UProjectileGASEffectTrait>(DetConfigAsset, TEXT("DetGASTrait"), RF_Transient);
	DetGASTrait->EffectConfig = DetGAS;
	DetConfigAsset->GetMutableConfig().AddTrait(*DetGASTrait);

	FProjectileLaunchRequest DetReq;
	DetReq.Config = DetConfigAsset;
	DetReq.Origin = FVector(1900.0, 0.0, 0.0);
	DetReq.Direction = FVector::ForwardVector;
	DetReq.Instigator = Shooter;
	DetReq.ActorsToIgnore.Add(Shooter);

	const FProjectileHandle DetHandle = WorldCtx.ProjectileSubsystem->LaunchProjectile(DetReq);
	WorldCtx.Tick(1.0f / 60.0f);
	WorldCtx.ProjectileSubsystem->TriggerDetonation(DetHandle);
	WorldCtx.Tick(1.0f / 60.0f);

	TestEqual(TEXT("AoEClose ASC received exactly 1 effect (deduped against AoESharedASC)"), AoEClose->AttributeSet->RecordedEffects.Num(), 1);
	TestEqual(TEXT("AoEFar received 1 effect"), AoEFar->AttributeSet->RecordedEffects.Num(), 1);
	TestEqual(TEXT("AoEBlocked filtered out by IProjectileTargetFilter"), AoEBlocked->AttributeSet->RecordedEffects.Num(), 0);
	TestTrue(TEXT("AoEClose health decreased once (-10 -> 90)"), FMath::IsNearlyEqual(AoEClose->AttributeSet->GetHealth(), 90.0f, 0.1f));

	if (AoEClose->AttributeSet->RecordedEffects.Num() == 1 && AoEFar->AttributeSet->RecordedEffects.Num() == 1)
	{
		const FProjectileGASRecordedEffect& RecClose = AoEClose->AttributeSet->RecordedEffects[0];
		const FProjectileGASRecordedEffect& RecFar = AoEFar->AttributeSet->RecordedEffects[0];
		TestTrue(TEXT("AoE targets got distinct contexts"), RecClose.Context.Get() != RecFar.Context.Get());
		TestTrue(TEXT("AoE Origin was recorded on context"), RecClose.bHasOrigin && RecFar.bHasOrigin);
		TestTrue(TEXT("Closer target received higher ExplosionDistanceRatio than farther target"),
			RecClose.ExplosionDistanceRatio > RecFar.ExplosionDistanceRatio && RecFar.ExplosionDistanceRatio > 0.0f);
	}

	// Drain any lingering entities.
	for (int32 TickIdx = 0; TickIdx < 10; ++TickIdx)
	{
		WorldCtx.Tick(0.05f);
	}
	TestEqual(TEXT("No leaked contexts"), WorldCtx.ProjectileSubsystem->GetActiveContextCount(), 0u);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FProjectileGASDeadInstigatorAndWorldTrapTest,
	"GameplayMassProjectile.GAS.DeadInstigatorAndWorldTrapAttribution",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FProjectileGASDeadInstigatorAndWorldTrapTest::RunTest(const FString& Parameters)
{
	UE::MassProjectile::GASTests::FScopedGASWorld WorldCtx;
	if (!WorldCtx.Init(NM_Standalone))
	{
		AddError(TEXT("Failed to initialize GAS world."));
		return false;
	}

	AProjectileGASTestActor* Target = WorldCtx.SpawnGASActor(FVector(500.0, 0.0, 0.0), 100.0f);
	Target->AttributeSet->ExpectedSourceTag = UE::MassProjectile::GASTestTags::Tag_TestSourceTag;

	// 1. Dead instigator retains credit & captured source tags via ApplyGameplayEffectSpecToSelf.
	{
		AProjectileGASTestActor* Shooter = WorldCtx.SpawnGASActor(FVector::ZeroVector, 100.0f);
		Shooter->OwnedASC->AddLooseGameplayTag(UE::MassProjectile::GASTestTags::Tag_TestSourceTag);

		FGameplayEffectContextHandle ShooterCtx = Shooter->OwnedASC->MakeEffectContext();
		ShooterCtx.AddSourceObject(Shooter);
		FGameplayEffectSpecHandle SpecHandle = Shooter->OwnedASC->MakeOutgoingSpec(UProjectileGASTestDamageGE::StaticClass(), 1.0f, ShooterCtx);

		FProjectileGASPayload Payload;
		Payload.ImpactEffectSpec = SpecHandle;

		FProjectileCoreConfigSharedFragment CoreCfg;
		CoreCfg.InitialSpeed = 2000.0f;
		CoreCfg.MaxRange = 2000.0f;

		auto* CfgAsset{ UE::MassProjectile::GASTests::MakeConfig(CoreCfg) };
		TStrongObjectPtr<UMassEntityConfigAsset> CfgAssetGuard(CfgAsset);

		FProjectileLaunchRequest Req;
		Req.Config = CfgAsset;
		Req.Origin = FVector::ZeroVector;
		Req.Direction = FVector::ForwardVector;
		Req.Instigator = Shooter;
		Req.SourceObject = Shooter;
		Req.ActorsToIgnore.Add(Shooter);
		Req.CustomPayload = FInstancedStruct::Make(Payload);

		TestTrue(TEXT("Projectile launched"), WorldCtx.ProjectileSubsystem->LaunchProjectile(Req).IsValid());
		WorldCtx.Tick(1.0f / 60.0f);

		// Destroy shooter mid-flight before impact!
		Shooter->Destroy();
		CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);

		for (int32 Step = 0; Step < 25; ++Step)
		{
			WorldCtx.Tick(1.0f / 60.0f);
		}

		TestEqual(TEXT("Target received damage despite dead instigator"), Target->AttributeSet->RecordedEffects.Num(), 1);
		if (Target->AttributeSet->RecordedEffects.Num() == 1)
		{
			TestTrue(TEXT("Captured source tag survived instigator destruction"), Target->AttributeSet->RecordedEffects[0].bHasCapturedTag);
		}
		TestTrue(TEXT("Target health reduced to 90"), FMath::IsNearlyEqual(Target->AttributeSet->GetHealth(), 90.0f, 0.1f));
	}

	// 2. Sourceless world trap fallback via UProjectileGASEffectTrait (no CustomPayload, no Instigator ASC).
	{
		Target->AttributeSet->RecordedEffects.Reset();

		UObject* TrapObj = NewObject<UProjectileGASTestTargetFilter>(GetTransientPackage(), TEXT("GASWallDartTrap"), RF_Transient);

		FProjectileCoreConfigSharedFragment CoreCfg;
		CoreCfg.InitialSpeed = 10000.0f;
		CoreCfg.MaxRange = 2000.0f;

		FProjectileGASEffectConfigSharedFragment GASCfg;
		GASCfg.ImpactEffectClass = UProjectileGASTestDamageGE::StaticClass();

		auto* TrapCfgAsset{ UE::MassProjectile::GASTests::MakeConfig(CoreCfg) };

		UProjectileGASEffectTrait* GASTrait = NewObject<UProjectileGASEffectTrait>(TrapCfgAsset, TEXT("GASTrait"), RF_Transient);
		GASTrait->EffectConfig = GASCfg;
		TrapCfgAsset->GetMutableConfig().AddTrait(*GASTrait);

		FProjectileLaunchRequest TrapReq;
		TrapReq.Config = TrapCfgAsset;
		TrapReq.Origin = FVector::ZeroVector;
		TrapReq.Direction = FVector::ForwardVector;
		TrapReq.Instigator = nullptr;
		TrapReq.SourceObject = TrapObj;

		TestTrue(TEXT("Projectile launched"), WorldCtx.ProjectileSubsystem->LaunchProjectile(TrapReq).IsValid());
		WorldCtx.Tick(0.1f);

		TestEqual(TEXT("World trap applied fallback GE without source ASC"), Target->AttributeSet->RecordedEffects.Num(), 1);
		if (Target->AttributeSet->RecordedEffects.Num() == 1)
		{
			const FProjectileGASRecordedEffect& Rec = Target->AttributeSet->RecordedEffects[0];
			TestEqual(TEXT("Trap SourceObject propagated to context"), Rec.SourceObject.Get(), TrapObj);
			TestTrue(TEXT("Fallback SetByCaller.Distance populated"), Rec.Distance > 0.0f);
			TestTrue(TEXT("Fallback SetByCaller.SpeedRatio == 1"), FMath::IsNearlyEqual(Rec.SpeedRatio, 1.0f, 0.05f));
		}
		TestTrue(TEXT("Target health reduced to 80"), FMath::IsNearlyEqual(Target->AttributeSet->GetHealth(), 80.0f, 0.1f));
		Target->AttributeSet->RecordedEffects.Reset();
		TrapReq.SourceObject = NewObject<UProjectileGASTestTargetFilter>(TrapObj);
		TrapReq.NetworkSourceObject = TrapObj;
		TestTrue(TEXT("Child launches without a template spec"), WorldCtx.ProjectileSubsystem->LaunchProjectile(TrapReq).IsValid());
		WorldCtx.Tick(0.1f);
		TestTrue(TEXT("Fallback context carries the replicated root"), Target->AttributeSet->RecordedEffects.Num() == 1
			&& Target->AttributeSet->RecordedEffects[0].SourceObject.Get() == TrapObj);
	}

	TestEqual(TEXT("No leaked contexts"), WorldCtx.ProjectileSubsystem->GetActiveContextCount(), 0u);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FProjectileGASHeadshotBoneAndSetByCallerTest,
	"GameplayMassProjectile.GAS.HeadshotBoneNameAndSetByCallerTags",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FProjectileGASHeadshotBoneAndSetByCallerTest::RunTest(const FString& Parameters)
{
	// Verify all 5 native SetByCaller gameplay tags are valid.
	TestTrue(TEXT("Distance tag valid"), UE::MassProjectile::GASTags::SetByCaller_Projectile_Distance.GetTag().IsValid());
	TestTrue(TEXT("SpeedRatio tag valid"), UE::MassProjectile::GASTags::SetByCaller_Projectile_SpeedRatio.GetTag().IsValid());
	TestTrue(TEXT("PenetrationCount tag valid"), UE::MassProjectile::GASTags::SetByCaller_Projectile_PenetrationCount.GetTag().IsValid());
	TestTrue(TEXT("BounceCount tag valid"), UE::MassProjectile::GASTags::SetByCaller_Projectile_BounceCount.GetTag().IsValid());
	TestTrue(TEXT("ExplosionDistanceRatio tag valid"), UE::MassProjectile::GASTags::SetByCaller_Projectile_ExplosionDistanceRatio.GetTag().IsValid());

	UE::MassProjectile::GASTests::FScopedGASWorld WorldCtx;
	if (!WorldCtx.Init(NM_DedicatedServer))
	{
		AddError(TEXT("Failed to initialize GAS headshot test world."));
		return false;
	}

	TSharedPtr<UE::MassProjectile::GASTests::FGASMockNetClock> MockClock = MakeShared<UE::MassProjectile::GASTests::FGASMockNetClock>();
	MockClock->CurrentServerTime = 1.0;
	WorldCtx.ProjectileSubsystem->SetNetClock(MockClock);

	AProjectileGASTestActor* Target = WorldCtx.SpawnGASActor(FVector(500.0, 0.0, 0.0), 100.0f);
	UProjectileLagCompensatedComponent* LagComp = NewObject<UProjectileLagCompensatedComponent>(Target, TEXT("HeadHitboxComp"));
	LagComp->bAutoPopulateFromPhysicsAsset = false;
	FProjectileHitboxDesc HeadBox;
	HeadBox.Shape = EProjectileHitboxShape::Sphere;
	HeadBox.BoneName = TEXT("head");
	HeadBox.Radius = 25.0f;
	LagComp->Hitboxes.Add(HeadBox);
	LagComp->RegisterComponent();

	// Record initial lag-comp history samples.
	const float StepDt = 1.0f / 60.0f;
	for (int32 i = 0; i < 4; ++i)
	{
		MockClock->CurrentServerTime += StepDt;
		WorldCtx.Tick(StepDt);
	}

	FProjectileCoreConfigSharedFragment CoreCfg;
	CoreCfg.InitialSpeed = 30000.0f;
	CoreCfg.MaxRange = 2000.0f;

	FProjectileNetConfigSharedFragment NetCfg;
	NetCfg.LagCompMode = ELagCompMode::FullFlight;
	NetCfg.MaxRewind = 0.25f;

	FProjectileGASEffectConfigSharedFragment GASCfg;
	GASCfg.ImpactEffectClass = UProjectileGASTestDamageGE::StaticClass();

	auto* CfgAsset{ UE::MassProjectile::GASTests::MakeConfig(CoreCfg, NetCfg) };

	UProjectileGASEffectTrait* GASTrait = NewObject<UProjectileGASEffectTrait>(CfgAsset, TEXT("GASTrait"), RF_Transient);
	GASTrait->EffectConfig = GASCfg;
	CfgAsset->GetMutableConfig().AddTrait(*GASTrait);

	FProjectileLaunchRequest Req;
	Req.Config = CfgAsset;
	Req.Origin = FVector::ZeroVector;
	Req.Direction = FVector::ForwardVector;

	TestTrue(TEXT("Authoritative projectile launched"), WorldCtx.ProjectileSubsystem->LaunchAuthoritativeNetworkedProjectile(
		Req,
		WorldCtx.ProjectileSubsystem->AllocateNetworkId(),
		0,
		0.0f,
		50.0f,
		0).IsValid());

	MockClock->CurrentServerTime += StepDt;
	WorldCtx.Tick(StepDt);

	TestEqual(TEXT("Target received headshot GE"), Target->AttributeSet->RecordedEffects.Num(), 1);
	if (Target->AttributeSet->RecordedEffects.Num() == 1)
	{
		const FProjectileGASRecordedEffect& Rec = Target->AttributeSet->RecordedEffects[0];
		TestEqual(TEXT("Headshot BoneName propagated to FGameplayEffectContext"), Rec.BoneName, FName(TEXT("head")));
		TestTrue(TEXT("Distance > 450 cm reached context"), Rec.Distance > 450.0f);
		TestTrue(TEXT("SpeedRatio == 1 reached context"), FMath::IsNearlyEqual(Rec.SpeedRatio, 1.0f, 0.05f));
	}

	WorldCtx.Tick(StepDt);
	TestEqual(TEXT("No leaked contexts"), WorldCtx.ProjectileSubsystem->GetActiveContextCount(), 0u);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FProjectileGASCuePolicyAndValidatorTest,
	"GameplayMassProjectile.GAS.CuePolicyAndDamageGEValidator",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FProjectileGASCuePolicyAndValidatorTest::RunTest(const FString& Parameters)
{
	// 1. ValidateGameplayEffectHasNoCues & UProjectileGASEffectTrait::ValidateEffects.
	{
		UProjectileGASEffectTrait* ValidTrait = NewObject<UProjectileGASEffectTrait>(GetTransientPackage(), TEXT("ValidTrait"), RF_Transient);
		ValidTrait->EffectConfig.ImpactEffectClass = UProjectileGASTestDamageGE::StaticClass();
		TArray<FString> Errors;
		TestTrue(TEXT("Damage GE without cues passes validator"), ValidTrait->ValidateEffects(Errors) && Errors.IsEmpty());

		UProjectileGASEffectTrait* InvalidTrait = NewObject<UProjectileGASEffectTrait>(GetTransientPackage(), TEXT("InvalidTrait"), RF_Transient);
		InvalidTrait->EffectConfig.ImpactEffectClass = UProjectileGASTestInvalidCueGE::StaticClass();
		Errors.Reset();
		TestFalse(TEXT("Damage GE with embedded GameplayCues fails validator"), InvalidTrait->ValidateEffects(Errors));
		TestTrue(TEXT("Validator emits diagnostic error"), Errors.Num() == 1);

#if WITH_EDITOR
		FDataValidationContext ValidCtx;
		TestEqual(TEXT("UProjectileGASEffectTrait::IsDataValid accepts clean GE"), ValidTrait->IsDataValid(ValidCtx), EDataValidationResult::Valid);
		FDataValidationContext InvalidCtx;
		TestEqual(TEXT("UProjectileGASEffectTrait::IsDataValid rejects GE with cues"), InvalidTrait->IsDataValid(InvalidCtx), EDataValidationResult::Invalid);
		TestTrue(TEXT("IsDataValid records error issue"), InvalidCtx.GetNumErrors() == 1);
#endif
	}

	// 2. Cue policy runtime tests (world-only skip, dedicated server skip, standalone execution + dedupe).
	UE::MassProjectile::GASTests::FScopedGASWorld WorldCtx;
	if (!WorldCtx.Init(NM_Standalone))
	{
		AddError(TEXT("Failed to initialize GAS cue policy test world."));
		return false;
	}

	AProjectileGASTestActor* Target = WorldCtx.SpawnGASActor(FVector(250.0, 0.0, 0.0), 100.0f);

	FProjectileCoreConfigSharedFragment CoreCfg;
	CoreCfg.InitialSpeed = 20000.0f;
	CoreCfg.MaxRange = 2000.0f;

	FProjectileGASEffectConfigSharedFragment GASCfg;
	GASCfg.ImpactEffectClass = UProjectileGASTestDamageGE::StaticClass();
	GASCfg.ExtraImpactCueTags.AddTag(UE::MassProjectile::GASTestTags::Tag_TestReactionCue);
	GASCfg.CueDedupeDistanceCm = 50.0f;

	auto* CfgAsset{ UE::MassProjectile::GASTests::MakeConfig(CoreCfg) };

	UProjectileGASEffectTrait* GASTrait = NewObject<UProjectileGASEffectTrait>(CfgAsset, TEXT("GASTrait"), RF_Transient);
	GASTrait->EffectConfig = GASCfg;
	CfgAsset->GetMutableConfig().AddTrait(*GASTrait);

	// A. World-only hit (no target actor): cues must skip.
	{
		WorldCtx.GASBridge->ResetExecutedCueStatsForTests();
		FProjectileLaunchRequest WorldMissReq;
		WorldMissReq.Config = CfgAsset;
		WorldMissReq.Origin = FVector(0.0, 500.0, 0.0); // Fires along +X missing Target at Y=0.
		WorldMissReq.Direction = FVector::ForwardVector;

		TestTrue(TEXT("Projectile launched"), WorldCtx.ProjectileSubsystem->LaunchProjectile(WorldMissReq).IsValid());
		for (int32 TickIdx = 0; TickIdx < 10; ++TickIdx)
		{
			WorldCtx.Tick(0.02f);
		}
		TestEqual(TEXT("World-only expiry/hit without target actor skips cues"), WorldCtx.GASBridge->GetExecutedCueCountForTests(), 0);
	}

	// B. Dedicated server (simulated FX disabled): cues must skip even when hitting an actor, while GE still applies!
	{
		WorldCtx.GASBridge->ResetExecutedCueStatsForTests();
		WorldCtx.ProjectileSubsystem->SetSimulateDedicatedServerForTests(true);

		FProjectileLaunchRequest DedSrvReq;
		DedSrvReq.Config = CfgAsset;
		DedSrvReq.Origin = FVector::ZeroVector;
		DedSrvReq.Direction = FVector::ForwardVector;

		TestTrue(TEXT("Projectile launched"), WorldCtx.ProjectileSubsystem->LaunchProjectile(DedSrvReq).IsValid());
		WorldCtx.Tick(0.05f);

		TestEqual(TEXT("Dedicated server still applied authoritative damage GE"), Target->AttributeSet->RecordedEffects.Num(), 1);
		TestEqual(TEXT("Dedicated server skipped non-replicated GameplayCue"), WorldCtx.GASBridge->GetExecutedCueCountForTests(), 0);

		WorldCtx.ProjectileSubsystem->SetSimulateDedicatedServerForTests(false);
	}

	// C. Standalone/Listen-server actor hit executes non-replicated extra cue once, and dedupes across predicted+reconciled events for same NetworkId/PredictionId.
	{
		WorldCtx.GASBridge->ResetExecutedCueStatsForTests();

		FProjectileImpactEvent PredictedEvent;
		PredictedEvent.ImpactType = EProjectileImpactType::TerminalHit;
		PredictedEvent.Handle.NetworkId = 0;
		PredictedEvent.Handle.PredictionId = 888;
		PredictedEvent.Hit.HitObjectHandle = FActorInstanceHandle(Target);
		PredictedEvent.Hit.ImpactPoint = FVector(220.0, 0.0, 0.0);
		PredictedEvent.Hit.ImpactNormal = FVector::BackwardVector;
		PredictedEvent.bAuthoritative = false;
		PredictedEvent.bPredicted = true;

		FProjectileImpactEvent ReconciledEvent = PredictedEvent;
		ReconciledEvent.Handle.NetworkId = 42;
		ReconciledEvent.bAuthoritative = true;
		ReconciledEvent.bPredicted = false;

		FProjectileGASPayload Payload;
		Payload.ExtraImpactCueTags.AddTag(UE::MassProjectile::GASTestTags::Tag_TestReactionCue);
		Payload.CueDedupeDistanceCm = 50.0f;
		const FInstancedStruct PayloadStruct = FInstancedStruct::Make(Payload);
		PredictedEvent.CustomPayload = &PayloadStruct;
		ReconciledEvent.CustomPayload = &PayloadStruct;

		const FProjectileImpactEvent Events[2] = {PredictedEvent, ReconciledEvent};
		WorldCtx.ProjectileSubsystem->OnProjectileImpactsBatch.Broadcast(TConstArrayView<FProjectileImpactEvent>(Events, 2));

		TestEqual(TEXT("Extra cue executed once and deduped between predicted & reconciled events"), WorldCtx.GASBridge->GetExecutedCueCountForTests(), 1);

		WorldCtx.GASBridge->ResetExecutedCueStatsForTests();
		FProjectileImpactEvent OtherOwner{ReconciledEvent};
		OtherOwner.Handle.NetworkId = 43;
		const FProjectileImpactEvent ServerEvents[2]{ReconciledEvent, OtherOwner};
		WorldCtx.ProjectileSubsystem->OnProjectileImpactsBatch.Broadcast(MakeArrayView(ServerEvents));
		TestEqual(TEXT("Distinct server shots sharing a player-local prediction ID keep both cues"),
			WorldCtx.GASBridge->GetExecutedCueCountForTests(), 2);
	}

	WorldCtx.Tick(0.02f);
	TestEqual(TEXT("No leaked contexts"), WorldCtx.ProjectileSubsystem->GetActiveContextCount(), 0u);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FProjectileServerPayloadFromValidatedLaunchTest,
	"GameplayMassProjectile.GAS.ServerPayloadFromValidatedLaunch",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FProjectileServerPayloadFromValidatedLaunchTest::RunTest(const FString& Parameters)
{
	UE::MassProjectile::GASTests::FScopedGASWorld Env{};
	if (!TestTrue(TEXT("Server world initialized"), Env.Init(NM_DedicatedServer)))
	{
		return false;
	}
	auto* Shooter{Env.SpawnGASActor(FVector::ZeroVector)};
	auto* Target{Env.SpawnGASActor(FVector(250, 0, 0), 100.0f)};
	auto* Net{NewObject<UProjectileNetComponent>(Shooter)};
	Net->RegisterComponent();
	FProjectileCoreConfigSharedFragment Core;
	Core.InitialSpeed = 10000.0f;
	auto* Config{ UE::MassProjectile::GASTests::MakeConfig(Core) };
	auto* Registry{UProjectileNetConfigRegistry::GetMutableDefaultRegistry()};
	int32 Builds{0};
	Env.GASBridge->ServerPayloadBuilder.BindLambda([&](const FProjectileLaunchRequest& Request, FProjectileGASPayload& Out)
	{
		++Builds;
		TestTrue(TEXT("Validated shooter and config"), Request.Instigator.Get() == Shooter && Request.Config.Get() == Config);
		Out.ImpactEffectSpec = Shooter->OwnedASC->MakeOutgoingSpec(UProjectileGASTestDamageGE::StaticClass(),
			1.0f, Shooter->OwnedASC->MakeEffectContext());
		return Out.ImpactEffectSpec.IsValid();
	});
	FProjectileNetLaunch Launch{};
	Launch.ConfigIndex = Registry->RegisterTransientConfigForTests(Config);
	Launch.FireServerTime = Env.World->GetTimeSeconds();
	Launch.PredictionId = 1;
	Launch.Direction = FVector::ZeroVector;
	Net->HandleServerLaunchProjectiles(MakeArrayView(&Launch, 1));
	TestEqual(TEXT("Rejected request cannot build effects"), Builds, 0);

	Launch.PredictionId = 2;
	Launch.Direction = FVector::ForwardVector;
	Net->HandleServerLaunchProjectiles(MakeArrayView(&Launch, 1));
	Env.Tick(0.05f);
	TestEqual(TEXT("Server builds one payload"), Builds, 1);
	TestTrue(TEXT("Spec damages target without a fallback trait"), FMath::IsNearlyEqual(Target->AttributeSet->GetHealth(), 90.0f, 0.1f));
	Env.GASBridge->ServerPayloadBuilder.Unbind();
	Registry->ClearTransientConfigsForTests();
	return true;
}

#endif // WITH_AUTOMATION_TESTS
