#include "ProjectileWorldSubsystem.h"
#include "Components/PrimitiveComponent.h"
#include "Components/SceneComponent.h"
#include "Containers/Set.h"
#include "DrawDebugHelpers.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Controller.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "HAL/PlatformTime.h"
#include "Mass/EntityHandle.h"
#include "MassArchetypeTypes.h"
#include "MassCommandBuffer.h"
#include "MassEntityConfigAsset.h"
#include "MassEntityManager.h"
#include "MassEntitySubsystem.h"
#include "MassEntityTemplate.h"
#include "MassSimulationSubsystem.h"
#include "MassSpawnerSubsystem.h"
#include "Math/Rotator.h"
#include "Math/UnrealMathUtility.h"
#include "Misc/AssertionMacros.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "CollisionQueryParams.h"
#include "CollisionShape.h"
#include "ProjectileCommands.h"
#include "ProjectileContextPool.h"
#include "ProjectileCoreTrait.h"
#include "ProjectileFragments.h"
#include "ProjectileInterfaces.h"
#include "ProjectileLagCompensatedComponent.h"
#include "ProjectileLauncherComponent.h"
#include "ProjectileLog.h"
#include "ProjectileNetClock.h"
#include "ProjectileNetComponent.h"
#include "ProjectileNetConfigRegistry.h"
#include "ProjectileNetManager.h"
#include "Stats/Stats.h"
#include "Templates/Casts.h"
#include <utility>

void UProjectileWorldSubsystem::DispatchImpacts(TConstArrayView<FProjectileImpactEvent> Events,
	TConstArrayView<TWeakObjectPtr<UProjectileLauncherComponent>> Launchers)
{
	check(IsInGameThread() && Events.Num() == Launchers.Num());
	// Keep source and launcher callbacks ahead of the global listeners.
	for (int32 EventIdx = 0; EventIdx < Events.Num(); ++EventIdx)
	{
		const FProjectileImpactEvent& Event = Events[EventIdx];
		if (UObject* SourceObj = Event.SourceObject.Get())
		{
			if (SourceObj->Implements<UProjectileImpactListener>())
			{
				if (IProjectileImpactListener* NativeListener = Cast<IProjectileImpactListener>(SourceObj))
				{
					NativeListener->OnProjectileImpactNative(Event);
				}
				else
				{
					IProjectileImpactListener::Execute_OnProjectileImpact(SourceObj, FProjectileImpactEventBP::FromNative(Event));
				}
			}
		}
		if (UProjectileLauncherComponent* LauncherComp = Launchers[EventIdx].Get())
		{
			LauncherComp->NotifyProjectileImpact(Event);
		}
	}

	if (OnProjectileImpactsBatch.IsBound())
	{
		OnProjectileImpactsBatch.Broadcast(Events);
	}

	const bool bHasNativeSingle = OnAnyProjectileImpactNative.IsBound();
	const bool bHasBlueprint = OnAnyProjectileImpact.IsBound();
	if (bHasNativeSingle || bHasBlueprint)
	{
		for (const FProjectileImpactEvent& Event : Events)
		{
			if (bHasNativeSingle)
			{
				OnAnyProjectileImpactNative.Broadcast(Event);
			}
			if (bHasBlueprint)
			{
				OnAnyProjectileImpact.Broadcast(FProjectileImpactEventBP::FromNative(Event));
			}
		}
	}
}

void UProjectileWorldSubsystem::AddReferencedObjects(UObject* InThis, FReferenceCollector& Collector)
{
	CastChecked<UProjectileWorldSubsystem>(InThis)->ContextPool.AddReferencedObjects(Collector);
	Super::AddReferencedObjects(InThis, Collector);
}

void UProjectileWorldSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	UMassEntitySubsystem* MassEntitySubsystem = Collection.InitializeDependency<UMassEntitySubsystem>();
	UMassSimulationSubsystem* MassSimulation = Collection.InitializeDependency<UMassSimulationSubsystem>();
	Collection.InitializeDependency<UMassSpawnerSubsystem>();

	if (MassEntitySubsystem)
	{
		EntityManager = &MassEntitySubsystem->GetMutableEntityManager();
	}

	if (MassSimulation)
	{
		OnPrePhysicsStartHandle = MassSimulation->GetOnProcessingPhaseStarted(EMassProcessingPhase::PrePhysics)
			.AddUObject(this, &UProjectileWorldSubsystem::OnPrePhysicsPhaseStart);
	}
	else
	{
		UE_LOG(LogMassProjectile, Warning, TEXT("UProjectileWorldSubsystem::Initialize: UMassSimulationSubsystem unavailable."));
	}
}

void UProjectileWorldSubsystem::PreDeinitialize()
{
	// Mass can release entity storage before our Deinitialize runs.
	if (UWorld* World = GetWorld())
	{
		if (UMassSimulationSubsystem* MassSimulation = World->GetSubsystem<UMassSimulationSubsystem>())
		{
			MassSimulation->GetOnProcessingPhaseStarted(EMassProcessingPhase::PrePhysics).Remove(OnPrePhysicsStartHandle);
		}
	}
	OnPrePhysicsStartHandle.Reset();

	if (EntityManager)
	{
		for (const FStagedLaunch& Staged : StagedLaunches)
		{
			if (Staged.Entity.IsSet() && EntityManager->IsEntityValid(Staged.Entity) && EntityManager->IsEntityReserved(Staged.Entity))
			{
				EntityManager->ReleaseReservedEntity(Staged.Entity);
			}
			ContextPool.Release(Staged.ContextHandle);
		}
	}

	StagedLaunches.Reset();
	Super::PreDeinitialize();
}

void UProjectileWorldSubsystem::Deinitialize()
{
	while (CommandQueue.Dequeue().IsSet())
	{
	}

	if (bSpawnedNetManagerInternally && RegisteredNetManager.IsValid())
	{
		UWorld* World = GetWorld();
		AProjectileNetManager* Manager = RegisteredNetManager.Get();
		if (World && !World->bIsTearingDown && GEngine && GEngine->GetWorldContextFromWorld(World))
		{
			Manager->Destroy();
		}
	}

	CustomCommandHandlers.Reset();
	GroupIndex.Reset();
	GuidanceChannels.Reset();
	StagedLaunches.Reset();
	PendingImpactEvents.Reset();
	PendingDetonationRequests.Reset();
	PendingDetonationEvents.Reset();
	PendingDestroyEntities.Reset();
	CachedTemplateVariants.Reset();
	CachedCameraLocations.Reset();
	TestCameraLocationsOverride.Reset();
	ImpactAudioSink.Reset();
	OnEntitiesDestroyedInFunnel.Clear();
	OnPredictionRejectedNative.Clear();
	bUseTestCameraLocationsOverride = false;
	bDidParallelFXGatherThisFrame = false;
	bSimulateDedicatedServerForTests = false;

	bUseNetModeOverrideForTests = false;
	NetModeOverrideForTests = NM_Standalone;
	NetClock.Reset();
	LaunchValidator.Reset();
	NetTransportOverride = nullptr;
	RegisteredNetManager.Reset();
	bSpawnedNetManagerInternally = false;
	RegisteredNetComponents.Reset();
	NextOwnerPlayerIndex = 1;
	LocalOwnerPlayerIndexOverride = 0;
	bHasLocalOwnerPlayerIndexOverride = false;
	NextNetworkId = 1;
	NextPredictionId = 1;
	NextSpreadSeed = 1;
	NetworkIdToEntity.Reset();
	PredictionIdToEntity.Reset();
	CommandOwners.Reset();
	OnBuildServerPayload.Clear();
	NetworkIdToPredictionId.Reset();
	NetworkIdToPredictionTimestamp.Reset();
	PendingEarlyTerminalEvents.Reset();
	PendingPredictionBlocks.Reset();
	TerminatedPredictions.Reset();
	PendingPredictions.Reset();
	ConfigNetFXCache.Reset();
	NetworkIdToConfigKey.Reset();
	NetworkIdToConfigTimestamp.Reset();
	LocalCueHistory.Reset();
	PendingMulticastLaunches.Reset();
	PendingMulticastTerminalEvents.Reset();
	PendingTerminalIds.Reset();
	GuidanceReplicationState.Reset();
	GuidanceReplicationHz = 20.0f;

	RegisteredLagCompComponents.Reset();
	LiveLagCompHistories.Reset();
	PublishedLagCompSnapshot.Reset();
	CachedFrameServerTime = 0.0;

	WorkerBufferPool.Empty();
	ContextPool.Reset();
	EntityManager = nullptr;

	Super::Deinitialize();
}

FProjectileHandle UProjectileWorldSubsystem::LaunchProjectile(const FProjectileLaunchRequest& Request)
{
	check(IsInGameThread());

	if (IsClientWorld())
	{
		return LaunchPredictedProjectile(Request);
	}

	const uint32 EffectiveSpreadSeed{(Request.SpreadSeed != 0) ? Request.SpreadSeed : AllocateSpreadSeed()};

	if (IsNetworkedWorld() && IsAuthoritativeWorld())
	{
		const UProjectileNetConfigRegistry* Registry = UProjectileNetConfigRegistry::GetDefaultRegistry();
		const uint16 ConfigIndex = Registry ? Registry->FindConfigIndex(Request.Config) : UProjectileNetConfigRegistry::InvalidConfigIndex;
		if (ConfigIndex != UProjectileNetConfigRegistry::InvalidConfigIndex)
		{
			const uint32 NetworkId = AllocateNetworkId();
			const FCachedTemplateVariant* Variant = nullptr;
			const FProjectileHandle Handle = LaunchInternal(
				Request,
				EProjectileSpawnRole::Authoritative,
				true,
				NetworkId,
				0,
				0.0f,
				0.0f,
				0,
				0.0f,
				false,
				true,
				EffectiveSpreadSeed,
				&Variant);

			if (Handle.IsValid())
			{
				FVector SafeDir = Request.Direction;
				SafeDir.Normalize();

				FProjectileNetLaunch NetLaunch;
				NetLaunch.PredictionId = 0;
				NetLaunch.NetworkId = NetworkId;
				NetLaunch.ConfigIndex = ConfigIndex;
				NetLaunch.Origin = Request.Origin;
				NetLaunch.Direction = SafeDir;
				NetLaunch.FireServerTime = GetNetClock().GetServerTimeSeconds(GetWorld());
				NetLaunch.SpreadSeed = EffectiveSpreadSeed;
				NetLaunch.SpeedOverrideQ = FProjectileNetLaunch::QuantizeSpeedOverride(Request.SpeedOverride);
				NetLaunch.OwnerPlayerIndex = 0;
				NetLaunch.GroupTag = Request.GroupTag;
				NetLaunch.GuidanceChannelId = Request.GuidanceChannelId;
				QueueMulticastLaunch(NetLaunch);
			}
			return Handle;
		}
	}

	return LaunchInternal(
		Request,
		EProjectileSpawnRole::Authoritative,
		false,
		0,
		0,
		0.0f,
		0.0f,
		0,
		0.0f,
		false,
		false,
		EffectiveSpreadSeed);
}

void UProjectileWorldSubsystem::QueueCommand(const FProjectileCommand& Command)
{
	CommandQueue.Enqueue(Command);
}

void UProjectileWorldSubsystem::RegisterCommandHandler(const UScriptStruct* CommandStructType, FProjectileCommandHandler Handler)
{
	check(IsInGameThread());
	if (CommandStructType && Handler)
	{
		CustomCommandHandlers.Add(CommandStructType, MoveTemp(Handler));
	}
}

void UProjectileWorldSubsystem::UnregisterCommandHandler(const UScriptStruct* CommandStructType)
{
	check(IsInGameThread());
	if (CommandStructType)
	{
		CustomCommandHandlers.Remove(CommandStructType);
	}
}

void UProjectileWorldSubsystem::TriggerDetonation(const FProjectileHandle& Handle)
{
	check(IsInGameThread());
	FProjectileCommand Cmd;
	Cmd.TargetHandle = Handle;
	Cmd.Payload = FInstancedStruct::Make<FProjectileCmd_Detonate>();
	QueueCommand(Cmd);

	if (IsClientWorld())
	{
		uint32 NetworkId = Handle.NetworkId;
		uint32 PredictionId = Handle.PredictionId;
		if ((NetworkId == 0 || PredictionId == 0) && EntityManager && Handle.Entity.IsSet() && EntityManager->IsEntityActive(Handle.Entity))
		{
			if (const FProjectileNetFragment* NetFrag = EntityManager->GetFragmentDataPtr<FProjectileNetFragment>(Handle.Entity))
			{
				NetworkId = (NetworkId != 0) ? NetworkId : NetFrag->NetworkId;
				PredictionId = (PredictionId != 0) ? PredictionId : NetFrag->PredictionId;
			}
		}

		if (NetworkId != 0 || PredictionId != 0)
		{
			if (UProjectileNetComponent* NetComp = FindLocalNetComponent())
			{
				FProjectileNetCommand NetCmd;
				NetCmd.NetworkId = NetworkId;
				NetCmd.PredictionId = PredictionId;
				NetCmd.CommandType = EProjectileNetCommandType::Detonate;
				NetComp->SendClientCommand(NetCmd);
			}
		}
	}
}

