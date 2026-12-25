#include "Misc/AutomationTest.h"

#include "Tests/ProjectileFXTestHelpers.h"
#include "ProjectileLauncherComponent.h"

AProjectileFXTestListenerActor::AProjectileFXTestListenerActor()
{
	LauncherComp = CreateDefaultSubobject<UProjectileLauncherComponent>(TEXT("LauncherComp"));
	SetRootComponent(LauncherComp);
}

void AProjectileFXTestListenerActor::OnProjectileImpactNative(const FProjectileImpactEvent& Event)
{
	ListenerImpacts.Add(Event.ImpactType);
	DispatchOrderLog.Add(TEXT("Listener"));
}

void AProjectileFXTestListenerActor::OnProjectileDetonationNative(const FProjectileDetonationEvent& Event)
{
	DetonationTargetCounts.Add(Event.Targets.Num());
	DispatchOrderLog.Add(TEXT("ListenerDetonate"));
}

bool AProjectileFXTestListenerActor::ShouldAffectTarget_Implementation(AActor* InstigatorActor, AActor* TargetActor, UObject* SourceObject) const
{
	return TargetActor == nullptr || !BlockedTargets.Contains(TObjectKey<AActor>(TargetActor));
}

void AProjectileFXTestListenerActor::OnProjectileImpactAudio_Implementation(
	const FVector& Location,
	const FVector& Normal,
	uint8 SurfaceVariant,
	uint8 ImpactCategory,
	float Scale,
	bool bAuthoritative)
{
	++AudioCallCount;
	LastAudioSurfaceVariant = SurfaceVariant;
	LastAudioCategory = ImpactCategory;
}

#if WITH_AUTOMATION_TESTS

#include "Chaos/ChaosEngineInterface.h"
#include "Components/BoxComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Containers/UnrealString.h"
#include "CoreTypes.h"
#include "Engine/EngineTypes.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "HAL/IConsoleManager.h"
#include "MassEntityConfigAsset.h"
#include "MassEntityManager.h"
#include "MassEntitySubsystem.h"
#include "Math/Quat.h"
#include "Math/Transform.h"
#include "Math/UnrealMathUtility.h"
#include "Math/Vector.h"
#include "NiagaraDataChannel.h"
#include "NiagaraDataChannelAccessContext.h"
#include "NiagaraDataChannelAccessor.h"
#include "NiagaraDataChannelAsset.h"
#include "NiagaraDataChannelVariable.h"
#include "NiagaraDataChannel_Global.h"
#include "NiagaraDataChannel_GameplayBurst.h"
#include "NiagaraTypes.h"
#include "PhysicalMaterials/PhysicalMaterial.h"
#include "Processors/ProjectileISMSyncProcessor.h"
#include "Processors/ProjectileNDCFlushProcessor.h"
#include "ProjectileCoreTrait.h"
#include "ProjectileCommands.h"
#include "ProjectileNetConfigRegistry.h"
#include "ProjectileNetTypes.h"
#include "Engine/EngineBaseTypes.h"
#include "UObject/UObjectGlobals.h"
#include "Templates/Casts.h"
#include "Logging/StructuredLog.h"
#include "ProjectileDetonationTrait.h"
#include "ProjectileFXRegistry.h"
#include "ProjectileFXTrait.h"
#include "ProjectileFragments.h"
#include "ProjectileLog.h"
#include "ProjectileStickyTrait.h"
#include "ProjectileTypes.h"
#include "ProjectileWorldSubsystem.h"
#include "StructUtils/InstancedStruct.h"
#include "Tests/AutomationCommon.h"
#include "UObject/NameTypes.h"
#include "UObject/Package.h"
#include "UObject/UnrealType.h"

namespace UE::MassProjectileFX::Tests
{
	struct FTestImpactNDCReader : public FNDCReaderBase
	{
		NDCVarReader(FNiagaraPosition, Location);
		NDCVarReader(FVector, Normal);
		NDCVarReader(int32, SurfaceVariant);
		NDCVarReader(float, Scale);
		NDCVarReader(bool, bAuthoritative);
	};

	struct FTestTrailNDCReader : public FNDCReaderBase
	{
		NDCVarReader(FNiagaraPosition, Location);
		NDCVarReader(FNiagaraPosition, PrevLocation);
		NDCVarReader(int32, TrailId);
		NDCVarReader(float, Age);
	};

	struct FTestBodyNDCReader : public FNDCReaderBase
	{
		NDCVarReader(FNiagaraPosition, Location);
		NDCVarReader(FNiagaraPosition, PrevLocation);
		NDCVarReader(FVector, Velocity);
		NDCVarReader(float, Scale);
	};

	static void AddNDCVar(TArray<FNiagaraDataChannelVariable>& OutVars, FName VarName, const FNiagaraTypeDefinition& TypeDef)
	{
		FNiagaraDataChannelVariable& Var = OutVars.AddDefaulted_GetRef();
		Var.SetName(VarName);
		Var.SetType(TypeDef);
	}

	static FNDCAccessContextInst MakeReadAccessContext(const UNiagaraDataChannel* DataChannel, const FVector* Location = nullptr)
	{
		FNDCAccessContextInst AccessContext{DataChannel->GetAccessContextType()};
		if (Location)
		{
			if (auto* Ctx{AccessContext.Get<FNDCAccessContext>()})
			{
				Ctx->Location = *Location;
				Ctx->bOverrideLocation = true;
			}
			else if (auto* LegacyCtx{AccessContext.Get<FNDCAccessContextLegacy>()})
			{
				LegacyCtx->Location = *Location;
				LegacyCtx->bOverrideLocation = true;
			}
		}
		return AccessContext;
	}

	static UNiagaraDataChannelAsset* CreateTransientNDCAsset(
		UObject* Outer,
		FName AssetName,
		EProjectileNDCChannelKind Kind,
		bool bUseGameplayBurst = false)
	{
		UNiagaraDataChannelAsset* Asset = NewObject<UNiagaraDataChannelAsset>(Outer, AssetName, RF_Transient);
		UNiagaraDataChannel* Channel = bUseGameplayBurst
			? static_cast<UNiagaraDataChannel*>(NewObject<UNiagaraDataChannel_GameplayBurst>(Asset, NAME_None, RF_Transient))
			: static_cast<UNiagaraDataChannel*>(NewObject<UNiagaraDataChannel_Global>(Asset, NAME_None, RF_Transient));

		TArray<FNiagaraDataChannelVariable> Vars;
		switch (Kind)
		{
		case EProjectileNDCChannelKind::Impact:
			AddNDCVar(Vars, TEXT("Location"), FNiagaraTypeHelper::GetTypeDef<FNiagaraPosition>());
			AddNDCVar(Vars, TEXT("Normal"), FNiagaraTypeHelper::GetTypeDef<FVector>());
			AddNDCVar(Vars, TEXT("SurfaceVariant"), FNiagaraTypeHelper::GetTypeDef<int32>());
			AddNDCVar(Vars, TEXT("Scale"), FNiagaraTypeHelper::GetTypeDef<float>());
			AddNDCVar(Vars, TEXT("bAuthoritative"), FNiagaraTypeHelper::GetTypeDef<bool>());
			break;
		case EProjectileNDCChannelKind::Trail:
			AddNDCVar(Vars, TEXT("Location"), FNiagaraTypeHelper::GetTypeDef<FNiagaraPosition>());
			AddNDCVar(Vars, TEXT("PrevLocation"), FNiagaraTypeHelper::GetTypeDef<FNiagaraPosition>());
			AddNDCVar(Vars, TEXT("TrailId"), FNiagaraTypeHelper::GetTypeDef<int32>());
			AddNDCVar(Vars, TEXT("Age"), FNiagaraTypeHelper::GetTypeDef<float>());
			break;
		case EProjectileNDCChannelKind::Body:
			AddNDCVar(Vars, TEXT("Location"), FNiagaraTypeHelper::GetTypeDef<FNiagaraPosition>());
			AddNDCVar(Vars, TEXT("PrevLocation"), FNiagaraTypeHelper::GetTypeDef<FNiagaraPosition>());
			AddNDCVar(Vars, TEXT("Velocity"), FNiagaraTypeHelper::GetTypeDef<FVector>());
			AddNDCVar(Vars, TEXT("Scale"), FNiagaraTypeHelper::GetTypeDef<float>());
			break;
		}

		FArrayProperty* ChannelVarsProp = FindFieldChecked<FArrayProperty>(UNiagaraDataChannel::StaticClass(), TEXT("ChannelVariables"));
		*ChannelVarsProp->ContainerPtrToValuePtr<TArray<FNiagaraDataChannelVariable>>(Channel) = MoveTemp(Vars);

		FObjectProperty* DataChannelProp = FindFieldChecked<FObjectProperty>(UNiagaraDataChannelAsset::StaticClass(), TEXT("DataChannel"));
		DataChannelProp->SetObjectPropertyValue_InContainer(Asset, Channel);

		Channel->GetLayoutInfo();
		return Asset;
	}