void UProjectileWorldSubsystem::TriggerDetonationByGroup(AActor* Instigator, FGameplayTag GroupTag)
{
	check(IsInGameThread());
	TriggerDetonationByGroupKey(FObjectKey(Instigator), GroupTag);

	if (IsClientWorld() && GroupTag.IsValid())
	{
		if (UProjectileNetComponent* NetComp = FindLocalNetComponent(Instigator))
		{
			FProjectileNetCommand NetCmd;
			NetCmd.CommandType = EProjectileNetCommandType::DetonateGroup;
			NetCmd.GroupTag = GroupTag;
			NetComp->SendClientCommand(NetCmd);
		}
	}
}

void UProjectileWorldSubsystem::TriggerDetonationByGroupKey(FObjectKey InstigatorKey, FGameplayTag GroupTag)
{
	check(IsInGameThread());
	if (!GroupTag.IsValid())
	{
		return;
	}

	const TArray<FMassEntityHandle>* Entities = GroupIndex.Find(TPair<FObjectKey, FGameplayTag>(InstigatorKey, GroupTag));
	if (!Entities)
	{
		return;
	}

	for (const FMassEntityHandle Entity : *Entities)
	{
		FProjectileCommand Cmd;
		Cmd.TargetHandle.Entity = Entity;
		Cmd.Payload = FInstancedStruct::Make<FProjectileCmd_Detonate>();
		QueueCommand(Cmd);
	}
}

void UProjectileWorldSubsystem::SetGuidanceTargetComponent(const FProjectileHandle& Handle, USceneComponent* TargetComp, FName SocketName)
{
	check(IsInGameThread());
	FProjectileCmd_SetGuidanceTarget Payload;
	Payload.Mode = TargetComp ? EProjectileGuidanceMode::TargetComponent : EProjectileGuidanceMode::None;
	Payload.TargetComponent = TargetComp;
	Payload.TargetSocketName = SocketName;

	FProjectileCommand Cmd;
	Cmd.TargetHandle = Handle;
	Cmd.Payload = FInstancedStruct::Make(Payload);
	QueueCommand(Cmd);
}

void UProjectileWorldSubsystem::SetGuidanceTargetLocation(const FProjectileHandle& Handle, FVector TargetLocation)
{
	check(IsInGameThread());
	FProjectileCmd_SetGuidanceTarget Payload;
	Payload.Mode = EProjectileGuidanceMode::WorldLocation;
	Payload.TargetLocation = TargetLocation;

	FProjectileCommand Cmd;
	Cmd.TargetHandle = Handle;
	Cmd.Payload = FInstancedStruct::Make(Payload);
	QueueCommand(Cmd);

	if (IsClientWorld() && (Handle.NetworkId != 0 || Handle.PredictionId != 0))
	{
		if (UProjectileNetComponent* NetComp = FindLocalNetComponent())
		{
			FProjectileNetCommand NetCmd;
			NetCmd.NetworkId = Handle.NetworkId;
			NetCmd.PredictionId = Handle.PredictionId;
			NetCmd.CommandType = EProjectileNetCommandType::SetGuidanceTarget;
			NetCmd.GuidanceMode = EProjectileGuidanceMode::WorldLocation;
			NetCmd.TargetLocation = TargetLocation;
			NetComp->SendClientCommand(NetCmd);
		}
	}
}

void UProjectileWorldSubsystem::SetGuidanceSharedChannel(const FProjectileHandle& Handle, uint32 ChannelId)
{
	check(IsInGameThread());
	FProjectileCmd_SetGuidanceTarget Payload;
	Payload.Mode = (ChannelId != FProjectileGuidanceChannelTable::InvalidChannelId)
		? EProjectileGuidanceMode::SharedChannel
		: EProjectileGuidanceMode::None;
	Payload.ChannelId = ChannelId;

	FProjectileCommand Cmd;
	Cmd.TargetHandle = Handle;
	Cmd.Payload = FInstancedStruct::Make(Payload);
	QueueCommand(Cmd);

	if (IsClientWorld() && (Handle.NetworkId != 0 || Handle.PredictionId != 0))
	{
		if (UProjectileNetComponent* NetComp = FindLocalNetComponent())
		{
			FProjectileNetCommand NetCmd;
			NetCmd.NetworkId = Handle.NetworkId;
			NetCmd.PredictionId = Handle.PredictionId;
			NetCmd.CommandType = EProjectileNetCommandType::SetGuidanceTarget;
			NetCmd.GuidanceMode = Payload.Mode;
			NetCmd.GuidanceChannelId = ChannelId;
			NetComp->SendClientCommand(NetCmd);
		}
	}
}

uint32 UProjectileWorldSubsystem::AcquireGuidanceChannel(const FVector& InitialLocation)
{
	check(IsInGameThread());
	const uint32 ChannelId{GuidanceChannels.Acquire(InitialLocation)};
	if (ChannelId != 0 && IsNetworkedWorld() && IsAuthoritativeWorld())
	{
		FReplicatedGuidancePublishState& State{GuidanceReplicationState.FindOrAdd(ChannelId)};
		State.PendingLocation = InitialLocation;
		State.bDirty = true;
	}
	return ChannelId;
}

void UProjectileWorldSubsystem::UpdateGuidanceChannel(uint32 ChannelId, const FVector& NewLocation)
{
	check(IsInGameThread());
	if (GuidanceChannels.Update(ChannelId, NewLocation) && IsNetworkedWorld() && IsAuthoritativeWorld())
	{
		FReplicatedGuidancePublishState& State = GuidanceReplicationState.FindOrAdd(ChannelId);
		State.PendingLocation = NewLocation;
		State.bDirty = true;
	}
}

void UProjectileWorldSubsystem::ReleaseGuidanceChannel(uint32 ChannelId)
{
	check(IsInGameThread());
	GuidanceChannels.Release(ChannelId);
	GuidanceReplicationState.Remove(ChannelId);
}

bool UProjectileWorldSubsystem::IsProjectileAlive(const FProjectileHandle& Handle) const
{
	check(IsInGameThread());
	return EntityManager != nullptr && Handle.Entity.IsSet() && EntityManager->IsEntityValid(Handle.Entity);
}

bool UProjectileWorldSubsystem::ReleaseContext(uint32 ContextHandle)
{
	check(IsInGameThread());
	const bool bReleased = ContextPool.Release(ContextHandle);
	SET_DWORD_STAT(STAT_MassProjectile_ActiveContexts, static_cast<int32>(ContextPool.GetActiveCount()));
	return bReleased;
}

void UProjectileWorldSubsystem::RemoveEntityFromGroupIndex(FObjectKey InstigatorKey, FGameplayTag GroupTag, FMassEntityHandle Entity)
{
	check(IsInGameThread());
	if (!GroupTag.IsValid() || !Entity.IsSet())
	{
		return;
	}

	const TPair<FObjectKey, FGameplayTag> Key(InstigatorKey, GroupTag);
	if (TArray<FMassEntityHandle>* Entities = GroupIndex.Find(Key))
	{
		Entities->RemoveSingleSwap(Entity, EAllowShrinking::No);
		if (Entities->IsEmpty())
		{
			GroupIndex.Remove(Key);
		}
	}
}

int32 UProjectileWorldSubsystem::GetGroupEntityCount(FObjectKey InstigatorKey, FGameplayTag GroupTag) const
{
	check(IsInGameThread());
	if (const TArray<FMassEntityHandle>* Entities = GroupIndex.Find(TPair<FObjectKey, FGameplayTag>(InstigatorKey, GroupTag)))
	{
		return Entities->Num();
	}
	return 0;
}

void UProjectileWorldSubsystem::SnapshotCameraLocations(const UWorld* World)
{
	check(IsInGameThread());
	CachedCameraLocations.Reset();

	if (bUseTestCameraLocationsOverride)
	{
		CachedCameraLocations.Append(TestCameraLocationsOverride);
		return;
	}

	if (!World)
	{
		return;
	}

	for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
	{
		const APlayerController* PC = It->Get();
		if (PC && PC->IsLocalController())
		{
			FVector ViewLoc = FVector::ZeroVector;
			FRotator ViewRot = FRotator::ZeroRotator;
			PC->GetPlayerViewPoint(ViewLoc, ViewRot);
			CachedCameraLocations.Add(ViewLoc);
		}
	}
}

void UProjectileWorldSubsystem::SetCameraLocationsOverrideForTests(TConstArrayView<FVector> Locations)
{
	check(IsInGameThread());
	TestCameraLocationsOverride.Reset(Locations.Num());
	TestCameraLocationsOverride.Append(Locations.GetData(), Locations.Num());
	bUseTestCameraLocationsOverride = true;
}

void UProjectileWorldSubsystem::ClearCameraLocationsOverrideForTests()
{
	check(IsInGameThread());
	TestCameraLocationsOverride.Reset();
	bUseTestCameraLocationsOverride = false;
}

bool UProjectileWorldSubsystem::IsLocationWithinFXDistance(const FVector& Location, float MaxFXDistance) const
{
	if (MaxFXDistance <= 0.0f || CachedCameraLocations.IsEmpty())
	{
		return true;
	}

	const double MaxDistSq = FMath::Square(static_cast<double>(MaxFXDistance));
	for (const FVector& CameraLoc : CachedCameraLocations)
	{
		if (FVector::DistSquared(Location, CameraLoc) <= MaxDistSq)
		{
			return true;
		}
	}
	return false;
}

void UProjectileWorldSubsystem::GatherFlightFX(const FProjectileFXRoutingSharedFragment& Routing, FMassEntityHandle Entity,
	const FProjectileKinematicsFragment& Motion, const FProjectileLifecycleFragment& Life,
	const FProjectileNetFragment* Net, TArray<FProjectileBodyFXEntry>* Bodies,
	TArray<FProjectileTrailFXEntry>* Trails) const
{
	if (Life.bSkipFlight)
	{
		return;
	}
	const FVector Current{Motion.Location + (Net ? FVector(Net->VisualOffset) : FVector::ZeroVector)};
	if (!IsLocationWithinFXDistance(Current, Routing.MaxFXDistance))
	{
		return;
	}

	const FVector Previous{Motion.PreviousLocation + (Net ? FVector(Net->PreviousVisualOffset) : FVector::ZeroVector)};
	if (Bodies && !Life.bTerminalSegment && Routing.BodyMode == EProjectileBodyMode::NDCParticle
		&& Routing.BodyChannel != FProjectileFXRoutingSharedFragment::InvalidChannel)
	{
		FProjectileBodyFXEntry& Entry{Bodies->AddDefaulted_GetRef()};
		Entry.ChannelIndex = Routing.BodyChannel;
		Entry.Location = Current;
		Entry.PreviousLocation = Previous;
		Entry.Velocity = Motion.Velocity;
		Entry.Scale = Routing.BodyScale;
	}

	if (!Trails || Routing.TrailChannel == FProjectileFXRoutingSharedFragment::InvalidChannel || Routing.TrailPointsPerFrameMax == 0)
	{
		return;
	}
	const double Distance{FVector::Dist(Current, Previous)};
	if (Distance <= KINDA_SMALL_NUMBER)
	{
		return;
	}

	const double Step{Routing.TrailStepDistanceCm > 1.0f ? Routing.TrailStepDistanceCm : 100.0};
	const int32 Count{FMath::Clamp(FMath::CeilToInt32(Distance / Step), 1, static_cast<int32>(Routing.TrailPointsPerFrameMax))};
	// Ribbon particles can outlive a Mass slot. The launch context includes its generation.
	const uint32 LocalTrailId{Life.ContextHandle != FProjectileContextPool::InvalidHandle
		? Life.ContextHandle : GetTypeHash(Entity)};
	const uint32 TrailId{Net && Net->NetworkId != 0 ? Net->NetworkId : LocalTrailId};
	FVector SegmentStart{Previous};
	for (int32 Index{1}; Index <= Count; ++Index)
	{
		FProjectileTrailFXEntry& Entry{Trails->AddDefaulted_GetRef()};
		Entry.ChannelIndex = Routing.TrailChannel;
		Entry.Location = FMath::Lerp(Previous, Current, static_cast<double>(Index) / Count);
		Entry.PreviousLocation = SegmentStart;
		Entry.TrailId = TrailId;
		Entry.Age = Life.Age;
		SegmentStart = Entry.Location;
	}
}

bool UProjectileWorldSubsystem::IsFXDisabledForWorld() const
{
	return !GetWorld() || GetEffectiveNetMode() == NM_DedicatedServer || bSimulateDedicatedServerForTests;
}

void UProjectileWorldSubsystem::SetImpactAudioSink(UObject* InAudioSink)
{
	check(IsInGameThread());
	if (InAudioSink && InAudioSink->Implements<UProjectileImpactAudioSink>())
	{
		ImpactAudioSink = InAudioSink;
	}
	else
	{
		ImpactAudioSink.Reset();
	}
}

void UProjectileWorldSubsystem::OnPrePhysicsPhaseStart(float DeltaSeconds)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(MassProjectile_SpawnCommit);
	SCOPE_CYCLE_COUNTER(STAT_MassProjectile_Spawn);

	LastSimulationExecuteMs = 0.0;
	LastGameThreadProcessorsMs = 0.0;
	bDidParallelFXGatherThisFrame = false;
	WorkerBufferPool.ResetFXBuffersAndTrackPeaks();

	if (const UWorld* World = GetWorld())
	{
		CachedWorldGravityZ = World->GetGravityZ();
	}

	if (!EntityManager || StagedLaunches.IsEmpty())
	{
		return;
	}

	const double StartTime = FPlatformTime::Seconds();

	TArray<FStagedLaunch> LaunchesToCommit;
	Swap(LaunchesToCommit, StagedLaunches);

	TMap<FTemplateVariantKey, TArray<int32>> GroupedIndices;
	for (int32 Index = 0; Index < LaunchesToCommit.Num(); ++Index)
	{
		const FStagedLaunch& Launch = LaunchesToCommit[Index];
		FTemplateVariantKey Key;
		Key.ConfigKey = Launch.ConfigKey;
		Key.Role = Launch.Role;
		Key.bNetworked = Launch.bNetworked;
		GroupedIndices.FindOrAdd(Key).Add(Index);
	}

	TArray<FMassEntityHandle> ReservedBatch;
	TArray<int32> ValidLaunchIndices;

	for (const TPair<FTemplateVariantKey, TArray<int32>>& GroupPair : GroupedIndices)
	{
		const TArray<int32>& Indices = GroupPair.Value;
		if (Indices.IsEmpty())
		{
			continue;
		}

		UMassEntityConfigAsset* ConfigAsset = LaunchesToCommit[Indices[0]].ConfigAsset.Get();
		const FCachedTemplateVariant* Variant = ConfigAsset ? GetOrCreateTemplateVariant(ConfigAsset, GroupPair.Key.Role, GroupPair.Key.bNetworked) : nullptr;
		if (!Variant || !Variant->bValid)
		{
			for (const int32 LaunchIndex : Indices)
			{
				const FStagedLaunch& FailedLaunch = LaunchesToCommit[LaunchIndex];
				if (EntityManager->IsEntityReserved(FailedLaunch.Entity))
				{
					EntityManager->ReleaseReservedEntity(FailedLaunch.Entity);
				}
				if (const FProjectileContextSlot* Slot = ContextPool.Resolve(FailedLaunch.ContextHandle))
				{
					if (Slot->GroupTag.IsValid())
					{
						RemoveEntityFromGroupIndex(Slot->InstigatorKey, Slot->GroupTag, FailedLaunch.Entity);
					}
				}
				UnregisterNetEntity(FailedLaunch.Entity, FailedLaunch.NetworkId, FailedLaunch.PredictionId);
				PendingPredictions.Remove(FailedLaunch.PredictionId);
				ContextPool.Release(FailedLaunch.ContextHandle);
			}
			continue;
		}

		ReservedBatch.Reset(Indices.Num());
		ValidLaunchIndices.Reset(Indices.Num());

		for (const int32 LaunchIndex : Indices)
		{
			const FStagedLaunch& Launch = LaunchesToCommit[LaunchIndex];
			if (EntityManager->IsEntityReserved(Launch.Entity))
			{
				ReservedBatch.Add(Launch.Entity);
				ValidLaunchIndices.Add(LaunchIndex);
			}
			else
			{
				if (const FProjectileContextSlot* Slot = ContextPool.Resolve(Launch.ContextHandle))
				{
					if (Slot->GroupTag.IsValid())
					{
						RemoveEntityFromGroupIndex(Slot->InstigatorKey, Slot->GroupTag, Launch.Entity);
					}
				}
				UnregisterNetEntity(Launch.Entity, Launch.NetworkId, Launch.PredictionId);
				PendingPredictions.Remove(Launch.PredictionId);
				ContextPool.Release(Launch.ContextHandle);
			}
		}

		if (ReservedBatch.IsEmpty())
		{
			continue;
		}

		{
			TSharedRef<FMassEntityManager::FEntityCreationContext> CreationContext =
				EntityManager->BatchCreateReservedEntities(Variant->Archetype, Variant->SharedFragmentValues, ReservedBatch);

			if (!Variant->InitialFragmentValues.IsEmpty())
			{
				const FMassArchetypeEntityCollection Collection(Variant->Archetype, ReservedBatch, FMassArchetypeEntityCollection::NoDuplicates);
				EntityManager->BatchSetEntityFragmentValues(Collection, Variant->InitialFragmentValues);
			}
		}

		for (const int32 LaunchIndex : ValidLaunchIndices)
		{
			const FStagedLaunch& Launch = LaunchesToCommit[LaunchIndex];
			const float Speed = (Launch.SpeedOverride > 0.0f) ? Launch.SpeedOverride : Variant->DefaultInitialSpeed;

			FProjectileKinematicsFragment& Kinematics = EntityManager->GetFragmentDataChecked<FProjectileKinematicsFragment>(Launch.Entity);
			Kinematics.Location = Launch.Origin;
			Kinematics.PreviousLocation = Launch.Origin;
			Kinematics.Velocity = FVector3f(Launch.Direction * Speed);

			FProjectileLifecycleFragment& Lifecycle = EntityManager->GetFragmentDataChecked<FProjectileLifecycleFragment>(Launch.Entity);
			Lifecycle.Age = 0.0f;
			Lifecycle.DistanceTraveled = 0.0f;
			Lifecycle.InitialSpeed = Speed;
			Lifecycle.ContextHandle = Launch.ContextHandle;

			if (FProjectileRicochetStateFragment* RicochetState = EntityManager->GetFragmentDataPtr<FProjectileRicochetStateFragment>(Launch.Entity))
			{
				RicochetState->Seed = Launch.SpreadSeed;
				RicochetState->AttemptCount = 0;
			}

			if (FProjectileGuidanceStateFragment* GuidanceState = EntityManager->GetFragmentDataPtr<FProjectileGuidanceStateFragment>(Launch.Entity))
			{
				GuidanceState->Mode = Launch.GuidanceMode;
				GuidanceState->bAwaitingChannelSnapshot = Launch.GuidanceMode == EProjectileGuidanceMode::SharedChannel && IsClientWorld();
				GuidanceState->ChannelId = Launch.GuidanceChannelId;
				GuidanceState->TargetLocation = Launch.GuidanceTargetLocation;
				GuidanceState->PrevTargetLocation = Launch.GuidanceTargetLocation;
				GuidanceState->bHasValidTargetLocation = (Launch.GuidanceMode == EProjectileGuidanceMode::WorldLocation);
				GuidanceState->bHasPrevTargetLocation = false;

				if (FProjectileGuidanceTargetRefFragment* TargetRef = EntityManager->GetFragmentDataPtr<FProjectileGuidanceTargetRefFragment>(Launch.Entity))
				{
					TargetRef->TargetComponent = Launch.GuidanceTargetComponent;
					TargetRef->TargetSocketName = Launch.GuidanceTargetSocket;

					if (Launch.GuidanceMode == EProjectileGuidanceMode::TargetComponent)
					{
						if (const USceneComponent* Comp = Launch.GuidanceTargetComponent.Get())
						{
							const FVector CompLoc = (Launch.GuidanceTargetSocket != NAME_None)
								? Comp->GetSocketLocation(Launch.GuidanceTargetSocket)
								: Comp->GetComponentLocation();
							GuidanceState->TargetLocation = CompLoc;
							GuidanceState->PrevTargetLocation = CompLoc;
							GuidanceState->bHasValidTargetLocation = true;
							GuidanceState->bHasPrevTargetLocation = true;
						}
					}
				}
			}
			if (FProjectileNetFragment* NetFrag = EntityManager->GetFragmentDataPtr<FProjectileNetFragment>(Launch.Entity))
			{
				NetFrag->NetworkId = Launch.NetworkId;
				NetFrag->PredictionId = Launch.PredictionId;
				NetFrag->InitialRewindMs = Launch.InitialRewindMs;
				NetFrag->CurrentRewindMs = Launch.InitialRewindMs;
				NetFrag->CatchUpRemaining = Launch.CatchUpRemaining;
				NetFrag->OwnerPlayerIndex = Launch.OwnerPlayerIndex;
				NetFrag->VisualOffset = Launch.InitialVisualOffset;
			NetFrag->PreviousVisualOffset = Launch.InitialVisualOffset;
				NetFrag->VisualBlendRemaining = Launch.InitialVisualBlendDuration;
				NetFrag->VisualBlendDuration = Launch.VisualBlendDuration;
				NetFrag->SpawnClientTime = Launch.SpawnClientTime;
				NetFrag->bPredictionConfirmed = Launch.bPredictionConfirmed;
				NetFrag->bPendingRemoteMuzzleBlend = Launch.bPendingRemoteMuzzleBlend;
			}
		}
	}

	SET_DWORD_STAT(STAT_MassProjectile_ActiveContexts, static_cast<int32>(ContextPool.GetActiveCount()));
	LastGameThreadProcessorsMs += (FPlatformTime::Seconds() - StartTime) * 1000.0;
}

const UProjectileWorldSubsystem::FCachedTemplateVariant* UProjectileWorldSubsystem::GetOrCreateTemplateVariant(
	UMassEntityConfigAsset* ConfigAsset,
	EProjectileSpawnRole Role,
	bool bNetworked)
{
	if (!ConfigAsset || !EntityManager)
	{
		return nullptr;
	}

	UWorld* World = GetWorld();
	if (!World)
	{
		return nullptr;
	}

	FTemplateVariantKey Key;
	Key.ConfigKey = TObjectKey<UMassEntityConfigAsset>(ConfigAsset);
	Key.Role = Role;
	Key.bNetworked = bNetworked;

	if (const FCachedTemplateVariant* Existing = CachedTemplateVariants.Find(Key))
	{
		return Existing;
	}

	const FMassEntityTemplate& BaseTemplate = ConfigAsset->GetOrCreateEntityTemplate(*World);
	if (!BaseTemplate.IsValid())
	{
		UE_LOG(LogMassProjectile, Error, TEXT("Failed to build base Mass template for config asset '%s'."), *GetNameSafe(ConfigAsset));
		return nullptr;
	}

	FMassEntityTemplateData VariantData(BaseTemplate);
	switch (Role)
	{
	case EProjectileSpawnRole::Authoritative:
		VariantData.AddTag<FProjectileAuthoritativeTag>();
		break;
	case EProjectileSpawnRole::Cosmetic:
		VariantData.AddTag<FProjectileCosmeticTag>();
		break;
	case EProjectileSpawnRole::Predicted:
		VariantData.AddTag<FProjectileCosmeticTag>();
		VariantData.AddTag<FProjectilePredictedTag>();
		break;
	}

	FProjectileNetConfigSharedFragment NetConfig;
	if (const UProjectileCoreTrait* CoreTrait = Cast<UProjectileCoreTrait>(ConfigAsset->FindTrait(UProjectileCoreTrait::StaticClass())))
	{
		NetConfig = CoreTrait->NetConfig;
	}

	if (bNetworked)
	{
		const FConstSharedStruct NetConfigShared = EntityManager->GetOrCreateConstSharedFragment(NetConfig);
		VariantData.AddConstSharedFragment(NetConfigShared);
		VariantData.AddFragment<FProjectileNetFragment>();
	}

	VariantData.Sort();

	const FMassArchetypeHandle VariantArchetype = EntityManager->CreateArchetype(
		VariantData.GetCompositionDescriptor(),
		VariantData.GetArchetypeCreationParams());

	if (!VariantArchetype.IsValid())
	{
		UE_LOG(LogMassProjectile, Error, TEXT("Failed to create variant archetype for config asset '%s'."), *GetNameSafe(ConfigAsset));
		return nullptr;
	}

	FCachedTemplateVariant& NewVariant = CachedTemplateVariants.Add(Key);
	NewVariant.Archetype = VariantArchetype;
	NewVariant.SharedFragmentValues = VariantData.GetSharedFragmentValues();
	NewVariant.InitialFragmentValues = VariantData.GetInitialFragmentValues();
	NewVariant.DefaultInitialSpeed = 3000.0f;
	NewVariant.NetConfig = NetConfig;
	NewVariant.bHasFXRouting = false;

	for (const FConstSharedStruct& SharedStruct : NewVariant.SharedFragmentValues.GetConstSharedFragments())
	{
		if (SharedStruct.GetScriptStruct() == FProjectileCoreConfigSharedFragment::StaticStruct())
		{
			NewVariant.DefaultInitialSpeed = SharedStruct.Get<const FProjectileCoreConfigSharedFragment>().InitialSpeed;
		}
		else if (SharedStruct.GetScriptStruct() == FProjectileFXRoutingSharedFragment::StaticStruct())
		{
			NewVariant.FXRouting = SharedStruct.Get<const FProjectileFXRoutingSharedFragment>();
			NewVariant.bHasFXRouting = true;
		}
	}

	if (bNetworked)
	{
		FCachedNetFXConfig& CachedFX = ConfigNetFXCache.FindOrAdd(Key.ConfigKey);
		CachedFX.FXRouting = NewVariant.FXRouting;
		CachedFX.CueDedupeDistanceCm = NetConfig.CueDedupeDistanceCm;
		CachedFX.bHasFXRouting = NewVariant.bHasFXRouting;
		GuidanceReplicationHz = NetConfig.GuidanceChannelReplicationHz;
	}

	NewVariant.bValid = true;
	return &NewVariant;
}