	struct [[nodiscard]] FScopedFXTestWorld
	{
		FTestWorldWrapper Wrapper;
		UWorld* World{nullptr};
		UProjectileWorldSubsystem* Subsystem{nullptr};
		UProjectileFXRegistry* FXRegistry{nullptr};
		FMassEntityManager* EntityManager{nullptr};

		[[nodiscard]] bool Init()
		{
			if (!Wrapper.CreateTestWorld(EWorldType::Game) || !Wrapper.BeginPlayInTestWorld())
			{
				return false;
			}
			World = Wrapper.GetTestWorld();
			if (!World)
			{
				return false;
			}
			Subsystem = World->GetSubsystem<UProjectileWorldSubsystem>();
			FXRegistry = World->GetSubsystem<UProjectileFXRegistry>();
			UMassEntitySubsystem* MassSub = World->GetSubsystem<UMassEntitySubsystem>();
			EntityManager = MassSub ? &MassSub->GetMutableEntityManager() : nullptr;
			return Subsystem != nullptr && FXRegistry != nullptr && EntityManager != nullptr;
		}

		void Tick(float DeltaSeconds = 1.0f / 60.0f)
		{
			Wrapper.TickTestWorld(DeltaSeconds);
		}

		AActor* SpawnBlockingBox(const FVector& Location, const FVector& BoxExtent, UPhysicalMaterial* PhysMat = nullptr, EComponentMobility::Type Mobility = EComponentMobility::Static) const
		{
			FActorSpawnParameters Params;
			Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			AActor* Actor = World->SpawnActor<AActor>(Location, FRotator::ZeroRotator, Params);
			if (!Actor)
			{
				return nullptr;
			}

			UBoxComponent* Box = NewObject<UBoxComponent>(Actor);
			Box->SetBoxExtent(BoxExtent, false);
			Box->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
			Box->SetCollisionObjectType(ECC_WorldStatic);
			Box->SetCollisionResponseToAllChannels(ECR_Block);
			Box->SetMobility(Mobility);
			if (PhysMat)
			{
				Box->SetPhysMaterialOverride(PhysMat);
			}
			Box->SetWorldLocation(Location);
			Actor->SetRootComponent(Box);
			Box->RegisterComponent();
			return Actor;
		}
	};