ENetMode UProjectileWorldSubsystem::GetEffectiveNetMode() const
{
	if (bUseNetModeOverrideForTests)
	{
		return NetModeOverrideForTests;
	}

	const UWorld* World = GetWorld();
	return World ? World->GetNetMode() : NM_Standalone;
}

void UProjectileWorldSubsystem::SetNetModeOverrideForTests(ENetMode InNetMode)
{
	check(IsInGameThread());
	NetModeOverrideForTests = InNetMode;
	bUseNetModeOverrideForTests = true;
}

void UProjectileWorldSubsystem::ClearNetModeOverrideForTests()
{
	check(IsInGameThread());
	bUseNetModeOverrideForTests = false;
	NetModeOverrideForTests = NM_Standalone;
}

FProjectileHandle UProjectileWorldSubsystem::LaunchInternal(
	const FProjectileLaunchRequest& Request,
	EProjectileSpawnRole Role,
	bool bNetworked,
	uint32 NetworkId,
	uint32 PredictionId,
	float CatchUpRemaining,
	float InitialRewindMs,
	uint8 OwnerPlayerIndex,
	float VisualBlendDuration,
	bool bPendingRemoteMuzzleBlend,
	bool bPredictionConfirmed,
	uint32 SpreadSeed,
	const FCachedTemplateVariant** OutVariant)
{
	if (!EntityManager)
	{
		UE_LOG(LogMassProjectile, Warning, TEXT("Launch failed: EntityManager is null."));
		return FProjectileHandle{};
	}

	if (!Request.Config)
	{
		UE_LOG(LogMassProjectile, Warning, TEXT("Launch failed: Request.Config is null."));
		return FProjectileHandle{};
	}

	FVector NormalizedDirection = Request.Direction;
	if (NormalizedDirection.ContainsNaN() || !NormalizedDirection.Normalize())
	{
		UE_LOG(LogMassProjectile, Warning, TEXT("Launch failed: Request.Direction is invalid or nearly zero."));
		return FProjectileHandle{};
	}

	const FCachedTemplateVariant* Variant = nullptr;
	if (bNetworked || OutVariant != nullptr)
	{
		Variant = GetOrCreateTemplateVariant(Request.Config, Role, bNetworked);
		if (OutVariant)
		{
			*OutVariant = Variant;
		}
		if (!Variant || !Variant->bValid)
		{
			return FProjectileHandle{};
		}
	}

	const FObjectKey InstigatorKey(Request.Instigator.Get());
	TArray<TWeakObjectPtr<AActor>> IgnoredActors = Request.ActorsToIgnore;
	FInstancedStruct PayloadCopy = Request.CustomPayload;

	const uint32 ContextHandle = ContextPool.Allocate(
		Request.Instigator,
		InstigatorKey,
		Request.SourceObject,
		MoveTemp(IgnoredActors),
		MoveTemp(PayloadCopy),
		Request.GroupTag,
		Request.Launcher,
		Request.NetworkSourceObject);

	if (ContextHandle == FProjectileContextPool::InvalidHandle)
	{
		return FProjectileHandle{};
	}

	const FMassEntityHandle ReservedEntity = EntityManager->ReserveEntity();
	if (!ReservedEntity.IsSet())
	{
		ContextPool.Release(ContextHandle);
		UE_LOG(LogMassProjectile, Error, TEXT("Launch failed: ReserveEntity returned invalid handle."));
		return FProjectileHandle{};
	}

	if (Request.GroupTag.IsValid())
	{
		GroupIndex.FindOrAdd(TPair<FObjectKey, FGameplayTag>(InstigatorKey, Request.GroupTag)).Add(ReservedEntity);
	}

	const UWorld* World = GetWorld();
	const double WorldTime = World ? World->GetTimeSeconds() : 0.0;

	FStagedLaunch& Staged = StagedLaunches.AddDefaulted_GetRef();
	Staged.Entity = ReservedEntity;
	Staged.ContextHandle = ContextHandle;
	Staged.ConfigKey = TObjectKey<UMassEntityConfigAsset>(Request.Config);
	Staged.ConfigAsset = Request.Config;
	Staged.Origin = Request.Origin;
	Staged.Direction = NormalizedDirection;
	Staged.SpeedOverride = Request.SpeedOverride;
	Staged.Role = Role;
	Staged.bNetworked = bNetworked;
	Staged.NetworkId = NetworkId;
	Staged.PredictionId = PredictionId;
	Staged.CatchUpRemaining = CatchUpRemaining;
	Staged.InitialRewindMs = InitialRewindMs;
	Staged.OwnerPlayerIndex = OwnerPlayerIndex;
	Staged.SpawnClientTime = static_cast<float>(WorldTime);
	Staged.VisualBlendDuration = VisualBlendDuration;
	Staged.bPendingRemoteMuzzleBlend = bPendingRemoteMuzzleBlend;
	Staged.bPredictionConfirmed = bPredictionConfirmed;
	Staged.GuidanceMode = Request.InitialGuidanceMode;
	Staged.GuidanceTargetComponent = Request.GuidanceTargetComponent;
	Staged.GuidanceTargetSocket = Request.GuidanceTargetSocket;
	Staged.GuidanceTargetLocation = Request.GuidanceTargetLocation;
	Staged.GuidanceChannelId = Request.GuidanceChannelId;
	Staged.SpreadSeed = SpreadSeed;

	if (NetworkId != 0)
	{
		NetworkIdToEntity.Add(NetworkId, ReservedEntity);
		NetworkIdToConfigKey.Add(NetworkId, Staged.ConfigKey);
		NetworkIdToConfigTimestamp.Add(NetworkId, WorldTime);
	}
	if (PredictionId != 0)
	{
		PredictionIdToEntity.Add(PredictionId, ReservedEntity);
	}

	SET_DWORD_STAT(STAT_MassProjectile_ActiveContexts, static_cast<int32>(ContextPool.GetActiveCount()));

	FProjectileHandle OutHandle;
	OutHandle.Entity = ReservedEntity;
	OutHandle.NetworkId = NetworkId;
	OutHandle.PredictionId = PredictionId;
	return OutHandle;
}

bool UProjectileWorldSubsystem::CanLaunchPredictedProjectile(UMassEntityConfigAsset* Config, AActor* Instigator) const
{
	const auto* Registry{ UProjectileNetConfigRegistry::GetDefaultRegistry() };
	if (!Config || !Registry || Registry->FindConfigIndex(Config) == UProjectileNetConfigRegistry::InvalidConfigIndex)
	{
		return false;
	}
	if (!IsClientWorld()) return true;
	const auto* Component{ FindLocalNetComponent(Instigator) };
	return Component && Component->GetOwnerPlayerIndex() && GetLocalOwnerPlayerIndex() == Component->GetOwnerPlayerIndex();
}

FProjectileHandle UProjectileWorldSubsystem::LaunchProjectileBatchTransactional(
	const FProjectileLaunchRequest& Request, uint8 Count, float SpreadDeg, UProjectileNetComponent* CommandOwner,
	uint32 FirstPredictionId, float CatchUp, float RewindMs, const FProjectileNetLaunch* Remote)
{
	check(IsInGameThread());
	const bool bPredict{ !Remote && IsClientWorld() };
	const bool bNetworked{ Remote || bPredict || CommandOwner || IsNetworkedWorld() };
	if (!EntityManager || !Request.Config || !Count || Count > FProjectileLaunchToken::MaxSupportedPelletsPerShot
		|| !FMath::IsFinite(SpreadDeg) || SpreadDeg < 0.f || SpreadDeg > 90.f
		|| Request.Origin.ContainsNaN() || Request.Direction.ContainsNaN() || Request.Direction.IsNearlyZero()
		|| (CommandOwner && (!IsAuthoritativeWorld() || !FProjectileLaunchToken::IsValidBlock(FirstPredictionId, Count)))
		|| (bPredict && (!Request.Token.IsValid() || Request.Token.PelletCount != Count
			|| !CanLaunchPredictedProjectile(Request.Config, Request.Instigator.Get()))))
	{
		return {};
	}
	const auto* Registry{ bNetworked ? UProjectileNetConfigRegistry::GetDefaultRegistry() : nullptr };
	const uint16 ConfigIndex{ Registry ? Registry->FindConfigIndex(Request.Config) : UProjectileNetConfigRegistry::InvalidConfigIndex };
	if (bNetworked && ConfigIndex == UProjectileNetConfigRegistry::InvalidConfigIndex) return {};
	const auto Role{ Remote ? EProjectileSpawnRole::Cosmetic :
		(bPredict ? EProjectileSpawnRole::Predicted : EProjectileSpawnRole::Authoritative) };
	const auto* Variant{ GetOrCreateTemplateVariant(Request.Config, Role, bNetworked) };
	if (!Variant || !Variant->bValid) return {};

	const uint32 NetBase{ Remote ? Remote->NetworkId : (bNetworked && !bPredict ? AllocateNetworkIdBlock(Count) : 0u) };
	const uint32 PredBase{ bPredict ? AllocatePredictionIdBlock(Count) : FirstPredictionId };
	if (Remote && !FProjectileLaunchToken::IsValidBlock(NetBase, Count)) return {};
	for (uint32 I{}; I < Count; ++I)
	{
		if ((NetBase && NetworkIdToEntity.Contains(NetBase + I))
			|| (bPredict && (PredictionIdToEntity.Contains(PredBase + I) || PendingPredictions.Contains(PredBase + I)))) return {};
	}

	const uint8 OwnerIndex{ Remote ? Remote->OwnerPlayerIndex : CommandOwner ? CommandOwner->GetOwnerPlayerIndex() :
		(bPredict ? GetLocalOwnerPlayerIndex() : uint8{}) };
	const float Blend{ Remote ? Variant->NetConfig.RemoteCatchUpBlendTime : 0.f };
	const int32 Start{ StagedLaunches.Num() };
	FProjectileLaunchRequest Pellet{ Request };
	if (!Pellet.SpreadSeed && !Remote) Pellet.SpreadSeed = AllocateSpreadSeed();
	const uint16 SpreadQ{ static_cast<uint16>(FMath::RoundToInt(SpreadDeg * 100.f)) };
	const FVector Base{ Request.Direction.GetSafeNormal() };
	FProjectileHandle First;
	for (uint32 I{}; I < Count; ++I)
	{
		Pellet.Direction = UProjectileLauncherComponent::ApplyDeterministicSpread(Base, SpreadQ * .01f, Pellet.SpreadSeed, I);
		FProjectileHandle Handle;
#if WITH_DEV_AUTOMATION_TESTS
		if (FailBatchAtPellet != static_cast<int32>(I))
#endif
		{
			Handle = LaunchInternal(Pellet, Role, bNetworked, NetBase ? NetBase + I : 0, PredBase ? PredBase + I : 0,
				CatchUp, RewindMs, OwnerIndex, Blend, Blend > 0 && CatchUp > 0, !bPredict, Pellet.SpreadSeed);
		}
		if (!Handle.IsValid())
		{
			while (StagedLaunches.Num() > Start)
			{
				const auto Staged{ StagedLaunches.Pop(EAllowShrinking::No) };
				UnregisterNetEntity(Staged.Entity, Staged.NetworkId, Staged.PredictionId);
				NetworkIdToConfigKey.Remove(Staged.NetworkId);
				NetworkIdToConfigTimestamp.Remove(Staged.NetworkId);
				if (Request.GroupTag.IsValid())
				{
					RemoveEntityFromGroupIndex(FObjectKey(Request.Instigator.Get()), Request.GroupTag, Staged.Entity);
				}
				ReleaseContext(Staged.ContextHandle);
				EntityManager->ReleaseReservedEntity(Staged.Entity);
			}
			return {};
		}
		if (!I) First = Handle;
	}

	// Publish mappings and network traffic only once the entire batch is reserved.
	const double Now{ GetWorld()->GetTimeSeconds() };
	for (uint32 I{}; I < Count; ++I)
	{
		if (Remote) ReplayEarlyTerminal(NetBase + I);
		if (CommandOwner) CommandOwners.Add(NetBase + I, CommandOwner);
		if (bPredict)
		{
			auto& Pred{ PendingPredictions.Add(PredBase + I) };
			Pred.Entity = StagedLaunches[Start + I].Entity;
			Pred.PredictionId = PredBase + I;
			Pred.PredictedOrigin = Request.Origin;
			Pred.SpawnWorldTime = Now;
			Pred.PredictionTimeout = Variant->NetConfig.PredictionTimeout;
			Pred.CorrectionThresholdCm = Variant->NetConfig.CorrectionThresholdCm;
			Pred.CorrectionBlendTime = Variant->NetConfig.CorrectionBlendTime;
			Pred.ConfigKey = TObjectKey<UMassEntityConfigAsset>(Request.Config);
		}
	}
	if (!bNetworked || Remote) return First;
	FProjectileNetLaunch Wire;
	Wire.NetworkId = NetBase;
	Wire.PredictionId = PredBase;
	Wire.OwnerPlayerIndex = OwnerIndex;
	Wire.ConfigIndex = ConfigIndex;
	Wire.Direction = Base;
	Wire.Origin = Request.Origin;
	Wire.SpreadSeed = Pellet.SpreadSeed;
	Wire.FireServerTime = GetNetClock().GetServerTimeSeconds(GetWorld()) - CatchUp;
	Wire.SpeedOverrideQ = FProjectileNetLaunch::QuantizeSpeedOverride(Request.SpeedOverride);
	Wire.GroupTag = Request.GroupTag;
	Wire.GuidanceChannelId = Request.GuidanceChannelId;
	if (bPredict)
	{
		PendingPredictionBlocks.Add(PredBase, FPendingBlock{ Count, Now, Variant->NetConfig.PredictionTimeout });
		Wire.Token = Request.Token;
		FindLocalNetComponent(Request.Instigator.Get())->QueuePredictedLaunch(Wire);
	}
	else
	{
		GetOrSpawnNetManager();
		Wire.PelletCount = Count;
		Wire.PelletSpreadHalfAngleQ = SpreadQ;
		QueueMulticastLaunch(Wire);
	}
	return First;
}