	static UMassEntityConfigAsset* MakeConfigAsset(
		FName Name,
		const FProjectileCoreConfigSharedFragment& CoreConfig)
	{
		UMassEntityConfigAsset* ConfigAsset = NewObject<UMassEntityConfigAsset>(GetTransientPackage(),
			MakeUniqueObjectName(GetTransientPackage(), UMassEntityConfigAsset::StaticClass(), Name), RF_Transient);
		UProjectileCoreTrait* CoreTrait = NewObject<UProjectileCoreTrait>(ConfigAsset);
		CoreTrait->CoreConfig = CoreConfig;
		ConfigAsset->GetMutableConfig().AddTrait(*CoreTrait);
		return ConfigAsset;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FProjectileFXNDCSingleWriteTest,
	"GameplayMassProjectile.FX.NDCSingleWritePerChannelAndGameplayBurst",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FProjectileFXNDCSingleWriteTest::RunTest(const FString& Parameters)
{
	UE::MassProjectileFX::Tests::FScopedFXTestWorld TestEnv;
	if (!TestTrue(TEXT("Test world initialized"), TestEnv.Init())) { return false; }

	UNiagaraDataChannelAsset* BodyAsset = UE::MassProjectileFX::Tests::CreateTransientNDCAsset(
		TestEnv.World, TEXT("FX_BodyNDC"), EProjectileNDCChannelKind::Body, false);
	UNiagaraDataChannelAsset* TrailAsset = UE::MassProjectileFX::Tests::CreateTransientNDCAsset(
		TestEnv.World, TEXT("FX_TrailNDC"), EProjectileNDCChannelKind::Trail, false);
	UNiagaraDataChannelAsset* ImpactAsset = UE::MassProjectileFX::Tests::CreateTransientNDCAsset(
		TestEnv.World, TEXT("FX_ImpactNDC"), EProjectileNDCChannelKind::Impact, true);

	UPhysicalMaterial* ConcreteMat = NewObject<UPhysicalMaterial>(GetTransientPackage(), NAME_None, RF_Transient);
	ConcreteMat->SurfaceType = SurfaceType1;

	// Wall A at X=300 catches 10 clustered shots in 1 GameplayBurst grid cell.
	TestEnv.SpawnBlockingBox(FVector(300.0, 0.0, 500.0), FVector(20.0, 400.0, 400.0), ConcreteMat);
	// Wall B at Y=20000 for testing multi-cell splitting.
	TestEnv.SpawnBlockingBox(FVector(300.0, 20000.0, 500.0), FVector(20.0, 400.0, 400.0), ConcreteMat);

	FProjectileCoreConfigSharedFragment CoreConfig;
	CoreConfig.InitialSpeed = 2000.0f;
	CoreConfig.MaxLifetime = 3.0f;

	UMassEntityConfigAsset* Config = UE::MassProjectileFX::Tests::MakeConfigAsset(TEXT("FX_NDCSingleWriteCfg"), CoreConfig);
	UProjectileFXTrait* FXTrait = NewObject<UProjectileFXTrait>(Config);
	FXTrait->BodyMode = EProjectileBodyMode::NDCParticle;
	FXTrait->BodyNDC = BodyAsset;
	FXTrait->TrailNDC = TrailAsset;
	FXTrait->ImpactNDC = ImpactAsset;
	FXTrait->SurfaceVariantMap.Add(SurfaceType1, 7);
	FXTrait->BodyScale = 1.5f;
	FXTrait->ImpactScale = 2.25f;
	FXTrait->TrailPointsPerFrameMax = 2;
	FXTrait->TrailStepDistanceCm = 500.0f;
	Config->GetMutableConfig().AddTrait(*FXTrait);

	const uint16 BodyIdx = TestEnv.FXRegistry->RegisterChannel(BodyAsset, EProjectileNDCChannelKind::Body);
	const uint16 TrailIdx = TestEnv.FXRegistry->RegisterChannel(TrailAsset, EProjectileNDCChannelKind::Trail);
	const uint16 ImpactIdx = TestEnv.FXRegistry->RegisterChannel(ImpactAsset, EProjectileNDCChannelKind::Impact);

	FProjectileLaunchRequest Req;
	Req.Config = Config;
	Req.Direction = FVector::ForwardVector;
	for (int32 i = 0; i < 10; ++i)
	{
		Req.Origin = FVector(0.0, static_cast<double>(i) * 10.0, 500.0);
		(void)TestEnv.Subsystem->LaunchProjectile(Req);
	}

	// Frame 1: in-flight GT gather (< ParallelGatherMin = 256).
	TestEnv.Tick(1.0f / 60.0f);
	TestFalse(TEXT("Below ParallelGatherMin did GT gather"), TestEnv.Subsystem->DidParallelFXGatherThisFrame());

	const FProjectileNDCChannelFrameStats BodyStats1 = TestEnv.FXRegistry->GetChannelStats(BodyIdx);
	const FProjectileNDCChannelFrameStats TrailStats1 = TestEnv.FXRegistry->GetChannelStats(TrailIdx);
	TestEqual(TEXT("Body channel had exactly 1 NDC write"), BodyStats1.WriteCallsThisFrame, 1);
	TestEqual(TEXT("Body channel wrote 10 entries"), BodyStats1.EntriesWrittenThisFrame, 10);
	TestEqual(TEXT("Trail channel had exactly 1 NDC write"), TrailStats1.WriteCallsThisFrame, 1);
	TestEqual(TEXT("Trail channel wrote 10 entries"), TrailStats1.EntriesWrittenThisFrame, 10);

	// Verify actual written values via FNDCReaderBase.
	UE::MassProjectileFX::Tests::FTestBodyNDCReader BodyReader;
	BodyReader.Init(BodyAsset->Get());
	{
		UE::MassProjectileFX::Tests::FTestBodyNDCReader& ReaderRef = BodyReader;
		FNDCScopedReader<UE::MassProjectileFX::Tests::FTestBodyNDCReader> Scoped(ReaderRef);
		FNDCAccessContextInst AccessContext = UE::MassProjectileFX::Tests::MakeReadAccessContext(BodyAsset->Get());
		TestTrue(TEXT("Body NDC BeginRead succeeded"), Scoped->BeginRead(TestEnv.World, BodyAsset->Get(), AccessContext, false));
		TestEqual(TEXT("Body NDC Num == 10"), Scoped->Num(), 10);
		double ReadScale = 0.0;
		TestTrue(TEXT("Read Body Scale"), Scoped->ReadScale(0, ReadScale));
		TestNearlyEqual(TEXT("Body Scale == 1.5"), static_cast<float>(ReadScale), 1.5f, 0.01f);
	}

	// Tick forward until all 10 impact Wall A in the same frame/location.
	FProjectileNDCChannelFrameStats ImpactStatsTotal;
	for (int32 Step = 0; Step < 20; ++Step)
	{
		TestEnv.Tick(1.0f / 60.0f);
		const FProjectileNDCChannelFrameStats S = TestEnv.FXRegistry->GetChannelStats(ImpactIdx);
		if (S.EntriesWrittenThisFrame > 0)
		{
			ImpactStatsTotal = S;
			break;
		}
	}

	TestEqual(TEXT("Single-cell 10 impacts had 1 BeginWrite call"), ImpactStatsTotal.WriteCallsThisFrame, 1);
	TestEqual(TEXT("Single-cell wrote 10 impact entries"), ImpactStatsTotal.EntriesWrittenThisFrame, 10);

	UE::MassProjectileFX::Tests::FTestImpactNDCReader ImpactReader;
	ImpactReader.Init(ImpactAsset->Get());
	{
		FNDCScopedReader<UE::MassProjectileFX::Tests::FTestImpactNDCReader> Scoped(ImpactReader);
		const FVector QueryLocation(280.0, 0.0, 500.0);
		FNDCAccessContextInst AccessContext = UE::MassProjectileFX::Tests::MakeReadAccessContext(ImpactAsset->Get(), &QueryLocation);
		TestTrue(TEXT("Impact NDC BeginRead succeeded"), Scoped->BeginRead(TestEnv.World, ImpactAsset->Get(), AccessContext, false));
		TestEqual(TEXT("Impact NDC Num == 10"), Scoped->Num(), 10);
		int32 Variant = -1;
		FNiagaraBool bAuth(false);
		TestTrue(TEXT("Read SurfaceVariant"), Scoped->ReadSurfaceVariant(0, Variant));
		TestTrue(TEXT("Read bAuthoritative"), Scoped->ReadbAuthoritative(0, bAuth));
		TestEqual(TEXT("Concrete SurfaceVariant == 7"), Variant, 7);
		TestTrue(TEXT("Impact bAuthoritative == true"), static_cast<bool>(bAuth));
	}

	// Distant impacts (20,000 cm apart) split cleanly across 2 GameplayBurst grid cells (2 BeginWrite calls).
	Req.Origin = FVector(270.0, 0.0, 500.0);
	TestTrue(TEXT("Projectile launched"), TestEnv.Subsystem->LaunchProjectile(Req).IsValid());
	Req.Origin = FVector(270.0, 20000.0, 500.0);
	TestTrue(TEXT("Projectile launched"), TestEnv.Subsystem->LaunchProjectile(Req).IsValid());
	TestEnv.Tick(1.0f / 60.0f);

	const FProjectileNDCChannelFrameStats MultiCellStats = TestEnv.FXRegistry->GetChannelStats(ImpactIdx);
	TestEqual(TEXT("Multi-cell wrote 2 impact entries"), MultiCellStats.EntriesWrittenThisFrame, 2);
	TestEqual(TEXT("Multi-cell performed 2 cell BeginWrite calls"), MultiCellStats.WriteCallsThisFrame, 2);

	// Parallel gather threshold (>= 256 active entities).
	for (int32 i = 0; i < 260; ++i)
	{
		Req.Origin = FVector(-2000.0, static_cast<double>(i % 20) * 5.0 - 50.0, 1500.0);
		(void)TestEnv.Subsystem->LaunchProjectile(Req);
	}
	TestEnv.Tick(1.0f / 60.0f);

	TestTrue(TEXT("Above ParallelGatherMin used parallel gather"), TestEnv.Subsystem->DidParallelFXGatherThisFrame());
	const FProjectileNDCChannelFrameStats ParallelBodyStats = TestEnv.FXRegistry->GetChannelStats(BodyIdx);
	const FProjectileNDCChannelFrameStats ParallelTrailStats = TestEnv.FXRegistry->GetChannelStats(TrailIdx);
	TestEqual(TEXT("Parallel Body channel had 1 NDC write"), ParallelBodyStats.WriteCallsThisFrame, 1);
	TestEqual(TEXT("Parallel Body channel wrote 260 entries"), ParallelBodyStats.EntriesWrittenThisFrame, 260);
	TestEqual(TEXT("Parallel Trail channel had 1 NDC write"), ParallelTrailStats.WriteCallsThisFrame, 1);
	TestEqual(TEXT("Parallel Trail channel wrote 260 entries"), ParallelTrailStats.EntriesWrittenThisFrame, 260);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FProjectileFXDedicatedServerZeroFXTest,
	"GameplayMassProjectile.FX.DedicatedServerZeroFXAndISMWork",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FProjectileFXDedicatedServerZeroFXTest::RunTest(const FString& Parameters)
{
	// Verify processor ExecutionFlags exclude Server.
	const UProjectileNDCFlushProcessor* NDCProcCDO = GetDefault<UProjectileNDCFlushProcessor>();
	const UProjectileISMSyncProcessor* ISMProcCDO = GetDefault<UProjectileISMSyncProcessor>();
	TestTrue(TEXT("NDCFlush runs on Client | Standalone only"),
		NDCProcCDO->GetExecutionFlags() == (EProcessorExecutionFlags::Client | EProcessorExecutionFlags::Standalone));
	TestTrue(TEXT("ISMSync runs on Client | Standalone only"),
		ISMProcCDO->GetExecutionFlags() == (EProcessorExecutionFlags::Client | EProcessorExecutionFlags::Standalone));

	UE::MassProjectileFX::Tests::FScopedFXTestWorld TestEnv;
	if (!TestTrue(TEXT("Test world initialized"), TestEnv.Init())) { return false; }
	TestEnv.Subsystem->SetSimulateDedicatedServerForTests(true);

	UNiagaraDataChannelAsset* BodyAsset = UE::MassProjectileFX::Tests::CreateTransientNDCAsset(
		TestEnv.World, TEXT("FX_DS_BodyNDC"), EProjectileNDCChannelKind::Body, false);
	UNiagaraDataChannelAsset* TrailAsset = UE::MassProjectileFX::Tests::CreateTransientNDCAsset(
		TestEnv.World, TEXT("FX_DS_TrailNDC"), EProjectileNDCChannelKind::Trail, false);
	UNiagaraDataChannelAsset* ImpactAsset = UE::MassProjectileFX::Tests::CreateTransientNDCAsset(
		TestEnv.World, TEXT("FX_DS_ImpactNDC"), EProjectileNDCChannelKind::Impact, true);
	UStaticMesh* CubeMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	TestNotNull(TEXT("Loaded Cube mesh"), CubeMesh);

	TestEnv.SpawnBlockingBox(FVector(300.0, 0.0, 500.0), FVector(20.0, 200.0, 200.0));

	FProjectileCoreConfigSharedFragment CoreConfig;
	CoreConfig.InitialSpeed = 3000.0f;
	CoreConfig.MaxLifetime = 2.0f;

	UMassEntityConfigAsset* Config = UE::MassProjectileFX::Tests::MakeConfigAsset(TEXT("FX_DedicatedServerCfg"), CoreConfig);
	UProjectileFXTrait* FXTrait = NewObject<UProjectileFXTrait>(Config);
	FXTrait->BodyMode = EProjectileBodyMode::ISM;
	FXTrait->BodyMesh = CubeMesh;
	FXTrait->BodyNDC = BodyAsset;
	FXTrait->TrailNDC = TrailAsset;
	FXTrait->ImpactNDC = ImpactAsset;
	Config->GetMutableConfig().AddTrait(*FXTrait);

	const uint16 ImpactIdx = TestEnv.FXRegistry->RegisterChannel(ImpactAsset, EProjectileNDCChannelKind::Impact);
	const uint16 TrailIdx = TestEnv.FXRegistry->RegisterChannel(TrailAsset, EProjectileNDCChannelKind::Trail);

	FProjectileLaunchRequest Req;
	Req.Config = Config;
	Req.Origin = FVector(0.0, 0.0, 500.0);
	Req.Direction = FVector::ForwardVector;
	TestTrue(TEXT("Projectile launched"), TestEnv.Subsystem->LaunchProjectile(Req).IsValid());

	for (int32 i = 0; i < 15; ++i)
	{
		TestEnv.Tick(1.0f / 60.0f);
		TestEqual(TEXT("Dedicated server zero impact writes"), TestEnv.FXRegistry->GetChannelStats(ImpactIdx).WriteCallsThisFrame, 0);
		TestEqual(TEXT("Dedicated server zero trail writes"), TestEnv.FXRegistry->GetChannelStats(TrailIdx).WriteCallsThisFrame, 0);
	}

	TestEqual(TEXT("Dedicated server zero ISM pools"), TestEnv.FXRegistry->GetActiveISMPoolCount(), 0);
	TestEqual(TEXT("Dedicated server zero ISM instances"), TestEnv.FXRegistry->GetActiveISMInstanceCount(), 0);
	TestEqual(TEXT("Zero active contexts remaining"), TestEnv.Subsystem->GetActiveContextCount(), 0u);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FProjectileFXTrailContinuityTest,
	"GameplayMassProjectile.FX.TrailContinuityForFastProjectiles",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FProjectileFXTrailContinuityTest::RunTest(const FString& Parameters)
{
	UE::MassProjectileFX::Tests::FScopedFXTestWorld TestEnv;
	if (!TestTrue(TEXT("Test world initialized"), TestEnv.Init())) { return false; }

	UNiagaraDataChannelAsset* TrailAsset = UE::MassProjectileFX::Tests::CreateTransientNDCAsset(
		TestEnv.World, TEXT("FX_ContinuityTrailNDC"), EProjectileNDCChannelKind::Trail, false);

	FProjectileCoreConfigSharedFragment CoreConfig;
	CoreConfig.InitialSpeed = 18000.0f; // 600 cm at 30 Hz (2 substeps/frame)
	CoreConfig.MaxLifetime = 2.0f;

	UMassEntityConfigAsset* Config = UE::MassProjectileFX::Tests::MakeConfigAsset(TEXT("FX_TrailCfg"), CoreConfig);
	UProjectileFXTrait* FXTrait = NewObject<UProjectileFXTrait>(Config);
	FXTrait->BodyMode = EProjectileBodyMode::None;
	FXTrait->TrailNDC = TrailAsset;
	FXTrait->TrailStepDistanceCm = 100.0f;
	FXTrait->TrailPointsPerFrameMax = 6;
	Config->GetMutableConfig().AddTrait(*FXTrait);

	const uint16 TrailIdx = TestEnv.FXRegistry->RegisterChannel(TrailAsset, EProjectileNDCChannelKind::Trail);

	FProjectileLaunchRequest Req;
	Req.Config = Config;
	Req.Origin = FVector(0.0, 0.0, 500.0);
	Req.Direction = FVector::ForwardVector;
	TestTrue(TEXT("Projectile launched"), TestEnv.Subsystem->LaunchProjectile(Req).IsValid());

	UE::MassProjectileFX::Tests::FTestTrailNDCReader Reader;
	Reader.Init(TrailAsset->Get());

	// Frame 1: 600 cm / 100 cm = 6 contiguous segments.
	TestEnv.Tick(1.0f / 30.0f);
	TestEqual(TEXT("Frame 1 wrote 6 trail points"), TestEnv.FXRegistry->GetChannelStats(TrailIdx).EntriesWrittenThisFrame, 6);

	FVector Frame1End = FVector::ZeroVector;
	{
		FNDCScopedReader<UE::MassProjectileFX::Tests::FTestTrailNDCReader> Scoped(Reader);
		FNDCAccessContextInst AccessContext = UE::MassProjectileFX::Tests::MakeReadAccessContext(TrailAsset->Get());
		TestTrue(TEXT("Frame 1 Trail BeginRead"), Scoped->BeginRead(TestEnv.World, TrailAsset->Get(), AccessContext, false));
		TestEqual(TEXT("Frame 1 Num == 6"), Scoped->Num(), 6);

		FVector ExpectedPrev = Req.Origin;
		for (int32 i = 0; i < 6; ++i)
		{
			FVector Pos, PrevPos;
			Scoped->ReadLocation(i, Pos);
			Scoped->ReadPrevLocation(i, PrevPos);
			TestTrue(TEXT("Trail segment continuous within frame"), PrevPos.Equals(ExpectedPrev, 0.1));
			ExpectedPrev = Pos;
		}
		Frame1End = ExpectedPrev;
		TestNearlyEqual(TEXT("Frame 1 total advance == 600 cm"), static_cast<float>(Frame1End.X), 600.0f, 1.0f);
	}

	// Frame 2: next segment starts exactly at Frame1End (zero multi-substep gap).
	TestEnv.Tick(1.0f / 30.0f);
	{
		FNDCScopedReader<UE::MassProjectileFX::Tests::FTestTrailNDCReader> Scoped(Reader);
		FNDCAccessContextInst AccessContext = UE::MassProjectileFX::Tests::MakeReadAccessContext(TrailAsset->Get());
		TestTrue(TEXT("Frame 2 Trail BeginRead"), Scoped->BeginRead(TestEnv.World, TrailAsset->Get(), AccessContext, false));
		TestEqual(TEXT("Frame 2 Num == 6"), Scoped->Num(), 6);

		FVector FirstPrev = FVector::ZeroVector;
		Scoped->ReadPrevLocation(0, FirstPrev);
		TestTrue(TEXT("Frame 2 trail starts seamlessly from Frame 1 end"), FirstPrev.Equals(Frame1End, 0.1));
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FProjectileFXTrailIdReuseTest,
	"GameplayMassProjectile.FX.TrailIdOnEntityReuse",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FProjectileFXTrailIdReuseTest::RunTest(const FString& Parameters)
{
	using namespace UE::MassProjectileFX::Tests;
	FScopedFXTestWorld Env{};
	if (!TestTrue(TEXT("World initialized"), Env.Init())) { return false; }

	auto* Trail{CreateTransientNDCAsset(Env.World, NAME_None, EProjectileNDCChannelKind::Trail)};
	FProjectileCoreConfigSharedFragment Core{};
	Core.InitialSpeed = 66000.0f;
	Core.MaxRange = 2150.0f; // Expire after two 60 Hz frames, about 22 m from the muzzle.
	auto* Config{MakeConfigAsset(NAME_None, Core)};
	auto* FX{NewObject<UProjectileFXTrait>(Config)};
	FX->BodyMode = EProjectileBodyMode::None;
	FX->TrailNDC = Trail;
	FX->TrailPointsPerFrameMax = 2;
	Config->GetMutableConfig().AddTrait(*FX);

	FTestTrailNDCReader Reader{};
	Reader.Init(Trail->Get());
	const auto TickAndReadId = [&]()
	{
		Env.Tick();
		FNDCScopedReader<FTestTrailNDCReader> Scoped{Reader};
		FNDCAccessContextInst Context{MakeReadAccessContext(Trail->Get())};
		int32 StartId{}, EndId{};
		TestTrue(TEXT("Read both trail segments"), Scoped->BeginRead(Env.World, Trail->Get(), Context, false)
			&& Scoped->Num() == 2 && Scoped->ReadTrailId(0, StartId) && Scoped->ReadTrailId(1, EndId));
		TestEqual(TEXT("All segments of one shot share a ribbon"), StartId, EndId);
		return StartId;
	};

	FProjectileLaunchRequest Request{};
	Request.Config = Config;
	Request.Direction = FVector::ForwardVector;
	const FProjectileHandle First{Env.Subsystem->LaunchProjectile(Request)};
	if (!TestTrue(TEXT("First shot launched"), First.IsValid())) { return false; }
	const int32 FirstId{TickAndReadId()};
	TestEqual(TEXT("Terminal segment keeps the same ribbon"), TickAndReadId(), FirstId);
	TestFalse(TEXT("First shot expired"), Env.Subsystem->IsProjectileAlive(First));

	// Fire across the previous aim direction while the last ribbon particles are still alive.
	Request.Direction = FVector::RightVector;
	const FProjectileHandle Second{Env.Subsystem->LaunchProjectile(Request)};
	if (!TestTrue(TEXT("Second shot launched"), Second.IsValid())) { return false; }
	TestEqual(TEXT("Mass recycled the entity slot"), Second.Entity.Index, First.Entity.Index);
	TestNotEqual(TEXT("A recycled slot starts a new ribbon"), TickAndReadId(), FirstId);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FProjectileFXDropCounterUnderCapTest,
	"GameplayMassProjectile.FX.DropCounterUnderCap",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FProjectileFXDropCounterUnderCapTest::RunTest(const FString& Parameters)
{
	UE::MassProjectileFX::Tests::FScopedFXTestWorld TestEnv;
	if (!TestTrue(TEXT("Test world initialized"), TestEnv.Init())) { return false; }

	UNiagaraDataChannelAsset* BodyAsset = UE::MassProjectileFX::Tests::CreateTransientNDCAsset(
		TestEnv.World, TEXT("FX_CapBodyNDC"), EProjectileNDCChannelKind::Body, false);

	FProjectileCoreConfigSharedFragment CoreConfig;
	CoreConfig.InitialSpeed = 1000.0f;
	CoreConfig.MaxLifetime = 2.0f;

	UMassEntityConfigAsset* Config = UE::MassProjectileFX::Tests::MakeConfigAsset(TEXT("FX_CapCfg"), CoreConfig);
	UProjectileFXTrait* FXTrait = NewObject<UProjectileFXTrait>(Config);
	FXTrait->BodyMode = EProjectileBodyMode::NDCParticle;
	FXTrait->BodyNDC = BodyAsset;
	FXTrait->MaxBodyEntriesPerFrame = 5;
	Config->GetMutableConfig().AddTrait(*FXTrait);

	const uint16 BodyIdx = TestEnv.FXRegistry->RegisterChannel(BodyAsset, EProjectileNDCChannelKind::Body, 5);

	FProjectileLaunchRequest Req;
	Req.Config = Config;
	Req.Direction = FVector::ForwardVector;
	for (int32 i = 0; i < 15; ++i)
	{
		Req.Origin = FVector(0.0, static_cast<double>(i) * 10.0, 500.0);
		(void)TestEnv.Subsystem->LaunchProjectile(Req);
	}

	TestEnv.Tick(1.0f / 60.0f);

	const FProjectileNDCChannelFrameStats Stats = TestEnv.FXRegistry->GetChannelStats(BodyIdx);
	TestEqual(TEXT("Capped flush executed 1 write call"), Stats.WriteCallsThisFrame, 1);
	TestEqual(TEXT("Capped flush wrote 5 entries"), Stats.EntriesWrittenThisFrame, 5);
	TestEqual(TEXT("Capped flush dropped 10 overflow entries"), Stats.EntriesDroppedThisFrame, 10);

	UE::MassProjectileFX::Tests::FTestBodyNDCReader Reader;
	Reader.Init(BodyAsset->Get());
	{
		FNDCScopedReader<UE::MassProjectileFX::Tests::FTestBodyNDCReader> Scoped(Reader);
		FNDCAccessContextInst AccessContext = UE::MassProjectileFX::Tests::MakeReadAccessContext(BodyAsset->Get());
		TestTrue(TEXT("Capped Body BeginRead succeeded"), Scoped->BeginRead(TestEnv.World, BodyAsset->Get(), AccessContext, false));
		TestEqual(TEXT("NDC buffer holds exact cap count 5"), Scoped->Num(), 5);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FProjectileFXLauncherAndISMTest,
	"GameplayMassProjectile.FX.LauncherComponentInterfacesAndISMSync",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FProjectileFXLauncherAndISMTest::RunTest(const FString& Parameters)
{
	// Deterministic spread parity.
	const FVector SpreadA1 = UProjectileLauncherComponent::ApplyDeterministicSpread(FVector::ForwardVector, 12.0f, 12345u, 0);
	const FVector SpreadA2 = UProjectileLauncherComponent::ApplyDeterministicSpread(FVector::ForwardVector, 12.0f, 12345u, 0);
	const FVector SpreadB = UProjectileLauncherComponent::ApplyDeterministicSpread(FVector::ForwardVector, 12.0f, 99999u, 0);
	TestTrue(TEXT("Spread is bit-deterministic for identical seed"), SpreadA1.Equals(SpreadA2, 1e-6));
	TestFalse(TEXT("Different seed produces distinct spread"), SpreadA1.Equals(SpreadB, 1e-4));

	UE::MassProjectileFX::Tests::FScopedFXTestWorld TestEnv;
	if (!TestTrue(TEXT("Test world initialized"), TestEnv.Init())) { return false; }

	UStaticMesh* CubeMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	TestNotNull(TEXT("Loaded Cube mesh"), CubeMesh);

	UNiagaraDataChannelAsset* ImpactAsset = UE::MassProjectileFX::Tests::CreateTransientNDCAsset(
		TestEnv.World, TEXT("FX_ISM_ImpactNDC"), EProjectileNDCChannelKind::Impact, true);

	UPhysicalMaterial* MetalMat = NewObject<UPhysicalMaterial>(GetTransientPackage(), NAME_None, RF_Transient);
	MetalMat->SurfaceType = SurfaceType2;

	AActor* MovingHost = TestEnv.SpawnBlockingBox(FVector(500.0, 0.0, 500.0), FVector(30.0, 100.0, 100.0), MetalMat, EComponentMobility::Movable);
	AActor* AllowedTarget = TestEnv.SpawnBlockingBox(FVector(550.0, 60.0, 500.0), FVector(20.0, 20.0, 20.0));
	AActor* FilteredTarget = TestEnv.SpawnBlockingBox(FVector(550.0, -60.0, 500.0), FVector(20.0, 20.0, 20.0));

	AProjectileFXTestListenerActor* ListenerActor = TestEnv.World->SpawnActor<AProjectileFXTestListenerActor>(
		FVector(0.0, 0.0, 500.0), FRotator::ZeroRotator);
	TestNotNull(TEXT("Spawned ListenerActor"), ListenerActor);
	ListenerActor->BlockedTargets.Add(TObjectKey<AActor>(FilteredTarget));
	TestEnv.Subsystem->SetImpactAudioSink(ListenerActor);

	FProjectileCoreConfigSharedFragment CoreConfig;
	CoreConfig.InitialSpeed = 2000.0f;
	CoreConfig.MaxLifetime = 5.0f;

	UMassEntityConfigAsset* Config = UE::MassProjectileFX::Tests::MakeConfigAsset(TEXT("FX_LauncherISMCfg"), CoreConfig);

	UProjectileStickyTrait* Sticky = NewObject<UProjectileStickyTrait>(Config);
	Sticky->StickyConfig.bStickToMovingActors = true;
	Sticky->StickyConfig.MaxStuckLifetime = 5.0f;
	Config->GetMutableConfig().AddTrait(*Sticky);

	UProjectileDetonationTrait* Det = NewObject<UProjectileDetonationTrait>(Config);
	Det->DetonationConfig.ExplosionRadius = 300.0f;
	Det->DetonationConfig.bRequireLineOfSight = false;
	Det->DetonationConfig.bDetonateOnTerminalImpact = false;
	Config->GetMutableConfig().AddTrait(*Det);

	UProjectileFXTrait* FXTrait = NewObject<UProjectileFXTrait>(Config);
	FXTrait->BodyMode = EProjectileBodyMode::ISM;
	FXTrait->BodyMesh = CubeMesh;
	FXTrait->ImpactNDC = ImpactAsset;
	FXTrait->ImpactCategory = 3;
	FXTrait->SurfaceVariantMap.Add(SurfaceType2, 11);
	Config->GetMutableConfig().AddTrait(*FXTrait);

	ListenerActor->LauncherComp->DefaultConfig = Config;
	ListenerActor->LauncherComp->bAutoIgnoreOwner = true;

	ListenerActor->LauncherComp->OnProjectileImpactNative.AddLambda([ListenerActor](const FProjectileImpactEvent&)
	{
		ListenerActor->DispatchOrderLog.Add(TEXT("Launcher"));
	});
	FDelegateHandle GlobalImpactHandle = TestEnv.Subsystem->OnAnyProjectileImpactNative.AddLambda([ListenerActor](const FProjectileImpactEvent&)
	{
		ListenerActor->DispatchOrderLog.Add(TEXT("Subsystem"));
	});

	int32 FilteredDetonationCount = -1;
	bool bSawAllowedTarget = false;
	bool bSawFilteredTarget = false;
	FDelegateHandle GlobalDetHandle = TestEnv.Subsystem->OnProjectileDetonationsBatch.AddLambda(
		[&](TConstArrayView<FProjectileDetonationEvent> Events)
		{
			if (!Events.IsEmpty())
			{
				FilteredDetonationCount = Events[0].Targets.Num();
				for (const FProjectileDetonationTarget& Target : Events[0].Targets)
				{
					if (Target.Hit.GetActor() == AllowedTarget)
					{
						bSawAllowedTarget = true;
					}
					if (Target.Hit.GetActor() == FilteredTarget)
					{
						bSawFilteredTarget = true;
					}
				}
			}
		});

	const FProjectileHandle Handle = ListenerActor->LauncherComp->LaunchProjectile(777);
	TestTrue(TEXT("Launcher returned valid handle"), Handle.IsValid());

	// Flight ticks -> ISM instance created & previous transform tracked.
	TestEnv.Tick(1.0f / 60.0f);
	TestEnv.Tick(1.0f / 60.0f);
	TestEqual(TEXT("ISM instance active during flight"), TestEnv.FXRegistry->GetActiveISMInstanceCount(), 1);
	UInstancedStaticMeshComponent* ISM = TestEnv.FXRegistry->FindISMComponentForMesh(CubeMesh);
	TestNotNull(TEXT("ISM component created for CubeMesh"), ISM);
	if (ISM)
	{
		FTransform CurrT, PrevT;
		TestTrue(TEXT("GetInstanceTransform succeeded"), ISM->GetInstanceTransform(0, CurrT, true));
		TestTrue(TEXT("GetInstancePrevTransform succeeded"), ISM->GetInstancePrevTransform(0, PrevT, true));
		TestTrue(TEXT("ISM current location advanced ahead of prev location"),
			CurrT.GetLocation().X > PrevT.GetLocation().X + 10.0);
	}

	// Advance until stuck onto MovingHost.
	for (int32 i = 0; i < 20 && ListenerActor->ListenerImpacts.IsEmpty(); ++i)
	{
		TestEnv.Tick(1.0f / 60.0f);
	}

	TestEqual(TEXT("Listener received 1 impact event"), ListenerActor->ListenerImpacts.Num(), 1);
	if (ListenerActor->ListenerImpacts.Num() == 1)
	{
		TestEqual(TEXT("ImpactType is Stuck"), ListenerActor->ListenerImpacts[0], EProjectileImpactType::Stuck);
	}
	TestEqual(TEXT("Event dispatch routed in exact order (Listener -> Launcher -> Subsystem)"),
		ListenerActor->DispatchOrderLog.Num(), 3);
	if (ListenerActor->DispatchOrderLog.Num() == 3)
	{
		TestEqual(TEXT("Order[0] == Listener"), ListenerActor->DispatchOrderLog[0], FString(TEXT("Listener")));
		TestEqual(TEXT("Order[1] == Launcher"), ListenerActor->DispatchOrderLog[1], FString(TEXT("Launcher")));
		TestEqual(TEXT("Order[2] == Subsystem"), ListenerActor->DispatchOrderLog[2], FString(TEXT("Subsystem")));
	}

	// Move host while stuck and verify ISM updates with PrevTransform != CurrTransform.
	const FVector HostDelta(0.0, 45.0, 0.0);
	MovingHost->AddActorWorldOffset(HostDelta);
	TestEnv.Tick(1.0f / 60.0f);
	if (ISM)
	{
		FTransform StuckCurr, StuckPrev;
		ISM->GetInstanceTransform(0, StuckCurr, true);
		ISM->GetInstancePrevTransform(0, StuckPrev, true);
		TestNearlyEqual(TEXT("Stuck ISM tracked Y offset"), static_cast<float>(StuckCurr.GetLocation().Y - StuckPrev.GetLocation().Y), 45.0f, 1.0f);
	}

	// Detonate remotely and verify IProjectileTargetFilter + ISM cleanup in Destroy Funnel.
	TestEnv.Subsystem->TriggerDetonation(Handle);
	TestEnv.Tick(1.0f / 60.0f);

	// Verify FilteredTarget was excluded by IProjectileTargetFilter while AllowedTarget remained.
	TestFalse(TEXT("TargetFilter blocked FilteredTarget from detonation results"), bSawFilteredTarget);
	TestTrue(TEXT("Unfiltered AllowedTarget included in detonation results"), bSawAllowedTarget);
	TestTrue(TEXT("Detonation received >= 1 unfiltered target"), FilteredDetonationCount >= 1);
	TestEqual(TEXT("ISM instance released by Destroy Funnel"), TestEnv.FXRegistry->GetActiveISMInstanceCount(), 0);
	TestEqual(TEXT("Zero active contexts remaining"), TestEnv.Subsystem->GetActiveContextCount(), 0u);

	// Also verify ImpactAudioSink receives batched surface impact callbacks on a non-sticky FX config.
	UMassEntityConfigAsset* NonStickyConfig = UE::MassProjectileFX::Tests::MakeConfigAsset(TEXT("FX_AudioCfg"), CoreConfig);
	UProjectileFXTrait* AudioFXTrait = NewObject<UProjectileFXTrait>(NonStickyConfig);
	AudioFXTrait->ImpactNDC = ImpactAsset;
	AudioFXTrait->ImpactCategory = 3;
	AudioFXTrait->SurfaceVariantMap.Add(SurfaceType2, 11);
	NonStickyConfig->GetMutableConfig().AddTrait(*AudioFXTrait);
	TestEnv.FXRegistry->RegisterChannel(ImpactAsset, EProjectileNDCChannelKind::Impact);

	FProjectileLaunchRequest ImpactAudioReq;
	ImpactAudioReq.Config = NonStickyConfig;
	ImpactAudioReq.Origin = FVector(450.0, 0.0, 500.0);
	ImpactAudioReq.Direction = FVector::ForwardVector;
	TestEnv.Subsystem->SetImpactAudioSink(ListenerActor);
	TestTrue(TEXT("Projectile launched"), TestEnv.Subsystem->LaunchProjectile(ImpactAudioReq).IsValid());
	TestEnv.Tick(1.0f / 60.0f);
	TestEnv.Tick(1.0f / 60.0f);

	TestTrue(TEXT("ImpactAudioSink notified on impact FX flush"), ListenerActor->AudioCallCount >= 1);
	TestEqual(TEXT("ImpactAudioSink received SurfaceVariant == 11"), ListenerActor->LastAudioSurfaceVariant, static_cast<uint8>(11));
	TestEqual(TEXT("ImpactAudioSink received ImpactCategory == 3"), ListenerActor->LastAudioCategory, static_cast<uint8>(3));

	TestEnv.Subsystem->OnAnyProjectileImpactNative.Remove(GlobalImpactHandle);
	TestEnv.Subsystem->OnProjectileDetonationsBatch.Remove(GlobalDetHandle);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FProjectileFXNDCFlushPerfTest,
	"GameplayMassProjectile.FX.NDCFlushPerformanceBudget",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FProjectileFXNDCFlushPerfTest::RunTest(const FString& Parameters)
{
	UE::MassProjectileFX::Tests::FScopedFXTestWorld TestEnv;
	if (!TestTrue(TEXT("Test world initialized"), TestEnv.Init())) { return false; }

	UNiagaraDataChannelAsset* BodyAsset = UE::MassProjectileFX::Tests::CreateTransientNDCAsset(
		TestEnv.World, TEXT("FX_PerfBodyNDC"), EProjectileNDCChannelKind::Body, false);
	UNiagaraDataChannelAsset* TrailAsset = UE::MassProjectileFX::Tests::CreateTransientNDCAsset(
		TestEnv.World, TEXT("FX_PerfTrailNDC"), EProjectileNDCChannelKind::Trail, false);
	UNiagaraDataChannelAsset* ImpactAsset = UE::MassProjectileFX::Tests::CreateTransientNDCAsset(
		TestEnv.World, TEXT("FX_PerfImpactNDC"), EProjectileNDCChannelKind::Impact, true);

	// Launch from -250 cm so the entire batch hits the front face at 980 cm on tick 25.
	TestEnv.SpawnBlockingBox(FVector(1000.0, 0.0, 500.0), FVector(20.0, 5000.0, 500.0));

	FProjectileCoreConfigSharedFragment CoreConfig;
	CoreConfig.InitialSpeed = 3000.0f;
	CoreConfig.MaxLifetime = 2.0f;

	UMassEntityConfigAsset* Config = UE::MassProjectileFX::Tests::MakeConfigAsset(TEXT("FX_PerfCfg"), CoreConfig);
	UProjectileFXTrait* FXTrait = NewObject<UProjectileFXTrait>(Config);
	FXTrait->BodyMode = EProjectileBodyMode::NDCParticle;
	FXTrait->BodyNDC = BodyAsset;
	FXTrait->TrailNDC = TrailAsset;
	FXTrait->ImpactNDC = ImpactAsset;
	FXTrait->TrailPointsPerFrameMax = 2;
	FXTrait->TrailStepDistanceCm = 200.0f;
	Config->GetMutableConfig().AddTrait(*FXTrait);

	const uint16 BodyIdx{TestEnv.FXRegistry->RegisterChannel(BodyAsset, EProjectileNDCChannelKind::Body)};
	const uint16 TrailIdx{TestEnv.FXRegistry->RegisterChannel(TrailAsset, EProjectileNDCChannelKind::Trail)};
	const uint16 ImpactIdx{TestEnv.FXRegistry->RegisterChannel(ImpactAsset, EProjectileNDCChannelKind::Impact)};
	FProjectileLaunchRequest Req{};
	Req.Config = Config;
	Req.Direction = FVector::ForwardVector;
	for (int32 I{0}; I < 1000; ++I)
	{
		Req.Origin = FVector(-250.0, static_cast<double>(I - 500) * 2.0, 500.0);
		(void)TestEnv.Subsystem->LaunchProjectile(Req);
	}
	for (int32 Frame{0}; Frame < 4; ++Frame)
	{
		TestEnv.Tick();
	}

	TArray<double> FlushTimesMs;
	TArray<double> SimTimesMs;
	FlushTimesMs.Reserve(20);
	SimTimesMs.Reserve(20);

	for (int32 Frame = 0; Frame < 20; ++Frame)
	{
		TestEnv.Tick(1.0f / 60.0f);
		TestEqual(TEXT("Steady body count"), TestEnv.FXRegistry->GetChannelStats(BodyIdx).EntriesWrittenThisFrame, 1000);
		TestEqual(TEXT("Steady trail count"), TestEnv.FXRegistry->GetChannelStats(TrailIdx).EntriesWrittenThisFrame, 1000);
		FlushTimesMs.Add(TestEnv.FXRegistry->GetLastNDCFlushMs());
		SimTimesMs.Add(TestEnv.Subsystem->GetLastSimulationExecuteMs());
	}

	auto ComputeAvgAndP95 = [](TArray<double> Samples, double& OutAvg, double& OutP95)
	{
		if (Samples.IsEmpty())
		{
			OutAvg = 0.0;
			OutP95 = 0.0;
			return;
		}
		double Sum = 0.0;
		for (const double V : Samples)
		{
			Sum += V;
		}
		OutAvg = Sum / static_cast<double>(Samples.Num());
		Samples.Sort();
		const int32 P95Idx = FMath::Clamp(FMath::CeilToInt(Samples.Num() * 0.95) - 1, 0, Samples.Num() - 1);
		OutP95 = Samples[P95Idx];
	};

	double FlushAvg = 0.0;
	double FlushP95 = 0.0;
	double SimAvg = 0.0;
	double SimP95 = 0.0;
	ComputeAvgAndP95(FlushTimesMs, FlushAvg, FlushP95);
	ComputeAvgAndP95(SimTimesMs, SimAvg, SimP95);

	// A generous regression ceiling accommodates slower Development Editor hosts.
	UE_LOGFMT(LogMassProjectile, Display, "FX Perf Benchmark 1000 shots, 20 steady ticks, flush avg {FlushAvg} ms, P95 {FlushP95} ms, sim avg {SimAvg} ms, P95 {SimP95} ms",
		FlushAvg, FlushP95, SimAvg, SimP95);
	TestTrue(TEXT("Steady flush P95 measured and under 1 ms"), FlushP95 > 0.0 && FlushP95 < 1.0);

	TestEnv.Tick();
	TestEqual(TEXT("Simultaneous impact count"), TestEnv.FXRegistry->GetChannelStats(ImpactIdx).EntriesWrittenThisFrame, 1000);
	UE_LOGFMT(LogMassProjectile, Display, "FX Perf Benchmark 1000 simultaneous impacts, flush {FlushMs} ms, sim {SimMs} ms",
		("FlushMs", TestEnv.FXRegistry->GetLastNDCFlushMs()), ("SimMs", TestEnv.Subsystem->GetLastSimulationExecuteMs()));
	TestEqual(TEXT("Zero active contexts remaining after FX perf benchmark"), TestEnv.Subsystem->GetActiveContextCount(), 0u);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FProjectileMixedRoutingAndRegistryGrowthTest,
	"GameplayMassProjectile.FX.MixedRoutingAndRegistryGrowth",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FProjectileMixedRoutingAndRegistryGrowthTest::RunTest(const FString& Parameters)
{
	using namespace UE::MassProjectileFX::Tests;
	for (const uint8 First : {uint8(7), uint8(42)})
	{
		FScopedFXTestWorld Env{};
		if (!TestTrue(TEXT("World initialized"), Env.Init()))
		{
			return false;
		}
		const uint8 Second{static_cast<uint8>(49 - First)};
		auto* Body{CreateTransientNDCAsset(Env.World, NAME_None, EProjectileNDCChannelKind::Body)};
		const uint16 Index{Env.FXRegistry->RegisterChannel(Body, EProjectileNDCChannelKind::Body)};
		const auto* Original{Env.FXRegistry->GetChannel(Index)};
		UNiagaraDataChannelAsset* Other{nullptr};
		for (int32 I{0}; I < 32; ++I)
		{
			Other = CreateTransientNDCAsset(Env.World, NAME_None, EProjectileNDCChannelKind::Body);
			Env.FXRegistry->RegisterChannel(Other, EProjectileNDCChannelKind::Body);
		}

		auto* Current{Env.FXRegistry->GetMutableChannel(Index)};
		if (!TestTrue(TEXT("Channel storage survives registry growth"), Current && Current == Original))
		{
			return false;
		}
		// Rebind to a different layout and back, revisiting all cached variable pointers.
		Current->BodyWriter.Init(Other->Get());
		Current->BodyWriter.Init(Body->Get());

		auto Fire = [&](uint8 Category, uint8 Variant, UNiagaraDataChannelAsset* Asset)
		{
			auto* Config{MakeConfigAsset(NAME_None, {})};
			auto* FX{NewObject<UProjectileFXTrait>(Config)};
			FX->ImpactCategory = Category;
			FX->BodyScale = Category;
			FX->BodyMode = EProjectileBodyMode::NDCParticle;
			FX->BodyNDC = Asset;
			FX->SurfaceVariantMap.Add(SurfaceType62, Variant);
			Config->GetMutableConfig().AddTrait(*FX);
			FProjectileLaunchRequest Request{};
			Request.Config = Config;
			return Env.Subsystem->LaunchProjectile(Request);
		};
		const auto A{Fire(First, 1, Body)};
		const auto B{Fire(Second, 1, Body)};
		const auto Same{Fire(First, 1, Body)};
		const auto Surface{Fire(First, 2, Body)};
		const auto Channel{Fire(First, 1, Other)};
		Env.Tick();
		auto Routing = [&](const FProjectileHandle& Handle)
		{
			return Env.EntityManager->GetConstSharedFragmentDataPtr<FProjectileFXRoutingSharedFragment>(Handle.Entity);
		};
		const auto* RA{Routing(A)};
		const auto* RB{Routing(B)};
		TestTrue(TEXT("Distinct settings survive either insertion order"), RA && RB && RA != RB
			&& RA->ImpactCategory == First && RA->BodyScale == First && RB->ImpactCategory == Second && RB->BodyScale == Second);
		TestTrue(TEXT("Identical settings still share"), RA && Routing(Same) == RA);
		TestTrue(TEXT("Last surface entry participates in sharing"), Routing(Surface) && Routing(Surface) != RA
			&& Routing(Surface)->SurfaceVariant[62] == 2);
		TestTrue(TEXT("Distinct channel routes independently"), Routing(Channel) && Routing(Channel)->BodyChannel != Index);

		FTestBodyNDCReader Reader{};
		Reader.Init(Body->Get());
		FNDCScopedReader<FTestBodyNDCReader> Scoped{Reader};
		FNDCAccessContextInst AccessContext{MakeReadAccessContext(Body->Get())};
		FVector Position{};
		TestTrue(TEXT("First writer still delivers valid positions after rebind"), Scoped->BeginRead(Env.World, Body->Get(), AccessContext, false)
			&& Scoped->Num() == 4 && Scoped->ReadLocation(0, Position) && Position.X > 0.0);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FProjectileImpactDistanceAndCancellationTest,
	"GameplayMassProjectile.FX.ImpactDistanceAndCancellation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FProjectileImpactDistanceAndCancellationTest::RunTest(const FString& Parameters)
{
	using namespace UE::MassProjectileFX::Tests;
	FScopedFXTestWorld Env{};
	if (!TestTrue(TEXT("World initialized"), Env.Init()))
	{
		return false;
	}
	Env.SpawnBlockingBox(FVector(20, 0, 500), FVector(5, 250, 100));
	for (float Radius : {0.0f, 3.0f})
	{
		FProjectileCoreConfigSharedFragment Core{};
		Core.InitialSpeed = 3000.0f;
		Core.TraceRadius = Radius;
		auto* Plain{MakeConfigAsset(NAME_None, Core)};
		auto* Decorated{MakeConfigAsset(NAME_None, Core)};
		Decorated->GetMutableConfig().AddTrait(*NewObject<UProjectileFXTrait>(Decorated));
		for (auto* Config : {Plain, Decorated})
		{
			auto* Detonation{NewObject<UProjectileDetonationTrait>(Config)};
			Detonation->DetonationConfig.bDetonateOnTerminalImpact = false;
			Config->GetMutableConfig().AddTrait(*Detonation);
		}
		for (float Hz : {30.0f, 60.0f, 120.0f})
		{
			int32 Impacts{0};
			int32 Detonations{0};
			const auto DetonationBinding{Env.Subsystem->OnProjectileDetonationsBatch.AddLambda(
				[&](TConstArrayView<FProjectileDetonationEvent> Events)
				{
					Detonations += Events.Num();
					for (const auto& Event : Events)
					{
						TestTrue(TEXT("Immediate detonation stays at launch point"), Event.Origin.Equals(FVector(0, 0, 500), 0.1));
					}
				})};
			const auto Binding{Env.Subsystem->OnAnyProjectileImpactNative.AddLambda([&](const FProjectileImpactEvent& Event)
			{
				++Impacts;
				TestTrue(TEXT("Distance ends at swept center before skin offset"), FMath::IsNearlyEqual(Event.DistanceTraveled, 15.0f - Radius, 0.1f));
			})};
			for (auto* Config : {Plain, Decorated})
			{
				FProjectileLaunchRequest Req{};
				Req.Config = Config;
				Req.Origin = FVector(0, 0, 500);
				TestTrue(TEXT("Projectile launched"), Env.Subsystem->LaunchProjectile(Req).IsValid());
				FProjectileCommand Cancel{};
				Cancel.TargetHandle = Env.Subsystem->LaunchProjectile(Req);
				Cancel.Payload = FInstancedStruct::Make<FProjectileCmd_Destroy>();
				Env.Subsystem->QueueCommand(Cancel);
				Env.Subsystem->TriggerDetonation(Env.Subsystem->LaunchProjectile(Req));
			}
			Env.Tick(1.0f / Hz);
			Env.Subsystem->OnAnyProjectileImpactNative.Remove(Binding);
			Env.Subsystem->OnProjectileDetonationsBatch.Remove(DetonationBinding);
			TestEqual(TEXT("Each command detonates once"), Detonations, 2);
			TestEqual(TEXT("Only the two uncancelled shots impact"), Impacts, 2);
			TestEqual(TEXT("Both simulation paths release all contexts"), Env.Subsystem->GetActiveContextCount(), 0u);
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FProjectileGatherThresholdContinuityTest,
	"GameplayMassProjectile.FX.GatherThresholdContinuity",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FProjectileGatherThresholdContinuityTest::RunTest(const FString& Parameters)
{
	using namespace UE::MassProjectileFX::Tests;
	auto* Registry{UProjectileNetConfigRegistry::GetMutableDefaultRegistry()};
	for (int32 Count : {255, 256})
	{
		FScopedFXTestWorld Env{};
		if (!TestTrue(TEXT("World initialized"), Env.Init()))
		{
			return false;
		}
		auto* Body{CreateTransientNDCAsset(Env.World, NAME_None, EProjectileNDCChannelKind::Body)};
		auto* Trail{CreateTransientNDCAsset(Env.World, NAME_None, EProjectileNDCChannelKind::Trail)};
		const uint16 BodyIdx{Env.FXRegistry->RegisterChannel(Body, EProjectileNDCChannelKind::Body)};
		const uint16 TrailIdx{Env.FXRegistry->RegisterChannel(Trail, EProjectileNDCChannelKind::Trail)};
		FProjectileLaunchRequest Filler{};
		Filler.Config = MakeConfigAsset(NAME_None, {});
		Filler.Origin = FVector(0, 0, 4000);
		for (int32 I{1}; I < Count; ++I)
		{
			(void)Env.Subsystem->LaunchProjectile(Filler);
		}
		Env.Subsystem->SetNetModeOverrideForTests(NM_Client);
		Env.SpawnBlockingBox(FVector(420, 0, 500), FVector(5, 250, 100));
		auto* Config{MakeConfigAsset(NAME_None, {})};
		auto* FX{NewObject<UProjectileFXTrait>(Config)};
		FX->BodyMode = EProjectileBodyMode::NDCParticle;
		FX->BodyNDC = Body;
		FX->TrailNDC = Trail;
		FX->TrailPointsPerFrameMax = 1;
		Config->GetMutableConfig().AddTrait(*FX);

		FProjectileNetLaunch Remote{};
		Remote.NetworkId = 101;
		Remote.ConfigIndex = Registry->RegisterTransientConfigForTests(Config);
		Remote.Origin = FVector(0, 0, 500);
		Remote.Direction = FVector::ForwardVector;
		Remote.FireServerTime = Env.World->GetTimeSeconds() - 0.1;
		const auto Shot{Env.Subsystem->LaunchRemoteCosmeticProjectile(Remote)};
		FVector Last{Remote.Origin};
		for (int32 Frame{0}; Frame < 3; ++Frame)
		{
			Env.Tick();
			TestEqual(TEXT("Gather path at threshold"), Env.Subsystem->DidParallelFXGatherThisFrame(), Count == 256);
			FVector Previous{}, Current{};
			if (Frame < 2)
			{
				FTestBodyNDCReader Reader{};
				Reader.Init(Body->Get());
				FNDCScopedReader<FTestBodyNDCReader> Scoped{Reader};
				FNDCAccessContextInst BodyContext{MakeReadAccessContext(Body->Get())};
				TestTrue(TEXT("Read blended body"), Scoped->BeginRead(Env.World, Body->Get(), BodyContext, false) && Scoped->Num() == 1
					&& Scoped->ReadPrevLocation(0, Previous) && Scoped->ReadLocation(0, Current));
				TestTrue(TEXT("Body begins at previous visible endpoint"), Previous.Equals(Last, 0.1));
				TestTrue(TEXT("Catch-up starts at muzzle then moves forward"), Frame == 0 ? Current.Equals(Last, 0.1) : Current.X > Last.X);
			}
			else
			{
				TestFalse(TEXT("Impact on third tick"), Env.Subsystem->IsProjectileAlive(Shot));
				TestEqual(TEXT("No terminal body"), Env.FXRegistry->GetChannelStats(BodyIdx).EntriesWrittenThisFrame, 0);
			}
			if (Frame == 0)
			{
				TestEqual(TEXT("No trail behind muzzle"), Env.FXRegistry->GetChannelStats(TrailIdx).EntriesWrittenThisFrame, 0);
			}
			else
			{
				FTestTrailNDCReader Reader{};
				Reader.Init(Trail->Get());
				FNDCScopedReader<FTestTrailNDCReader> Scoped{Reader};
				FNDCAccessContextInst TrailContext{MakeReadAccessContext(Trail->Get())};
				FVector Start{}, End{};
				TestTrue(TEXT("Read trail including impact segment"), Scoped->BeginRead(Env.World, Trail->Get(), TrailContext, false) && Scoped->Num() == 1
					&& Scoped->ReadPrevLocation(0, Start) && Scoped->ReadLocation(0, End));
				int32 TrailId{};
				TestTrue(TEXT("Remote trail keeps its network ID"), Scoped->ReadTrailId(0, TrailId)
					&& TrailId == static_cast<int32>(Remote.NetworkId));
				TestTrue(TEXT("Trail continues from body"), Start.Equals(Last, 0.1));
				TestTrue(TEXT("Trail reaches visible endpoint"), Frame == 1 ? End.Equals(Current, 0.1) : FMath::Abs(End.X - 415.0) < 3.0);
			}
			Last = Current;
		}
		Registry->ClearTransientConfigsForTests();
		Env.Subsystem->ClearNetModeOverrideForTests();
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FProjectileGameplayBurstCellBoundsTest,
	"GameplayMassProjectile.FX.GameplayBurstCellBounds",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FProjectileGameplayBurstCellBoundsTest::RunTest(const FString& Parameters)
{
	using namespace UE::MassProjectileFX::Tests;
	for (const double CellSizeY : {2500.0, 1000.0})
	{
		FScopedFXTestWorld Env{};
		if (!TestTrue(TEXT("World initialized"), Env.Init()))
		{
			return false;
		}
		auto* Asset{CreateTransientNDCAsset(Env.World, NAME_None, EProjectileNDCChannelKind::Impact, true)};
		auto* GameplayBurst{CastChecked<UNiagaraDataChannel_GameplayBurst>(Asset->Get())};
		auto* CellSizeProp{FindFieldChecked<FStructProperty>(GameplayBurst->GetClass(), TEXT("CellSize"))};
		*CellSizeProp->ContainerPtrToValuePtr<FVector>(GameplayBurst) = FVector(CellSizeY);

		const uint16 Index{Env.FXRegistry->RegisterChannel(Asset, EProjectileNDCChannelKind::Impact)};
		auto* Config{MakeConfigAsset(NAME_None, {})};
		auto* FX{NewObject<UProjectileFXTrait>(Config)};
		FX->ImpactNDC = Asset;
		Config->GetMutableConfig().AddTrait(*FX);
		Env.SpawnBlockingBox(FVector(25, 0, 500), FVector(5, 12000, 100));

		// Each signed cell (-1 and 0) contains two hits on opposite sides of its midpoint.
		for (double Y : {-0.8 * CellSizeY, -0.2 * CellSizeY, 0.2 * CellSizeY, 0.8 * CellSizeY})
		{
			FProjectileLaunchRequest Request{};
			Request.Config = Config;
			Request.Origin = FVector(0, Y, 500);
			TestTrue(TEXT("Projectile launched"), Env.Subsystem->LaunchProjectile(Request).IsValid());
		}
		Env.Tick();
		const auto Stats{Env.FXRegistry->GetChannelStats(Index)};
		TestEqual(TEXT("Every impact delivered"), Stats.EntriesWrittenThisFrame, 4);
		TestEqual(TEXT("One BeginWrite call per signed GameplayBurst grid cell"), Stats.WriteCallsThisFrame, 2);

		FTestImpactNDCReader Reader{};
		Reader.Init(Asset->Get());
		for (const double QueryY : {-0.5 * CellSizeY, 0.5 * CellSizeY})
		{
			FNDCScopedReader<FTestImpactNDCReader> Scoped{Reader};
			const FVector QueryLoc{20.0, QueryY, 500.0};
			FNDCAccessContextInst ReadContext{MakeReadAccessContext(Asset->Get(), &QueryLoc)};
			TestTrue(TEXT("GameplayBurst cell BeginRead succeeded"), Scoped->BeginRead(Env.World, Asset->Get(), ReadContext, false));
			TestEqual(TEXT("Each signed cell contains 2 impact entries"), Scoped->Num(), 2);
		}
	}
	return true;
}

#endif // WITH_AUTOMATION_TESTS