FProjectileHandle UProjectileWorldSubsystem::LaunchPredictedProjectile(const FProjectileLaunchRequest& Request)
{
	return LaunchPredictedProjectileWithNetComp(Request, nullptr);
}

FProjectileHandle UProjectileWorldSubsystem::LaunchPredictedProjectileWithNetComp(
	const FProjectileLaunchRequest& Request,
	UProjectileNetComponent* ExplicitNetComp)
{
	check(IsInGameThread());

	if (IsAuthoritativeWorld())
	{
		return LaunchProjectile(Request);
	}

	const uint32 PredictionId = AllocatePredictionId();
	const uint32 EffectiveSpreadSeed{(Request.SpreadSeed != 0) ? Request.SpreadSeed : AllocateSpreadSeed()};
	const FCachedTemplateVariant* Variant = nullptr;
	const FProjectileHandle Handle = LaunchInternal(
		Request,
		EProjectileSpawnRole::Predicted,
		true,
		0,
		PredictionId,
		0.0f,
		0.0f,
		GetLocalOwnerPlayerIndex(),
		0.0f,
		false,
		false,
		EffectiveSpreadSeed,
		&Variant);

	if (!Handle.IsValid() || !Variant)
	{
		return FProjectileHandle{};
	}

	const UWorld* World = GetWorld();
	const double WorldTime = World ? World->GetTimeSeconds() : 0.0;

	FPendingPredictionRecord& PredRec = PendingPredictions.Add(PredictionId);
	PredRec.PredictionId = PredictionId;
	PredRec.Entity = Handle.Entity;
	PredRec.PredictedOrigin = Request.Origin;
	PredRec.SpawnWorldTime = WorldTime;
	PredRec.PredictionTimeout = Variant->NetConfig.PredictionTimeout;
	PredRec.CorrectionThresholdCm = Variant->NetConfig.CorrectionThresholdCm;
	PredRec.CorrectionBlendTime = Variant->NetConfig.CorrectionBlendTime;
	PredRec.ConfigKey = TObjectKey<UMassEntityConfigAsset>(Request.Config);

	UProjectileNetComponent* NetComp = ExplicitNetComp ? ExplicitNetComp : FindLocalNetComponent(Request.Instigator.Get());
	const UProjectileNetConfigRegistry* Registry = UProjectileNetConfigRegistry::GetDefaultRegistry();
	const uint16 ConfigIndex = Registry ? Registry->FindConfigIndex(Request.Config) : UProjectileNetConfigRegistry::InvalidConfigIndex;

	if (NetComp && ConfigIndex != UProjectileNetConfigRegistry::InvalidConfigIndex)
	{
		FVector NormalizedDir = Request.Direction;
		NormalizedDir.Normalize();

		FProjectileNetLaunch NetLaunch;
		NetLaunch.PredictionId = PredictionId;
		NetLaunch.NetworkId = 0;
		NetLaunch.ConfigIndex = ConfigIndex;
		NetLaunch.Origin = Request.Origin;
		NetLaunch.Direction = NormalizedDir;
		NetLaunch.FireServerTime = GetNetClock().GetServerTimeSeconds(World);
		NetLaunch.SpreadSeed = EffectiveSpreadSeed;
		NetLaunch.SpeedOverrideQ = FProjectileNetLaunch::QuantizeSpeedOverride(Request.SpeedOverride);
		NetLaunch.OwnerPlayerIndex = (NetComp->GetOwnerPlayerIndex() != 0) ? NetComp->GetOwnerPlayerIndex() : GetLocalOwnerPlayerIndex();
		NetLaunch.GroupTag = Request.GroupTag;
		NetLaunch.GuidanceChannelId = Request.GuidanceChannelId;
		NetComp->QueuePredictedLaunch(NetLaunch);
	}
	else if (!NetComp)
	{
		UE_LOG(LogMassProjectile, Verbose, TEXT("LaunchPredictedProjectile spawned local prediction %u with no registered UProjectileNetComponent."), PredictionId);
	}
	else
	{
		UE_LOG(LogMassProjectile, Warning, TEXT("LaunchPredictedProjectile: Config '%s' is missing from UProjectileNetConfigRegistry."), *GetNameSafe(Request.Config));
	}

	return Handle;
}

FProjectileHandle UProjectileWorldSubsystem::LaunchAuthoritativeNetworkedProjectile(
	const FProjectileLaunchRequest& Request,
	uint32 NetworkId,
	uint32 PredictionId,
	float CatchUpRemaining,
	float InitialRewindMs,
	uint8 OwnerPlayerIndex,
	UProjectileNetComponent* CommandOwner)
{
	check(IsInGameThread());
	if (!IsAuthoritativeWorld())
	{
		return FProjectileHandle{};
	}

	const FProjectileHandle Handle{LaunchInternal(
		Request,
		EProjectileSpawnRole::Authoritative,
		true,
		NetworkId,
		PredictionId,
		CatchUpRemaining,
		InitialRewindMs,
		OwnerPlayerIndex,
		0.0f,
		false,
		true,
		Request.SpreadSeed)};
	if (Handle.IsValid() && CommandOwner)
	{
		CommandOwners.Add(NetworkId, CommandOwner);
	}
	return Handle;
}

bool UProjectileWorldSubsystem::OwnsNetworkProjectile(uint32 NetworkId, const UProjectileNetComponent& Component) const
{
	const TWeakObjectPtr<UProjectileNetComponent>* Owner{CommandOwners.Find(NetworkId)};
	return Owner && Owner->Get() == &Component;
}

FProjectileHandle UProjectileWorldSubsystem::LaunchRemoteCosmeticProjectile(const FProjectileNetLaunch& NetLaunch)
{
	check(IsInGameThread());
	if (NetLaunch.NetworkId == 0)
	{
		return FProjectileHandle{};
	}

	if (const FMassEntityHandle Existing = FindEntityByNetworkId(NetLaunch.NetworkId); Existing.IsSet())
	{
		return GetHandleByNetworkIdUInt(NetLaunch.NetworkId);
	}

	const UProjectileNetConfigRegistry* Registry = UProjectileNetConfigRegistry::GetDefaultRegistry();
	UMassEntityConfigAsset* Config = Registry ? Registry->ResolveConfig(NetLaunch.ConfigIndex) : nullptr;
	if (!Config)
	{
		UE_LOG(LogMassProjectile, Warning, TEXT("LaunchRemoteCosmeticProjectile failed: invalid ConfigIndex %u."), NetLaunch.ConfigIndex);
		return FProjectileHandle{};
	}

	FProjectileNetConfigSharedFragment NetConfig;
	if (const UProjectileCoreTrait* CoreTrait = Cast<UProjectileCoreTrait>(Config->FindTrait(UProjectileCoreTrait::StaticClass())))
	{
		NetConfig = CoreTrait->NetConfig;
	}

	const UWorld* World = GetWorld();
	const double ServerNow = GetNetClock().GetServerTimeSeconds(World);
	const float RawAge = FMath::Max(0.0f, static_cast<float>(ServerNow - NetLaunch.FireServerTime));
	const float CatchUpSeconds = FMath::Clamp(RawAge, 0.0f, NetConfig.MaxRemoteCatchUp);
	FProjectileLaunchRequest Req;
	Req.Config = Config;
	Req.Origin = FVector(NetLaunch.Origin);
	Req.Direction = FVector(NetLaunch.Direction);
	Req.SpeedOverride = FProjectileNetLaunch::DequantizeSpeedOverride(NetLaunch.SpeedOverrideQ);
	Req.GroupTag = NetLaunch.GroupTag;
	Req.GuidanceChannelId = NetLaunch.GuidanceChannelId;
	Req.InitialGuidanceMode = (NetLaunch.GuidanceChannelId != FProjectileGuidanceChannelTable::InvalidChannelId)
		? EProjectileGuidanceMode::SharedChannel
		: EProjectileGuidanceMode::None;
	Req.SpreadSeed = NetLaunch.SpreadSeed;

	return LaunchProjectileBatchTransactional(Req, NetLaunch.PelletCount, NetLaunch.PelletSpreadHalfAngleQ * .01f,
		nullptr, 0, CatchUpSeconds, 0.f, &NetLaunch);
}

FProjectileHandle UProjectileWorldSubsystem::GetHandleByNetworkId(int32 NetworkId) const
{
	return (NetworkId > 0) ? GetHandleByNetworkIdUInt(static_cast<uint32>(NetworkId)) : FProjectileHandle{};
}

FProjectileHandle UProjectileWorldSubsystem::GetHandleByNetworkIdUInt(uint32 NetworkId) const
{
	check(IsInGameThread());
	FProjectileHandle Handle;
	if (NetworkId == 0 || !EntityManager)
	{
		return Handle;
	}

	if (const FMassEntityHandle* Found = NetworkIdToEntity.Find(NetworkId))
	{
		if (EntityManager->IsEntityValid(*Found))
		{
			Handle.Entity = *Found;
			Handle.NetworkId = NetworkId;
			if (EntityManager->IsEntityActive(*Found))
			{
				if (const FProjectileNetFragment* NetFrag = EntityManager->GetFragmentDataPtr<FProjectileNetFragment>(*Found))
				{
					Handle.PredictionId = NetFrag->PredictionId;
				}
			}
		}
	}
	return Handle;
}

FProjectileHandle UProjectileWorldSubsystem::GetHandleByPredictionId(int32 PredictionId) const
{
	return (PredictionId > 0) ? GetHandleByPredictionIdUInt(static_cast<uint32>(PredictionId)) : FProjectileHandle{};
}

FProjectileHandle UProjectileWorldSubsystem::GetHandleByPredictionIdUInt(uint32 PredictionId) const
{
	check(IsInGameThread());
	FProjectileHandle Handle;
	if (PredictionId == 0 || !EntityManager)
	{
		return Handle;
	}

	const FMassEntityHandle Entity{FindEntityByPredictionId(PredictionId)};
	if (Entity.IsSet())
	{
		Handle.Entity = Entity;
		Handle.PredictionId = PredictionId;
		if (EntityManager->IsEntityActive(Entity))
		{
			Handle.NetworkId = EntityManager->GetFragmentDataChecked<FProjectileNetFragment>(Entity).NetworkId;
		}
	}
	return Handle;
}

FMassEntityHandle UProjectileWorldSubsystem::FindEntityByNetworkId(uint32 NetworkId) const
{
	if (NetworkId == 0 || !EntityManager)
	{
		return FMassEntityHandle{};
	}
	if (const FMassEntityHandle* Found = NetworkIdToEntity.Find(NetworkId))
	{
		if (EntityManager->IsEntityValid(*Found))
		{
			return *Found;
		}
	}
	return FMassEntityHandle{};
}

FMassEntityHandle UProjectileWorldSubsystem::FindEntityByPredictionId(uint32 PredictionId) const
{
	if (PredictionId == 0 || !EntityManager)
	{
		return FMassEntityHandle{};
	}
	FMassEntityHandle Result{};
	for (auto It{PredictionIdToEntity.CreateConstKeyIterator(PredictionId)}; It; ++It)
	{
		if (EntityManager->IsEntityValid(It.Value()))
		{
			if (Result.IsSet())
			{
				return {};
			}
			Result = It.Value();
		}
	}
	return Result;
}

namespace UE::MassProjectile::Private
{
	// INVARIANT: A block is never split across the reserved zero sentinel.
	[[nodiscard]] static uint32 AllocateBlock(uint32& Next, uint8 Count)
	{
		if (!Count || Count > FProjectileLaunchToken::MaxSupportedPelletsPerShot)
		{
			return 0;
		}
		if (!FProjectileLaunchToken::IsValidBlock(Next, Count))
		{
			Next = 1;
		}
		const uint32 First{ Next };
		Next += Count;
		if (!Next)
		{
			Next = 1;
		}
		return First;
	}
}

uint32 UProjectileWorldSubsystem::AllocateNetworkIdBlock(uint8 PelletCount)
{
	return UE::MassProjectile::Private::AllocateBlock(NextNetworkId, PelletCount);
}

uint32 UProjectileWorldSubsystem::AllocatePredictionIdBlock(uint8 PelletCount)
{
	return UE::MassProjectile::Private::AllocateBlock(NextPredictionId, PelletCount);
}

uint32 UProjectileWorldSubsystem::AllocateNetworkId()
{
	return AllocateNetworkIdBlock(1);
}

uint32 UProjectileWorldSubsystem::AllocatePredictionId()
{
	return AllocatePredictionIdBlock(1);
}

uint32 UProjectileWorldSubsystem::AllocateSpreadSeed()
{
	const uint32 Allocated{NextSpreadSeed++};
	if (NextSpreadSeed == 0)
	{
		NextSpreadSeed = 1;
	}
	return Allocated;
}

void UProjectileWorldSubsystem::SetNetClock(TSharedPtr<IProjectileNetClock> InClock)
{
	check(IsInGameThread());
	NetClock = MoveTemp(InClock);
}

const IProjectileNetClock& UProjectileWorldSubsystem::GetNetClock() const
{
	if (!NetClock.IsValid())
	{
		const_cast<UProjectileWorldSubsystem*>(this)->NetClock = MakeShared<FDefaultProjectileNetClock>();
	}
	return *NetClock;
}

void UProjectileWorldSubsystem::SetLaunchValidator(UObject* InValidator)
{
	check(IsInGameThread());
	if (InValidator && InValidator->Implements<UProjectileLaunchValidator>())
	{
		LaunchValidator = InValidator;
	}
	else
	{
		LaunchValidator.Reset();
	}
}

void UProjectileWorldSubsystem::RegisterNetManager(AProjectileNetManager* InManager)
{
	check(IsInGameThread());
	if (InManager)
	{
		RegisteredNetManager = InManager;
	}
}

void UProjectileWorldSubsystem::UnregisterNetManager(AProjectileNetManager* InManager)
{
	check(IsInGameThread());
	if (RegisteredNetManager.Get() == InManager)
	{
		RegisteredNetManager.Reset();
		bSpawnedNetManagerInternally = false;
	}
}

AProjectileNetManager* UProjectileWorldSubsystem::GetOrSpawnNetManager()
{
	check(IsInGameThread());
	if (RegisteredNetManager.IsValid())
	{
		return RegisteredNetManager.Get();
	}

	UWorld* World = GetWorld();
	if (!World || World->bIsTearingDown || !IsAuthoritativeWorld() || !IsNetworkedWorld())
	{
		return nullptr;
	}

	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AProjectileNetManager* Spawned = World->SpawnActor<AProjectileNetManager>(Params);
	if (Spawned)
	{
		RegisteredNetManager = Spawned;
		bSpawnedNetManagerInternally = true;
	}
	return Spawned;
}

uint8 UProjectileWorldSubsystem::RegisterNetComponent(UProjectileNetComponent* InNetComp)
{
	check(IsInGameThread());
	if (!InNetComp)
	{
		return 0;
	}

	RegisteredNetComponents.AddUnique(InNetComp);

	if (IsAuthoritativeWorld() && InNetComp->GetOwnerPlayerIndex() == 0)
	{
		uint8 Assigned = NextOwnerPlayerIndex++;
		if (Assigned == 0)
		{
			Assigned = NextOwnerPlayerIndex++;
		}
		InNetComp->SetOwnerPlayerIndex(Assigned);
		return Assigned;
	}

	return InNetComp->GetOwnerPlayerIndex();
}

void UProjectileWorldSubsystem::UnregisterNetComponent(UProjectileNetComponent* InNetComp)
{
	check(IsInGameThread());
	RegisteredNetComponents.RemoveAll([InNetComp](const TWeakObjectPtr<UProjectileNetComponent>& Entry)
	{
		return !Entry.IsValid() || Entry.Get() == InNetComp;
	});
}

uint8 UProjectileWorldSubsystem::GetLocalOwnerPlayerIndex() const
{
	if (bHasLocalOwnerPlayerIndexOverride)
	{
		return LocalOwnerPlayerIndexOverride;
	}
	if (const UProjectileNetComponent* LocalComp = FindLocalNetComponent())
	{
		return LocalComp->GetOwnerPlayerIndex();
	}
	return 0;
}

void UProjectileWorldSubsystem::SetLocalOwnerPlayerIndexForTests(uint8 InOwnerPlayerIndex)
{
	check(IsInGameThread());
	LocalOwnerPlayerIndexOverride = InOwnerPlayerIndex;
	bHasLocalOwnerPlayerIndexOverride = true;
}

void UProjectileWorldSubsystem::ClearLocalOwnerPlayerIndexOverrideForTests()
{
	check(IsInGameThread());
	LocalOwnerPlayerIndexOverride = 0;
	bHasLocalOwnerPlayerIndexOverride = false;
}

UProjectileNetComponent* UProjectileWorldSubsystem::FindLocalNetComponent(AActor* OwnerActor) const
{
	if (OwnerActor)
	{
		if (UProjectileNetComponent* Comp = OwnerActor->FindComponentByClass<UProjectileNetComponent>())
		{
			return Comp;
		}
		if (const APawn* Pawn = Cast<APawn>(OwnerActor))
		{
			if (const AActor* Controller = Pawn->GetController())
			{
				if (UProjectileNetComponent* Comp = Controller->FindComponentByClass<UProjectileNetComponent>())
				{
					return Comp;
				}
			}
		}
		if (const AActor* CompOwner = OwnerActor->GetOwner())
		{
			if (UProjectileNetComponent* Comp = CompOwner->FindComponentByClass<UProjectileNetComponent>())
			{
				return Comp;
			}
		}
	}

	for (const TWeakObjectPtr<UProjectileNetComponent>& WeakComp : RegisteredNetComponents)
	{
		if (UProjectileNetComponent* Comp = WeakComp.Get())
		{
			if (const APlayerController* PC = Cast<APlayerController>(Comp->GetOwner()))
			{
				if (PC->IsLocalController())
				{
					return Comp;
				}
			}
		}
	}

	for (const TWeakObjectPtr<UProjectileNetComponent>& WeakComp : RegisteredNetComponents)
	{
		if (UProjectileNetComponent* Comp = WeakComp.Get())
		{
			return Comp;
		}
	}

	return nullptr;
}

void UProjectileWorldSubsystem::BroadcastPredictionRejected(const FProjectileHandle& RejectedHandle)
{
	if (OnPredictionRejectedNative.IsBound())
	{
		OnPredictionRejectedNative.Broadcast(RejectedHandle);
	}
	if (OnPredictionRejected.IsBound())
	{
		OnPredictionRejected.Broadcast(RejectedHandle);
	}
}

void UProjectileWorldSubsystem::ApplyPredictionAck(const FProjectilePredictionAck& Ack)
{
	check(IsInGameThread());
	if (Ack.PredictionId == 0)
	{
		return;
	}

	FPendingBlock Block;
	const bool bBatch{ PendingPredictionBlocks.RemoveAndCopyValue(Ack.PredictionId, Block) };
	if (!bBatch)
	{
		if (!PendingPredictions.Contains(Ack.PredictionId)) return;
		for (const auto& Pair : PendingPredictionBlocks)
		{
			if (Ack.PredictionId - Pair.Key < Pair.Value.Count) return;
		}
		Block.Count = 1;
	}
	const bool bAccepted{ Ack.bAccepted && Ack.PelletCount == Block.Count
		&& FProjectileLaunchToken::IsValidBlock(Ack.NetworkId, Block.Count) };
	for (uint32 I{}; I < Block.Count; ++I)
	{
		FProjectilePredictionAck Pellet{ Ack };
		Pellet.PredictionId += I;
		Pellet.bAccepted = bAccepted;
		if (bAccepted)
		{
			Pellet.NetworkId += I;
			Pellet.ServerDirection = UProjectileLauncherComponent::ApplyDeterministicSpread(
				FVector(Ack.ServerDirection).GetSafeNormal(), Ack.ServerPelletSpreadHalfAngleQ * .01f, Ack.ServerSpreadSeed, I);
		}
		ApplyPelletAck(Pellet);
	}
}

void UProjectileWorldSubsystem::ApplyPelletAck(const FProjectilePredictionAck& Ack)
{
	if (TerminatedPredictions.Remove(Ack.PredictionId))
	{
		PendingPredictions.Remove(Ack.PredictionId);
		return;
	}
	FPendingPredictionRecord PredRec;
	const bool bHadPending = PendingPredictions.RemoveAndCopyValue(Ack.PredictionId, PredRec);
	const FMassEntityHandle Entity = FindEntityByPredictionId(Ack.PredictionId);

	if (!Ack.bAccepted)
	{
		FProjectileHandle RejectedHandle;
		RejectedHandle.Entity = bHadPending ? PredRec.Entity : Entity;
		RejectedHandle.PredictionId = Ack.PredictionId;

		if (Entity.IsSet() && EntityManager && EntityManager->IsEntityValid(Entity))
		{
			if (EntityManager->IsEntityReserved(Entity))
			{
				for (int32 i = StagedLaunches.Num() - 1; i >= 0; --i)
				{
					if (StagedLaunches[i].Entity == Entity)
					{
						if (const FProjectileContextSlot* Slot = ContextPool.Resolve(StagedLaunches[i].ContextHandle))
						{
							if (Slot->GroupTag.IsValid())
							{
								RemoveEntityFromGroupIndex(Slot->InstigatorKey, Slot->GroupTag, Entity);
							}
						}
						ReleaseContext(StagedLaunches[i].ContextHandle);
						StagedLaunches.RemoveAtSwap(i);
						break;
					}
				}
				EntityManager->ReleaseReservedEntity(Entity);
				PredictionIdToEntity.Remove(Ack.PredictionId);
			}
			else if (EntityManager->IsEntityActive(Entity))
			{
				EntityManager->GetFragmentDataChecked<FProjectileLifecycleFragment>(Entity).bSkipFlight = true;
				PendingDestroyEntities.Add(Entity);
			}
			else
			{
				PredictionIdToEntity.Remove(Ack.PredictionId);
			}
		}
		else
		{
			PredictionIdToEntity.Remove(Ack.PredictionId);
		}

		BroadcastPredictionRejected(RejectedHandle);
		return;
	}

	if (Ack.NetworkId == 0)
	{
		return;
	}

	const UWorld* World = GetWorld();
	const double WorldTime = World ? World->GetTimeSeconds() : 0.0;
	NetworkIdToPredictionId.Add(Ack.NetworkId, Ack.PredictionId);
	NetworkIdToPredictionTimestamp.Add(Ack.NetworkId, WorldTime);
	if (bHadPending && PredRec.ConfigKey != TObjectKey<UMassEntityConfigAsset>())
	{
		NetworkIdToConfigKey.Add(Ack.NetworkId, PredRec.ConfigKey);
		NetworkIdToConfigTimestamp.Add(Ack.NetworkId, WorldTime);
	}

	if (!Entity.IsSet() || !EntityManager || !EntityManager->IsEntityValid(Entity))
	{
		return;
	}

	NetworkIdToEntity.Add(Ack.NetworkId, Entity);

	const FVector ServerOrigin(Ack.ServerOrigin);
	const FVector PredictedOrigin = bHadPending ? PredRec.PredictedOrigin : ServerOrigin;
	const float BlendTime{ bHadPending ? PredRec.CorrectionBlendTime : .1f };
	const bool bTerminal{ ReplayEarlyTerminal(Ack.NetworkId) };
	if (EntityManager->IsEntityReserved(Entity))
	{
		for (FStagedLaunch& Staged : StagedLaunches)
		{
			if (Staged.Entity != Entity) continue;
			Staged.NetworkId = Ack.NetworkId;
			Staged.bPredictionConfirmed = true;
			if (bTerminal) return;
			Staged.InitialVisualOffset = FVector3f(PredictedOrigin - ServerOrigin);
			Staged.InitialVisualBlendDuration = BlendTime;
			Staged.VisualBlendDuration = BlendTime;
			Staged.Origin = ServerOrigin;
			Staged.Direction = FVector(Ack.ServerDirection).GetSafeNormal();
			Staged.SpeedOverride = FProjectileNetLaunch::DequantizeSpeedOverride(Ack.ServerSpeedOverrideQ);
			Staged.SpreadSeed = Ack.ServerSpreadSeed;
			return;
		}
	}
	else if (EntityManager->IsEntityActive(Entity))
	{
		if (auto* Net{ EntityManager->GetFragmentDataPtr<FProjectileNetFragment>(Entity) })
		{
			Net->NetworkId = Ack.NetworkId;
			Net->bPredictionConfirmed = true;
			if (!bTerminal) CorrectTrajectory(Entity, Ack, BlendTime);
		}
	}
}

void UProjectileWorldSubsystem::CorrectTrajectory(FMassEntityHandle Entity, const FProjectilePredictionAck& Ack, float BlendTime)
{
	auto& Life{ EntityManager->GetFragmentDataChecked<FProjectileLifecycleFragment>(Entity) };
	if (Life.bSkipFlight || Life.bTerminalSegment) return;
	auto* Bounce{ EntityManager->GetFragmentDataPtr<FProjectileRicochetStateFragment>(Entity) };
	const auto* Pen{ EntityManager->GetFragmentDataPtr<FProjectilePenetrationStateFragment>(Entity) };
	const auto* Attach{ EntityManager->GetFragmentDataPtr<FProjectileAttachmentFragment>(Entity) };
	const auto* Guidance{ EntityManager->GetFragmentDataPtr<FProjectileGuidanceStateFragment>(Entity) };
	if ((Bounce && Bounce->AttemptCount) || (Pen && Pen->PenetrationCount) || (Attach && Attach->AttachedComp.IsValid())
		|| (Guidance && Guidance->Mode != EProjectileGuidanceMode::None)) return;

	const auto* Core{ EntityManager->GetConstSharedFragmentDataPtr<FProjectileCoreConfigSharedFragment>(Entity) };
	if (!Core) return;
	if (Bounce) Bounce->Seed = Ack.ServerSpreadSeed;
	const auto* Ballistics{ EntityManager->GetConstSharedFragmentDataPtr<FProjectileBallisticsConfigSharedFragment>(Entity) };
	auto& Kin{ EntityManager->GetFragmentDataChecked<FProjectileKinematicsFragment>(Entity) };
	const FVector Previous{ Kin.Location };
	const float Speed{ Ack.ServerSpeedOverrideQ ? FProjectileNetLaunch::DequantizeSpeedOverride(Ack.ServerSpeedOverrideQ) : Core->InitialSpeed };
	const FVector V0{ FVector(Ack.ServerDirection).GetSafeNormal() * Speed };
	const FVector Gravity{ 0., 0., Ballistics ? GetCachedWorldGravityZ() * Ballistics->GravityScale : 0.f };
	const double Age{ Life.Age };
	const int32 Steps{ Gravity.IsZero() ? 1 : FMath::Clamp(FMath::CeilToInt(Life.Age * 60.f), 1, 32) };
	const double Dt{ Age / Steps };
	const bool bDrag{ Ballistics && Ballistics->DragCoefficient != 0.f };
	const bool bBudgetExceeded{ !Gravity.IsZero() && (Age > 1. || FMath::Abs(Gravity.Z) * Dt * Dt / 8. > 2.) };
	const bool bSweepFromCurrent{ bDrag || bBudgetExceeded };
	FCollisionQueryParams Query;
	if (const auto* Slot{ ContextPool.Resolve(Life.ContextHandle) })
	{
		if (Slot->Instigator.IsValid()) Query.AddIgnoredActor(Slot->Instigator.Get());
		for (const auto& Ignore : Slot->ActorsToIgnore) if (Ignore.IsValid()) Query.AddIgnoredActor(Ignore.Get());
	}
	FVector From{ bSweepFromCurrent ? Previous : FVector(Ack.ServerOrigin) };
	for (int32 I{ bSweepFromCurrent ? Steps : 1 }; I <= Steps; ++I)
	{
		const double T{ Dt * I };
		const FVector Target{ FVector(Ack.ServerOrigin) + V0 * T + Gravity * (.5 * T * T) };
		FHitResult Hit;
		const bool bBlocked{ Core->TraceRadius > UE_SMALL_NUMBER
			? GetWorld()->SweepSingleByChannel(Hit, From, Target, FQuat::Identity, Core->TraceChannel,
				FCollisionShape::MakeSphere(Core->TraceRadius), Query)
			: GetWorld()->LineTraceSingleByChannel(Hit, From, Target, Core->TraceChannel, Query) };
		if (bBlocked)
		{
			From = Hit.Location;
			break;
		}
		From = Target;
	}
	Life.InitialSpeed = Speed;
	Kin.Velocity = FVector3f(V0 + Gravity * Age);
	Kin.Location = Kin.PreviousLocation = From;
	auto& Net{ EntityManager->GetFragmentDataChecked<FProjectileNetFragment>(Entity) };
	Net.VisualOffset += FVector3f(Previous - From);
	Net.VisualBlendRemaining = Net.VisualBlendDuration = BlendTime;
}

bool UProjectileWorldSubsystem::ResolveTerminal(const FProjectileNetTerminalEvent& Term, FMassEntityHandle& OutEntity)
{
	OutEntity = FindEntityByNetworkId(Term.NetworkId);
	const double Now{ GetWorld()->GetTimeSeconds() };
	const bool bLocal{ Term.OwnerPlayerIndex && Term.OwnerPredictionId && Term.OwnerPlayerIndex == GetLocalOwnerPlayerIndex() };
	if (bLocal && !OutEntity.IsSet())
	{
		OutEntity = FindEntityByPredictionId(Term.OwnerPredictionId);
		NetworkIdToPredictionId.Add(Term.NetworkId, Term.OwnerPredictionId);
		NetworkIdToPredictionTimestamp.Add(Term.NetworkId, Now);
		if (const auto* Pending{ PendingPredictions.Find(Term.OwnerPredictionId) })
		{
			TerminatedPredictions.Add(Term.OwnerPredictionId);
			NetworkIdToConfigKey.Add(Term.NetworkId, Pending->ConfigKey);
			NetworkIdToConfigTimestamp.Add(Term.NetworkId, Now);
		}
		if (OutEntity.IsSet())
		{
			NetworkIdToEntity.Add(Term.NetworkId, OutEntity);
			if (EntityManager->IsEntityActive(OutEntity))
			{
				auto& Net{ EntityManager->GetFragmentDataChecked<FProjectileNetFragment>(OutEntity) };
				Net.NetworkId = Term.NetworkId;
				Net.bPredictionConfirmed = true;
			}
		}
	}
	if (OutEntity.IsSet() && EntityManager->IsEntityReserved(OutEntity))
	{
		for (auto& Staged : StagedLaunches)
		{
			if (Staged.Entity == OutEntity)
			{
				Staged.NetworkId = Term.NetworkId;
				Staged.bPredictionConfirmed = true;
				break;
			}
		}
	}
	else if (OutEntity.IsSet() || NetworkIdToConfigKey.Contains(Term.NetworkId) || bLocal) return true;

	constexpr int32 MaxEarlyTerminalBufferEntries{ 2048 };
	if (PendingEarlyTerminalEvents.Num() >= MaxEarlyTerminalBufferEntries)
	{
		uint32 Oldest{};
		double Time{ MAX_dbl };
		for (const auto& Pair : PendingEarlyTerminalEvents)
		{
			if (Pair.Value.Received < Time) { Time = Pair.Value.Received; Oldest = Pair.Key; }
		}
		PendingEarlyTerminalEvents.Remove(Oldest);
	}
	PendingEarlyTerminalEvents.Add(Term.NetworkId, FEarlyTerminal{ Term, Now });
	return false;
}

bool UProjectileWorldSubsystem::ReplayEarlyTerminal(uint32 NetworkId)
{
	FEarlyTerminal Early;
	if (!PendingEarlyTerminalEvents.RemoveAndCopyValue(NetworkId, Early) || GetWorld()->GetTimeSeconds() - Early.Received > 1.) return false;
	FProjectileCmd_TerminalCorrection Correction;
	Correction.Event = Early.Event;
	FProjectileCommand Cmd;
	Cmd.TargetHandle.NetworkId = NetworkId;
	Cmd.Payload = FInstancedStruct::Make(Correction);
	QueueCommand(Cmd);
	return true;
}

void UProjectileWorldSubsystem::RecordLocalCue(
	uint32 NetworkId,
	uint32 PredictionId,
	EProjectileImpactType EventType,
	const FVector& Location)
{
	check(IsInGameThread());
	if (NetworkId == 0 && PredictionId == 0)
	{
		return;
	}

	const UWorld* World = GetWorld();
	const double WorldTime = World ? World->GetTimeSeconds() : 0.0;

	FLocalCueRecord& Record = LocalCueHistory.AddDefaulted_GetRef();
	Record.NetworkId = NetworkId;
	Record.PredictionId = PredictionId;
	Record.EventType = EventType;
	Record.Location = Location;
	Record.RecordedWorldTime = WorldTime;
}

bool UProjectileWorldSubsystem::ShouldSuppressDuplicateCue(
	uint32 NetworkId,
	EProjectileImpactType EventType,
	const FVector& Location,
	float DedupeDistanceCm) const
{
	check(IsInGameThread());
	if (NetworkId == 0 && LocalCueHistory.IsEmpty())
	{
		return false;
	}

	uint32 PairedPredictionId = 0;
	if (const uint32* FoundPredId = NetworkIdToPredictionId.Find(NetworkId))
	{
		PairedPredictionId = *FoundPredId;
	}

	const double MaxDistSq = FMath::Square(static_cast<double>(FMath::Max(0.0f, DedupeDistanceCm)));
	for (const FLocalCueRecord& Record : LocalCueHistory)
	{
		const bool bMatchesNet = (NetworkId != 0 && Record.NetworkId == NetworkId);
		const bool bMatchesPred = (PairedPredictionId != 0 && Record.PredictionId == PairedPredictionId);
		if ((bMatchesNet || bMatchesPred) && FVector::DistSquared(Record.Location, Location) <= MaxDistSq)
		{
			return true;
		}
	}
	return false;
}

void UProjectileWorldSubsystem::UnregisterNetEntity(FMassEntityHandle Entity, uint32 NetworkId, uint32 PredictionId)
{
	check(IsInGameThread());
	if (NetworkId != 0)
	{
		if (const FMassEntityHandle* Mapped = NetworkIdToEntity.Find(NetworkId))
		{
			if (*Mapped == Entity)
			{
				NetworkIdToEntity.Remove(NetworkId);
				TWeakObjectPtr<UProjectileNetComponent> Owner;
				if (CommandOwners.RemoveAndCopyValue(NetworkId, Owner) && Owner.IsValid())
				{
					Owner->ForgetPrediction(PredictionId, NetworkId);
				}
			}
		}
	}

	if (PredictionId != 0)
	{
		PredictionIdToEntity.RemoveSingle(PredictionId, Entity);
	}
}

const UProjectileWorldSubsystem::FCachedNetFXConfig* UProjectileWorldSubsystem::FindCachedNetFXConfig(uint32 NetworkId) const
{
	if (const TObjectKey<UMassEntityConfigAsset>* Key = NetworkIdToConfigKey.Find(NetworkId))
	{
		return ConfigNetFXCache.Find(*Key);
	}
	return nullptr;
}

void UProjectileWorldSubsystem::QueueMulticastLaunch(const FProjectileNetLaunch& Launch)
{
	check(IsInGameThread());
	PendingMulticastLaunches.Add(Launch);
	// A new observer may have missed the last update for a stationary channel.
	if (FReplicatedGuidancePublishState* State{GuidanceReplicationState.Find(Launch.GuidanceChannelId)})
	{
		State->bDirty = true;
	}
}

void UProjectileWorldSubsystem::QueueMulticastTerminalEvent(const FProjectileNetTerminalEvent& Event)
{
	check(IsInGameThread());
	if (Event.NetworkId == 0)
	{
		return;
	}

	bool bDuplicate{false};
	PendingTerminalIds.Add(Event.NetworkId, &bDuplicate);
	if (!bDuplicate)
	{
		PendingMulticastTerminalEvents.Add(Event);
	}
}

void UProjectileWorldSubsystem::ApplyReplicatedGuidanceChannelUpdate(uint32 ChannelId, const FVector& NewLocation)
{
	check(IsInGameThread());
	GuidanceChannels.UpdateReplicated(ChannelId, NewLocation);
}

void UProjectileWorldSubsystem::FlushNetworkSend(FMassEntityManager& /*InEntityManager*/, float /*DeltaSeconds*/)
{
	check(IsInGameThread());

	const UWorld* World = GetWorld();
	const double WorldTime = World ? World->GetTimeSeconds() : 0.0;

	// Prune expired local cue history (> 5s) and late-reconciliation lookup tables (> 10s).
	constexpr double CueRetentionSeconds = 5.0;
	constexpr double IdCacheRetentionSeconds = 10.0;

	LocalCueHistory.RemoveAll([WorldTime, CueRetentionSeconds](const FLocalCueRecord& Record)
	{
		return (WorldTime - Record.RecordedWorldTime) > CueRetentionSeconds;
	});

	for (auto It = NetworkIdToPredictionTimestamp.CreateIterator(); It; ++It)
	{
		if ((WorldTime - It.Value()) > IdCacheRetentionSeconds && !NetworkIdToEntity.Contains(It.Key()))
		{
			NetworkIdToPredictionId.Remove(It.Key());
			It.RemoveCurrent();
		}
	}
	for (auto It = NetworkIdToConfigTimestamp.CreateIterator(); It; ++It)
	{
		if ((WorldTime - It.Value()) > IdCacheRetentionSeconds && !NetworkIdToEntity.Contains(It.Key()))
		{
			NetworkIdToConfigKey.Remove(It.Key());
			It.RemoveCurrent();
		}
	}

	if (IsClientWorld())
	{
		TArray<uint32> Replay;
		for (auto It{ PendingEarlyTerminalEvents.CreateIterator() }; It; ++It)
		{
			if (WorldTime - It.Value().Received > 1.) It.RemoveCurrent();
			else if (NetworkIdToEntity.Contains(It.Key())) Replay.Add(It.Key());
		}
		for (uint32 Id : Replay) ReplayEarlyTerminal(Id);
		TArray<uint32> Expired;
		for (const auto& Pair : PendingPredictionBlocks)
		{
			if (WorldTime - Pair.Value.Start >= Pair.Value.Timeout) Expired.Add(Pair.Key);
		}
		for (uint32 Id : Expired)
		{
			FProjectilePredictionAck Reject;
			Reject.PredictionId = Id;
			ApplyPredictionAck(Reject);
		}
		// Enforce PredictionTimeout on unconfirmed predictions.
		if (!PendingPredictions.IsEmpty())
		{
			TArray<uint32> TimedOutIds;
			for (const TPair<uint32, FPendingPredictionRecord>& Pair : PendingPredictions)
			{
				if ((WorldTime - Pair.Value.SpawnWorldTime) >= static_cast<double>(Pair.Value.PredictionTimeout))
				{
					TimedOutIds.Add(Pair.Key);
				}
			}

			for (const uint32 TimedOutPredictionId : TimedOutIds)
			{
				// A timeout has the same cleanup and notification contract as a rejected ack.
				if (PendingPredictions.Contains(TimedOutPredictionId))
				{
					FProjectilePredictionAck Rejection{};
					Rejection.PredictionId = TimedOutPredictionId;
					ApplyPredictionAck(Rejection);
				}
			}
		}

		// Flush batched client launches via owning UProjectileNetComponent(s).
		for (int32 i = RegisteredNetComponents.Num() - 1; i >= 0; --i)
		{
			if (UProjectileNetComponent* NetComp = RegisteredNetComponents[i].Get())
			{
				NetComp->FlushPendingClientLaunches();
			}
			else
			{
				RegisteredNetComponents.RemoveAtSwap(i);
			}
		}
		return;
	}

	if (IsAuthoritativeWorld() && IsNetworkedWorld())
	{
		// Flush server -> owner confirmation batches.
		for (int32 i = RegisteredNetComponents.Num() - 1; i >= 0; --i)
		{
			if (UProjectileNetComponent* NetComp = RegisteredNetComponents[i].Get())
			{
				NetComp->FlushPendingServerAcks();
			}
			else
			{
				RegisteredNetComponents.RemoveAtSwap(i);
			}
		}

		AProjectileNetManager* NetManager = nullptr;
		if (!PendingMulticastLaunches.IsEmpty() || !PendingMulticastTerminalEvents.IsEmpty() || !GuidanceReplicationState.IsEmpty())
		{
			NetManager = GetOrSpawnNetManager();
		}

		if (NetManager)
		{
			if (!PendingMulticastLaunches.IsEmpty())
			{
				TArray<FProjectileNetLaunch> Batch;
				Swap(Batch, PendingMulticastLaunches);
				NetManager->SendMulticastLaunches(Batch);
			}

			if (!PendingMulticastTerminalEvents.IsEmpty())
			{
				TArray<FProjectileNetTerminalEvent> Batch;
				Swap(Batch, PendingMulticastTerminalEvents);
				PendingTerminalIds.Reset();
				NetManager->SendMulticastTerminalEvents(Batch);
			}

			if (!GuidanceReplicationState.IsEmpty())
			{
				const double MinInterval = 1.0 / static_cast<double>(FMath::Max(0.1f, GuidanceReplicationHz));
				TArray<FProjectileNetGuidanceChannelUpdate> ChannelUpdates;
				for (TPair<uint32, FReplicatedGuidancePublishState>& Pair : GuidanceReplicationState)
				{
					FReplicatedGuidancePublishState& State = Pair.Value;
					if (State.bDirty && (WorldTime - State.LastSendWorldTime) >= MinInterval)
					{
						FProjectileNetGuidanceChannelUpdate& Update = ChannelUpdates.AddDefaulted_GetRef();
						Update.ChannelId = Pair.Key;
						Update.Location = State.PendingLocation;

						State.LastSentLocation = State.PendingLocation;
						State.LastSendWorldTime = WorldTime;
						State.bDirty = false;
					}
				}

				if (!ChannelUpdates.IsEmpty())
				{
					NetManager->SendMulticastGuidanceChannels(ChannelUpdates);
				}
			}
		}
		else
		{
			PendingMulticastLaunches.Reset();
			PendingMulticastTerminalEvents.Reset();
			PendingTerminalIds.Reset();
		}
	}
}

void UProjectileWorldSubsystem::RegisterLagCompComponent(UProjectileLagCompensatedComponent* InComp)
{
	check(IsInGameThread());
	if (!InComp)
	{
		return;
	}

	RegisteredLagCompComponents.AddUnique(InComp);
	SET_DWORD_STAT(STAT_MassProjectile_LagCompActors, RegisteredLagCompComponents.Num());
}

void UProjectileWorldSubsystem::UnregisterLagCompComponent(UProjectileLagCompensatedComponent* InComp)
{
	check(IsInGameThread());
	if (InComp && InComp->GetOwner())
	{
		LiveLagCompHistories.Remove(InComp->GetOwner()->GetUniqueID());
	}

	RegisteredLagCompComponents.RemoveAll([InComp](const TWeakObjectPtr<UProjectileLagCompensatedComponent>& Entry)
	{
		return !Entry.IsValid() || Entry.Get() == InComp;
	});

	SET_DWORD_STAT(STAT_MassProjectile_LagCompActors, RegisteredLagCompComponents.Num());
}

void UProjectileWorldSubsystem::RecordLagCompFrame()
{
	check(IsInGameThread());
	if (!IsAuthoritativeWorld())
	{
		return;
	}

	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	const double ServerTime = GetNetClock().GetServerTimeSeconds(World);
#if ENABLE_DRAW_DEBUG
	const bool bDrawLagComp = UE::MassProjectile::GetLagCompDrawMode() > 0;
#endif

	TSet<uint32> ActiveActorIds;
	ActiveActorIds.Reserve(RegisteredLagCompComponents.Num());
	TArray<FProjectileLagCompHitboxPose, TInlineAllocator<16>> FramePoses;

	for (int32 CompIdx = RegisteredLagCompComponents.Num() - 1; CompIdx >= 0; --CompIdx)
	{
		UProjectileLagCompensatedComponent* Comp = RegisteredLagCompComponents[CompIdx].Get();
		AActor* OwnerActor = Comp ? Comp->GetOwner() : nullptr;
		if (!IsValid(Comp) || !IsValid(OwnerActor) || OwnerActor->IsActorBeingDestroyed())
		{
			RegisteredLagCompComponents.RemoveAtSwap(CompIdx);
			continue;
		}

		const uint32 ActorId = OwnerActor->GetUniqueID();
		ActiveActorIds.Add(ActorId);

		USceneComponent* TargetComp = Comp->ResolveTargetComponent();
		UPrimitiveComponent* TargetPrim = Comp->ResolveTargetPrimitiveComponent();
		const FVector ActorOrigin = OwnerActor->GetActorLocation();
		const FVector MuzzleOrigin = (TargetComp && Comp->MuzzleSocketName != NAME_None)
			? TargetComp->GetSocketLocation(Comp->MuzzleSocketName)
			: ActorOrigin;

		FramePoses.Reset(Comp->Hitboxes.Num());
		for (const FProjectileHitboxDesc& Desc : Comp->Hitboxes)
		{
			FTransform BoneTransform = OwnerActor->GetActorTransform();
			if (TargetComp)
			{
				BoneTransform = (Desc.BoneName != NAME_None)
					? TargetComp->GetSocketTransform(Desc.BoneName, RTS_World)
					: TargetComp->GetComponentTransform();
			}

			FProjectileLagCompHitboxPose& Pose = FramePoses.AddDefaulted_GetRef();
			Pose.Shape = Desc.Shape;
			Pose.BoneName = Desc.BoneName;
			Pose.WorldCenter = BoneTransform.TransformPosition(Desc.LocalOffset);
			Pose.WorldRotation = (BoneTransform.GetRotation() * Desc.LocalRotation.Quaternion()).GetNormalized();
			Pose.Radius = Desc.Radius;
			Pose.HalfLength = Desc.HalfLength;
			Pose.HalfExtents = Desc.HalfExtents;
			Pose.BoneWorldTransform = BoneTransform;

#if ENABLE_DRAW_DEBUG
			if (bDrawLagComp)
			{
				const FColor Color = FColor::Cyan;
				switch (Pose.Shape)
				{
				case EProjectileHitboxShape::Sphere:
					DrawDebugSphere(World, Pose.WorldCenter, Pose.Radius, 12, Color, false, 0.05f);
					break;
				case EProjectileHitboxShape::Capsule:
					DrawDebugCapsule(World, Pose.WorldCenter, Pose.HalfLength + Pose.Radius, Pose.Radius, Pose.WorldRotation, Color, false, 0.05f);
					break;
				case EProjectileHitboxShape::Box:
					DrawDebugBox(World, Pose.WorldCenter, Pose.HalfExtents, Pose.WorldRotation, Color, false, 0.05f);
					break;
				}
			}
#endif
		}

		FProjectileLagCompActorHistory& History = LiveLagCompHistories.FindOrAdd(ActorId);
		const int32 DesiredCapacity = FMath::Clamp(FMath::CeilToInt(Comp->HistorySeconds * 120.0f) + 4, 8, 256);
		if (History.Capacity != DesiredCapacity || History.HitboxesPerSample != FramePoses.Num())
		{
			History.Configure(DesiredCapacity, FramePoses.Num());
		}

		History.ActorUniqueId = ActorId;
		History.Actor = OwnerActor;
		History.MeshComponent = TargetPrim;
		History.LagCompComponent = Comp;
		History.HistorySeconds = Comp->HistorySeconds;
		History.RecordSample(ServerTime, ActorOrigin, MuzzleOrigin, FramePoses);
	}

	for (auto It = LiveLagCompHistories.CreateIterator(); It; ++It)
	{
		if (!ActiveActorIds.Contains(It.Key()))
		{
			It.RemoveCurrent();
		}
	}

	SET_DWORD_STAT(STAT_MassProjectile_LagCompActors, LiveLagCompHistories.Num());
}

void UProjectileWorldSubsystem::PublishLagCompSnapshot()
{
	check(IsInGameThread());
	const UWorld* World = GetWorld();
	CachedFrameServerTime = World ? GetNetClock().GetServerTimeSeconds(World) : 0.0;

	PublishedLagCompSnapshot.Reset();
	if (!IsAuthoritativeWorld() || LiveLagCompHistories.IsEmpty())
	{
		return;
	}

	PublishedLagCompSnapshot.Actors.Reserve(LiveLagCompHistories.Num());
	PublishedLagCompSnapshot.TrackedActorIds.Reserve(LiveLagCompHistories.Num());

	for (const TPair<uint32, FProjectileLagCompActorHistory>& Pair : LiveLagCompHistories)
	{
		if (Pair.Value.SampleCount > 0 && Pair.Value.Actor.IsValid())
		{
			PublishedLagCompSnapshot.Actors.Add(Pair.Value);
			PublishedLagCompSnapshot.TrackedActorIds.Add(Pair.Key);
		}
	}
}

bool UProjectileWorldSubsystem::QueryLagCompActorOriginAtTime(
	uint32 ActorUniqueId,
	double QueryTime,
	FVector& OutOrigin,
	FVector* OutMuzzleOrigin) const
{
	check(IsInGameThread());
	if (ActorUniqueId == 0)
	{
		return false;
	}

	if (const FProjectileLagCompActorHistory* LiveHistory = LiveLagCompHistories.Find(ActorUniqueId))
	{
		FVector BoundsCenter = FVector::ZeroVector;
		float BoundsRadius = 0.0f;
		FVector MuzzleOrigin = FVector::ZeroVector;
		if (LiveHistory->SampleAtTime(QueryTime, BoundsCenter, BoundsRadius, OutOrigin, MuzzleOrigin, nullptr))
		{
			if (OutMuzzleOrigin)
			{
				*OutMuzzleOrigin = MuzzleOrigin;
			}
			return true;
		}
	}

	return PublishedLagCompSnapshot.QueryActorOriginAtTime(ActorUniqueId, QueryTime, OutOrigin, OutMuzzleOrigin);
}
