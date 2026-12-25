#pragma once

#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Containers/Map.h"
#include "Containers/MpscQueue.h"
#include "Containers/Set.h"
#include "CoreTypes.h"
#include "Delegates/Delegate.h"
#include "Delegates/DelegateCombinations.h"
#include "Delegates/IDelegateInstance.h"
#include "Engine/EngineBaseTypes.h"
#include "GameplayTagContainer.h"
#include "MassArchetypeTypes.h"
#include "MassEntityTypes.h"
#include "Mass/EntityHandle.h"
#include "Mass/ExternalSubsystemTraits.h"
#include "Math/Vector.h"
#include "ProjectileCommands.h"
#include "ProjectileContextPool.h"
#include "ProjectileFragments.h"
#include "ProjectileFrameBuffers.h"
#include "ProjectileGuidanceChannels.h"
#include "ProjectileLagCompHistory.h"
#include "ProjectileNetTypes.h"
#include "ProjectileTypes.h"
#include "StructUtils/InstancedStruct.h"
#include "Subsystems/WorldSubsystem.h"
#include "Templates/SharedPointer.h"
#include "Templates/UnrealTemplate.h"
#include "UObject/NameTypes.h"
#include "UObject/ObjectKey.h"
#include "UObject/WeakObjectPtr.h"
#include "ProjectileWorldSubsystem.generated.h"

class AActor;
class AProjectileAreaEffect;
class AProjectileNetManager;
class FReferenceCollector;
class IProjectileNetClock;
class IProjectileNetTransport;
class UMassEntityConfigAsset;
class UProjectileLagCompensatedComponent;
class IProjectileServerLaunchAuthorizer;
class UProjectileNetComponent;
class USceneComponent;
class UScriptStruct;
struct FMassEntityManager;

DECLARE_MULTICAST_DELEGATE_TwoParams(FOnProjectileBuildServerPayload, const FProjectileLaunchRequest&, FInstancedStruct&);
DECLARE_MULTICAST_DELEGATE_TwoParams(FOnProjectileAreaCreated, AProjectileAreaEffect&, FMassEntityHandle);

/**
 * Entry queued by OutcomeProcessor and consumed by EventDispatchProcessor on the game thread.
 */
struct FProjectilePendingImpactEntry
{
	FProjectileImpactEvent Event{};
	uint32 ContextHandle{0};
};

/**
 * Detonation event entry queued by DetonationProcessor and consumed by EventDispatchProcessor on the game thread.
 */
struct FProjectilePendingDetonationEntry
{
	FProjectileDetonationEvent Event{};
	uint32 ContextHandle{0};
};

/**
 * World subsystem owning projectile runtime storage, staging, context slots, commands,
 * group indices, guidance channels, and event delegates.
 */
UCLASS()
class GAMEPLAYMASSPROJECTILE_API UProjectileWorldSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	static void AddReferencedObjects(UObject* InThis, FReferenceCollector& Collector);

	//~USubsystem interface
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void PreDeinitialize() override;
	virtual void Deinitialize() override;
	//~End of USubsystem interface

	/**
	 * Stages a projectile for creation on the current (or next) PrePhysics phase start.
	 * Reserves an entity handle and allocates a context slot immediately so the returned handle is valid right away.
	 * Game thread only.
	 */
	UFUNCTION(BlueprintCallable, Category="Projectile")
	FProjectileHandle LaunchProjectile(const FProjectileLaunchRequest& Request);

	/**
	 * Enqueues a command for execution in UProjectileCommandProcessor.
	 * Thread-safe: may be called from any thread (MPSC queue).
	 */
	void QueueCommand(const FProjectileCommand& Command);

	/** Registers a custom command handler keyed by the command payload's UScriptStruct. Game thread only. */
	void RegisterCommandHandler(const UScriptStruct* CommandStructType, FProjectileCommandHandler Handler);

	/** Unregisters a previously registered custom command handler. Game thread only. */
	void UnregisterCommandHandler(const UScriptStruct* CommandStructType);

	/** Triggers remote detonation of a specific projectile handle. Game thread only. */
	UFUNCTION(BlueprintCallable, Category="Projectile|Detonation")
	void TriggerDetonation(const FProjectileHandle& Handle);

	/** Triggers remote detonation of all projectiles matching Instigator and GroupTag. Game thread only. */
	UFUNCTION(BlueprintCallable, Category="Projectile|Detonation")
	void TriggerDetonationByGroup(AActor* Instigator, FGameplayTag GroupTag);

	/** Triggers remote detonation using a pre-captured FObjectKey (safe even after GC). Game thread only. */
	void TriggerDetonationByGroupKey(FObjectKey InstigatorKey, FGameplayTag GroupTag);

	/** Updates a guided projectile to track a scene component or socket. Game thread only. */
	UFUNCTION(BlueprintCallable, Category="Projectile|Guidance")
	void SetGuidanceTargetComponent(const FProjectileHandle& Handle, USceneComponent* TargetComp, FName SocketName = NAME_None);

	/** Updates a guided projectile to steer toward a fixed world location. Game thread only. */
	UFUNCTION(BlueprintCallable, Category="Projectile|Guidance")
	void SetGuidanceTargetLocation(const FProjectileHandle& Handle, FVector TargetLocation);

	/** Updates a guided projectile to follow a shared guidance channel ID. Game thread only. */
	void SetGuidanceSharedChannel(const FProjectileHandle& Handle, uint32 ChannelId);

	/** Allocates a shared guidance channel and returns its generation-tagged ID. Game thread only. */
	[[nodiscard("Keep the channel ID for updates and ReleaseGuidanceChannel.")]]
	uint32 AcquireGuidanceChannel(const FVector& InitialLocation = FVector::ZeroVector);

	/** Updates a shared guidance channel's world location. Game thread only. */
	void UpdateGuidanceChannel(uint32 ChannelId, const FVector& NewLocation);

	/** Releases a shared guidance channel and invalidates stale IDs. Game thread only. */
	void ReleaseGuidanceChannel(uint32 ChannelId);

	/** Validate against the live game-thread table, including channels acquired this tick. */
	[[nodiscard]] bool IsGuidanceChannelActive(uint32 ChannelId) const { return GuidanceChannels.IsActive(ChannelId); }

	/**
	 * Returns true if the projectile handle refers to a live (reserved or built) Mass entity.
	 * Game thread only.
	 */
	UFUNCTION(BlueprintPure, Category="Projectile")
	[[nodiscard]] bool IsProjectileAlive(const FProjectileHandle& Handle) const;

	/** Resolves a context slot by handle. Safe for parallel read-only access during simulation. */
	[[nodiscard]] const FProjectileContextSlot* ResolveContext(uint32 ContextHandle) const
	{
		return ContextPool.Resolve(ContextHandle);
	}

	/** Releases a context slot by handle. Game thread only (called from DestroyFunnel or cleanup). */
	bool ReleaseContext(uint32 ContextHandle);

	/** Returns the current number of active context slots. Game thread only. */
	[[nodiscard]] uint32 GetActiveContextCount() const
	{
		return ContextPool.GetActiveCount();
	}

	/** Removes an entity from the group index. Game thread only (called from DestroyFunnel). */
	void RemoveEntityFromGroupIndex(FObjectKey InstigatorKey, FGameplayTag GroupTag, FMassEntityHandle Entity);

	/** Returns the number of tracked entities in an instigator+tag group. Game thread only. */
	[[nodiscard]] int32 GetGroupEntityCount(FObjectKey InstigatorKey, FGameplayTag GroupTag) const;

	/** Reads a guidance channel from the published front snapshot. Safe for parallel workers. */
	[[nodiscard]] bool ReadGuidanceChannelSnapshot(
		uint32 ChannelId,
		FVector& OutLocation,
		FVector& OutPrevLocation,
		bool& OutHasPrev,
		float& OutSnapshotDt) const
	{
		return GuidanceChannels.ReadSnapshot(ChannelId, OutLocation, OutPrevLocation, OutHasPrev, OutSnapshotDt);
	}

	/** Publishes guidance channel back buffer to front snapshot. Game thread only (FrameSnapshot). */
	void PublishGuidanceChannelSnapshot(float FrameDt)
	{
		LastSnapshotFrameDt = FrameDt;
		GuidanceChannels.PublishSnapshot(FrameDt);
	}

	[[nodiscard]] float GetLastSnapshotFrameDt() const { return LastSnapshotFrameDt; }

	/** Snapshots local player camera locations on the game thread for parallel FX distance culling. */
	void SnapshotCameraLocations(const UWorld* World);

	/** Returns cached local camera locations captured during FrameSnapshot. Safe for parallel read-only access. */
	[[nodiscard]] TConstArrayView<FVector> GetCachedCameraLocations() const { return CachedCameraLocations; }

	/** Overrides camera locations for deterministic automation tests. Game thread only. */
	void SetCameraLocationsOverrideForTests(TConstArrayView<FVector> Locations);

	/** Clears test camera location overrides so live player viewpoints are used again. */
	void ClearCameraLocationsOverrideForTests();

	/** Returns true if Location lies within MaxFXDistance of any snapshot camera (or if MaxFXDistance <= 0 or no cameras exist). */
	[[nodiscard]] bool IsLocationWithinFXDistance(const FVector& Location, float MaxFXDistance) const;

	/** Reads snapshot data only. The caller owns both destination arrays. */
	void GatherFlightFX(const FProjectileFXRoutingSharedFragment& Routing, FMassEntityHandle Entity,
		const FProjectileKinematicsFragment& Motion, const FProjectileLifecycleFragment& Life,
		const FProjectileNetFragment* Net, TArray<FProjectileBodyFXEntry>* Bodies,
		TArray<FProjectileTrailFXEntry>* Trails) const;

	/** Records whether Simulation gathered FX body/trail entries in parallel this frame. */
	void SetDidParallelFXGatherThisFrame(bool bInDidParallelGather) { bDidParallelFXGatherThisFrame = bInDidParallelGather; }

	/** Returns true if Simulation gathered FX body/trail entries this frame instead of NDCFlush walking chunks. */
	[[nodiscard]] bool DidParallelFXGatherThisFrame() const { return bDidParallelFXGatherThisFrame; }

	/** Simulates dedicated-server FX skip in automation tests. */
	void SetSimulateDedicatedServerForTests(bool bInSimulateDedicatedServer) { bSimulateDedicatedServerForTests = bInSimulateDedicatedServer; }

	/** Returns true on dedicated servers or when dedicated-server FX skip is simulated for tests. */
	[[nodiscard]] bool IsFXDisabledForWorld() const;

	/** Registers an optional UObject implementing IProjectileImpactAudioSink. Game thread only. */
	UFUNCTION(BlueprintCallable, Category="Projectile|FX")
	void SetImpactAudioSink(UObject* InAudioSink);

	/** Returns the active impact audio sink UObject if still valid. Game thread only. */
	[[nodiscard]] UObject* GetImpactAudioSink() const { return ImpactAudioSink.Get(); }

	/** Broadcast by DestroyFunnel right before queuing entity destruction so FX/ISM modules can release resources. */
	FOnProjectileEntitiesDestroyedNative OnEntitiesDestroyedInFunnel;

	// --- Networking, Prediction, Catch-Up & Reconciliation (M5) ---

	/** Returns the effective net mode for this world (test override if set, else UWorld::GetNetMode). */
	[[nodiscard]] ENetMode GetEffectiveNetMode() const;

	/** Returns true when running in any networked mode (Client, DedicatedServer, ListenServer). */
	[[nodiscard]] bool IsNetworkedWorld() const { return GetEffectiveNetMode() != NM_Standalone; }

	/** Returns true on Standalone, DedicatedServer, or ListenServer. */
	[[nodiscard]] bool IsAuthoritativeWorld() const { return GetEffectiveNetMode() != NM_Client; }

	/** Returns true on NM_Client. */
	[[nodiscard]] bool IsClientWorld() const { return GetEffectiveNetMode() == NM_Client; }

	/** Overrides the detected net mode for single-process or multi-world automation tests. */
	void SetNetModeOverrideForTests(ENetMode InNetMode);

	/** Clears any test net mode override. */
	void ClearNetModeOverrideForTests();

	/** Launches a locally predicted cosmetic projectile on the owning client and queues a batched Server_LaunchProjectiles RPC. */
	UFUNCTION(BlueprintCallable, Category="Projectile|Net")
	FProjectileHandle LaunchPredictedProjectile(const FProjectileLaunchRequest& Request);

	/** Internal helper specifying an explicit UProjectileNetComponent for multi-world tests. */
	FProjectileHandle LaunchPredictedProjectileWithNetComp(const FProjectileLaunchRequest& Request, UProjectileNetComponent* ExplicitNetComp);

	/** Spawns an authoritative networked projectile on the server with catch-up and initial rewind state. */
	FProjectileHandle LaunchAuthoritativeNetworkedProjectile(
		const FProjectileLaunchRequest& Request,
		uint32 NetworkId,
		uint32 PredictionId,
		float CatchUpRemaining,
		float InitialRewindMs,
		uint8 OwnerPlayerIndex,
		UProjectileNetComponent* CommandOwner = nullptr);

	/** Only the component that submitted the accepted launch can issue client commands. */
	[[nodiscard]] bool OwnsNetworkProjectile(uint32 NetworkId, const UProjectileNetComponent& Component) const;

	/** Runs on the server after launch validation. Builders must leave an existing payload intact. */
	FOnProjectileBuildServerPayload OnBuildServerPayload;

	/** Spawns a remote cosmetic projectile on non-owning clients from replicated launch data. */
	FProjectileHandle LaunchRemoteCosmeticProjectile(const FProjectileNetLaunch& NetLaunch);

	/** Looks up an active or staged projectile handle by replicated NetworkId. Game thread only. */
	UFUNCTION(BlueprintPure, Category="Projectile|Net")
	FProjectileHandle GetHandleByNetworkId(int32 NetworkId) const;

	/** C++ uint32 overload looking up a projectile handle by replicated NetworkId. Game thread only. */
	FProjectileHandle GetHandleByNetworkIdUInt(uint32 NetworkId) const;

	/** Looks up an active or staged predicted projectile handle by local PredictionId. Game thread only. */
	UFUNCTION(BlueprintPure, Category="Projectile|Net")
	FProjectileHandle GetHandleByPredictionId(int32 PredictionId) const;

	/** C++ uint32 overload looking up a projectile handle by local PredictionId. Game thread only. */
	FProjectileHandle GetHandleByPredictionIdUInt(uint32 PredictionId) const;

	/** Resolves an active or reserved entity handle by NetworkId. */
	[[nodiscard]] FMassEntityHandle FindEntityByNetworkId(uint32 NetworkId) const;

	/** Ambiguous server-side prediction IDs return an unset handle. Use the owning component for player-specific lookups. */
	[[nodiscard]] FMassEntityHandle FindEntityByPredictionId(uint32 PredictionId) const;

	// The authorizer must unregister before its world subsystem is torn down.
	void SetServerLaunchAuthorizer(IProjectileServerLaunchAuthorizer* Service) { LaunchAuthorizer = Service; }
	[[nodiscard]] IProjectileServerLaunchAuthorizer* GetServerLaunchAuthorizer() const { return LaunchAuthorizer; }
	[[nodiscard]] bool CanLaunchPredictedProjectile(UMassEntityConfigAsset* Config, AActor* Instigator) const;
	FProjectileHandle LaunchProjectileBatchTransactional(const FProjectileLaunchRequest& Request,
		uint8 Count, float SpreadDeg, UProjectileNetComponent* CommandOwner = nullptr,
		uint32 FirstPredictionId = 0, float CatchUp = 0.f, float RewindMs = 0.f,
		const FProjectileNetLaunch* Remote = nullptr);
	[[nodiscard]] bool ResolveTerminal(const FProjectileNetTerminalEvent& Term, FMassEntityHandle& OutEntity);
#if WITH_DEV_AUTOMATION_TESTS
	int32 FailBatchAtPellet{ INDEX_NONE };
	[[nodiscard]] int32 GetTerminatedPredictionCount() const { return TerminatedPredictions.Num(); }
	[[nodiscard]] int32 GetPendingPredictionBlockCount() const { return PendingPredictionBlocks.Num(); }
	[[nodiscard]] int32 GetEarlyTerminalCount() const { return PendingEarlyTerminalEvents.Num(); }
#endif

	[[nodiscard("Zero means the network ID block could not be reserved.")]]
	uint32 AllocateNetworkIdBlock(uint8 PelletCount);
	[[nodiscard("Zero means the prediction ID block could not be reserved.")]]
	uint32 AllocatePredictionIdBlock(uint8 PelletCount);

	/** Allocates a monotonic non-zero NetworkId on the server. */
	[[nodiscard]] uint32 AllocateNetworkId();

	/** Allocates a monotonic non-zero local PredictionId on a client. */
	[[nodiscard]] uint32 AllocatePredictionId();

	/** Overrides the default server time / player RTT clock (used by custom sync or tests). */
	void SetNetClock(TSharedPtr<IProjectileNetClock> InClock);

	/** Returns the active net clock for this world. */
	[[nodiscard]] const IProjectileNetClock& GetNetClock() const;

	/** Registers an optional UObject implementing IProjectileLaunchValidator for server launch checks. */
	UFUNCTION(BlueprintCallable, Category="Projectile|Net")
	void SetLaunchValidator(UObject* InValidator);

	/** Returns the registered launch validator UObject, if valid. */
	[[nodiscard]] UObject* GetLaunchValidator() const { return LaunchValidator.Get(); }

	/** Installs or clears a custom transport hook (for deterministic simulated latency/jitter/loss tests). */
	void SetNetTransportOverrideForTests(IProjectileNetTransport* InTransport) { NetTransportOverride = InTransport; }
	[[nodiscard]] IProjectileNetTransport* GetNetTransportOverride() const { return NetTransportOverride; }

	/** Registers/unregisters AProjectileNetManager with this world subsystem. */
	void RegisterNetManager(AProjectileNetManager* InManager);
	void UnregisterNetManager(AProjectileNetManager* InManager);
	[[nodiscard]] AProjectileNetManager* GetNetManager() const { return RegisteredNetManager.Get(); }
	AProjectileNetManager* GetOrSpawnNetManager();

	/** Registers/unregisters a UProjectileNetComponent and assigns a unique server-side OwnerPlayerIndex. */
	uint8 RegisterNetComponent(UProjectileNetComponent* InNetComp);
	void UnregisterNetComponent(UProjectileNetComponent* InNetComp);

	/** Returns local player's OwnerPlayerIndex on a client (or test override). */
	[[nodiscard]] uint8 GetLocalOwnerPlayerIndex() const;
	void SetLocalOwnerPlayerIndexForTests(uint8 InOwnerPlayerIndex);
	void ClearLocalOwnerPlayerIndexOverrideForTests();

	/** Finds the most appropriate local UProjectileNetComponent for client RPC submission. */
	[[nodiscard]] UProjectileNetComponent* FindLocalNetComponent(AActor* OwnerActor = nullptr) const;

	/** Applies a server prediction confirmation/rejection ack on the owning client. */
	void ApplyPredictionAck(const FProjectilePredictionAck& Ack);

	/** Records a locally played impact/stick/detonation cue for §7.6 FX dedupe on clients. */
	void RecordLocalCue(uint32 NetworkId, uint32 PredictionId, EProjectileImpactType EventType, const FVector& Location);

	/** Returns true if a local cue was already played within DedupeDistanceCm for NetworkId (or its paired PredictionId). */
	[[nodiscard]] bool ShouldSuppressDuplicateCue(uint32 NetworkId, EProjectileImpactType EventType, const FVector& Location, float DedupeDistanceCm) const;

	/** Removes NetworkId / PredictionId mappings when an entity leaves simulation via DestroyFunnel. */
	void UnregisterNetEntity(FMassEntityHandle Entity, uint32 NetworkId, uint32 PredictionId);

	/** Cached minimal FX routing info used when a late terminal correction spawns impact FX after local entity destruction. */
	struct FCachedNetFXConfig
	{
		FProjectileFXRoutingSharedFragment FXRouting{};
		float CueDedupeDistanceCm{50.0f};
		bool bHasFXRouting{false};
	};

	/** Looks up cached net/FX config associated with NetworkId, if known. */
	[[nodiscard]] const FCachedNetFXConfig* FindCachedNetFXConfig(uint32 NetworkId) const;

	/** Queues an authoritative launch for end-of-frame Multicast_Launches broadcast. */
	void QueueMulticastLaunch(const FProjectileNetLaunch& Launch);

	/** Queues an authoritative terminal event for end-of-frame Multicast_TerminalEvents broadcast (deduped by NetworkId). */
	void QueueMulticastTerminalEvent(const FProjectileNetTerminalEvent& Event);

	/** Applies a replicated guidance channel update on non-authoritative clients. */
	void ApplyReplicatedGuidanceChannelUpdate(uint32 ChannelId, const FVector& NewLocation);

	/** Flushes outbound RPC batches and enforces prediction timeouts (called by UProjectileNetSendProcessor). */
	void FlushNetworkSend(FMassEntityManager& InEntityManager, float DeltaSeconds);

	/** Native prediction rejection delegate for C++ listeners. */
	FOnPredictionRejectedNative OnPredictionRejectedNative;

	// --- Server Lag Compensation (M6) ---

	/** Registers/unregisters an actor hitbox component for PostPhysics history recording on the server. */
	void RegisterLagCompComponent(UProjectileLagCompensatedComponent* InComp);
	void UnregisterLagCompComponent(UProjectileLagCompensatedComponent* InComp);

	/** Records current bone-bound hitbox transforms for all registered actors (called by UProjectileLagCompRecordProcessor). */
	void RecordLagCompFrame();

	/** Publishes a read-only lag-compensation snapshot for parallel PrePhysics simulation & detonation. */
	void PublishLagCompSnapshot();

	/** Returns the read-only lag-compensation snapshot captured in Step 2 FrameSnapshot. */
	[[nodiscard]] const FProjectileLagCompSnapshot& GetLagCompSnapshot() const { return PublishedLagCompSnapshot; }

	/** Returns true when lag-compensated actors are tracked in the current published snapshot. */
	[[nodiscard]] bool HasActiveLagCompSnapshot() const { return PublishedLagCompSnapshot.HasActors(); }

	/** Returns the server time snapshot matching the active PrePhysics simulation frame. */
	[[nodiscard]] double GetCachedFrameServerTime() const { return CachedFrameServerTime; }

	/** Returns the number of registered lag-compensated components (diagnostic / test use). */
	[[nodiscard]] int32 GetRegisteredLagCompComponentCount() const { return RegisteredLagCompComponents.Num(); }

	/** Queries an actor's rewound origin and muzzle origin from live/published lag-comp history on the game thread. */
	[[nodiscard]] bool QueryLagCompActorOriginAtTime(
		uint32 ActorUniqueId,
		double QueryTime,
		FVector& OutOrigin,
		FVector* OutMuzzleOrigin = nullptr) const;

	/** Returns the worker buffer pool for simulation workers and GT outcome/funnel processors. */
	[[nodiscard]] FProjectileWorkerBufferPool& GetWorkerBufferPool()
	{
		return WorkerBufferPool;
	}

	/** Drains the MPSC command queue on the game thread (CommandProcessor). */
	[[nodiscard]] TMpscQueue<FProjectileCommand>& GetMutableCommandQueue()
	{
		return CommandQueue;
	}

	[[nodiscard]] const TMap<const UScriptStruct*, FProjectileCommandHandler>& GetCustomCommandHandlers() const
	{
		return CustomCommandHandlers;
	}

	/** Mutable access to pending GT impact events (Outcome -> EventDispatch). Game thread only. */
	[[nodiscard]] TArray<FProjectilePendingImpactEntry>& GetMutablePendingImpactEvents()
	{
		return PendingImpactEvents;
	}

	/** Mutable access to pending detonation requests (Command/Outcome/AttachmentSync -> Detonation). Game thread only. */
	[[nodiscard]] TArray<FProjectileDetonationRequest>& GetMutablePendingDetonationRequests()
	{
		return PendingDetonationRequests;
	}

	/** Mutable access to pending detonation events (Detonation -> EventDispatch). Game thread only. */
	[[nodiscard]] TArray<FProjectilePendingDetonationEntry>& GetMutablePendingDetonationEvents()
	{
		return PendingDetonationEvents;
	}

	/** Mutable access to pending GT destroy entity list (Outcome/Command/Detonation/AttachmentSync -> DestroyFunnel). Game thread only. */
	[[nodiscard]] TArray<FMassEntityHandle>& GetMutablePendingDestroyEntities()
	{
		return PendingDestroyEntities;
	}

	/** Returns the world Z gravity snapshot captured at the start of the PrePhysics phase. */
	[[nodiscard]] float GetCachedWorldGravityZ() const { return CachedWorldGravityZ; }

	/** Telemetry accessors for performance validation. */
	[[nodiscard]] double GetLastSimulationExecuteMs() const { return LastSimulationExecuteMs; }
	[[nodiscard]] double GetLastGameThreadProcessorsMs() const { return LastGameThreadProcessorsMs; }
	void RecordSimulationExecuteTimeMs(double Ms) { LastSimulationExecuteMs = Ms; }
	void AddGameThreadProcessorTimeMs(double Ms) { LastGameThreadProcessorsMs += Ms; }

	/** Batched native impact delegate for C++ listeners. */
	FOnProjectileImpactsBatchNative OnProjectileImpactsBatch;

	/** Per-event native impact delegate for C++ listeners. */
	FOnProjectileImpactNative OnAnyProjectileImpactNative;

	/** Batched native detonation delegate for C++ listeners. */
	FOnProjectileDetonationsBatchNative OnProjectileDetonationsBatch;

	/** Per-event native detonation delegate for C++ listeners. */
	FOnProjectileDetonationNative OnAnyProjectileDetonationNative;

	/** Server only. Optional integrations can snapshot shared fragments before the projectile is destroyed. */
	FOnProjectileAreaCreated OnProjectileAreaCreated;

	/** Blueprint impact delegate (copies CustomPayload by value when bound). */
	UPROPERTY(BlueprintAssignable, Category="Projectile")
	FOnAnyProjectileImpactBP OnAnyProjectileImpact;

	/** Blueprint detonation delegate (copies CustomPayload by value when bound). */
	UPROPERTY(BlueprintAssignable, Category="Projectile")
	FOnAnyProjectileDetonationBP OnAnyProjectileDetonation;

	/** Blueprint prediction rejection delegate. */
	UPROPERTY(BlueprintAssignable, Category="Projectile")
	FOnPredictionRejectedBP OnPredictionRejected;

private:
	friend class AProjectileBeam;
	friend class UProjectileEventDispatchProcessor;

	/** Synchronous game-thread routing. Payloads must outlive all callbacks. */
	void DispatchImpacts(TConstArrayView<FProjectileImpactEvent> Events,
		TConstArrayView<TWeakObjectPtr<UProjectileLauncherComponent>> Launchers);

	struct FStagedLaunch
	{
		FMassEntityHandle Entity{};
		uint32 ContextHandle{0};
		TObjectKey<UMassEntityConfigAsset> ConfigKey;
		TWeakObjectPtr<UMassEntityConfigAsset> ConfigAsset;
		FVector Origin{FVector::ZeroVector};
		FVector Direction{FVector::ForwardVector};
		float SpeedOverride{0.0f};
		EProjectileSpawnRole Role{EProjectileSpawnRole::Authoritative};
		bool bNetworked{false};
		uint32 NetworkId{0};
		uint32 PredictionId{0};
		float CatchUpRemaining{0.0f};
		float InitialRewindMs{0.0f};
		uint8 OwnerPlayerIndex{0};
		float SpawnClientTime{0.0f};
		float VisualBlendDuration{0.0f};
		FVector3f InitialVisualOffset{FVector3f::ZeroVector};
		float InitialVisualBlendDuration{0.0f};
		bool bPendingRemoteMuzzleBlend{false};
		bool bPredictionConfirmed{false};
		EProjectileGuidanceMode GuidanceMode{EProjectileGuidanceMode::None};
		TWeakObjectPtr<USceneComponent> GuidanceTargetComponent;
		FName GuidanceTargetSocket{NAME_None};
		FVector GuidanceTargetLocation{FVector::ZeroVector};
		uint32 GuidanceChannelId{0};
		uint32 SpreadSeed{0};
	};

	struct FTemplateVariantKey
	{
		TObjectKey<UMassEntityConfigAsset> ConfigKey;
		EProjectileSpawnRole Role{EProjectileSpawnRole::Authoritative};
		bool bNetworked{false};

		[[nodiscard]] bool operator==(const FTemplateVariantKey& Other) const
		{
			return ConfigKey == Other.ConfigKey && Role == Other.Role && bNetworked == Other.bNetworked;
		}

		[[nodiscard]] friend uint32 GetTypeHash(const FTemplateVariantKey& Key)
		{
			return HashCombine(
				HashCombine(GetTypeHash(Key.ConfigKey), GetTypeHash(static_cast<uint8>(Key.Role))),
				GetTypeHash(Key.bNetworked));
		}
	};

	struct FCachedTemplateVariant
	{
		FMassArchetypeHandle Archetype;
		FMassArchetypeSharedFragmentValues SharedFragmentValues;
		TArray<FInstancedStruct> InitialFragmentValues;
		float DefaultInitialSpeed{3000.0f};
		FProjectileNetConfigSharedFragment NetConfig{};
		FProjectileFXRoutingSharedFragment FXRouting{};
		bool bHasFXRouting{false};
		bool bValid{false};
	};

	struct FPendingPredictionRecord
	{
		uint32 PredictionId{0};
		FMassEntityHandle Entity{};
		FVector PredictedOrigin{FVector::ZeroVector};
		double SpawnWorldTime{0.0};
		float PredictionTimeout{1.0f};
		float CorrectionThresholdCm{10.0f};
		float CorrectionBlendTime{0.1f};
		TObjectKey<UMassEntityConfigAsset> ConfigKey;
	};

	struct FLocalCueRecord
	{
		uint32 NetworkId{0};
		uint32 PredictionId{0};
		EProjectileImpactType EventType{EProjectileImpactType::TerminalHit};
		FVector Location{FVector::ZeroVector};
		double RecordedWorldTime{0.0};
	};

	struct FReplicatedGuidancePublishState
	{
		FVector LastSentLocation{FVector::ZeroVector};
		FVector PendingLocation{FVector::ZeroVector};
		double LastSendWorldTime{-100.0};
		bool bDirty{false};
	};

	void OnPrePhysicsPhaseStart(float DeltaSeconds);
	[[nodiscard]] const FCachedTemplateVariant* GetOrCreateTemplateVariant(UMassEntityConfigAsset* ConfigAsset, EProjectileSpawnRole Role, bool bNetworked);
	FProjectileHandle LaunchInternal(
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
		const FCachedTemplateVariant** OutVariant = nullptr);
	[[nodiscard]] uint32 AllocateSpreadSeed();
	void BroadcastPredictionRejected(const FProjectileHandle& RejectedHandle);

	FMassEntityManager* EntityManager{nullptr};
	FDelegateHandle OnPrePhysicsStartHandle;

	FProjectileContextPool ContextPool;
	FProjectileWorkerBufferPool WorkerBufferPool;
	FProjectileGuidanceChannelTable GuidanceChannels;

	TMpscQueue<FProjectileCommand> CommandQueue;
	TMap<const UScriptStruct*, FProjectileCommandHandler> CustomCommandHandlers;
	TMap<TPair<FObjectKey, FGameplayTag>, TArray<FMassEntityHandle>> GroupIndex;

	TArray<FStagedLaunch> StagedLaunches;
	TMap<FTemplateVariantKey, FCachedTemplateVariant> CachedTemplateVariants;

	TArray<FProjectilePendingImpactEntry> PendingImpactEvents;
	TArray<FProjectileDetonationRequest> PendingDetonationRequests;
	TArray<FProjectilePendingDetonationEntry> PendingDetonationEvents;
	TArray<FMassEntityHandle> PendingDestroyEntities;

	double LastSimulationExecuteMs{0.0};
	double LastGameThreadProcessorsMs{0.0};
	float CachedWorldGravityZ{-980.0f};
	float LastSnapshotFrameDt{1.0f / 60.0f};

	TArray<FVector> CachedCameraLocations;
	TArray<FVector> TestCameraLocationsOverride;
	bool bUseTestCameraLocationsOverride{false};
	bool bDidParallelFXGatherThisFrame{false};
	bool bSimulateDedicatedServerForTests{false};
	TWeakObjectPtr<UObject> ImpactAudioSink;

	// M5 Networking State
	ENetMode NetModeOverrideForTests{NM_Standalone};
	bool bUseNetModeOverrideForTests{false};

	TSharedPtr<IProjectileNetClock> NetClock;
	TWeakObjectPtr<UObject> LaunchValidator;
	IProjectileNetTransport* NetTransportOverride{nullptr};
	TWeakObjectPtr<AProjectileNetManager> RegisteredNetManager;
	bool bSpawnedNetManagerInternally{false};
	TArray<TWeakObjectPtr<UProjectileNetComponent>> RegisteredNetComponents;
	uint8 NextOwnerPlayerIndex{1};
	uint8 LocalOwnerPlayerIndexOverride{0};
	bool bHasLocalOwnerPlayerIndexOverride{false};

	uint32 NextNetworkId{1};
	uint32 NextPredictionId{1};
	uint32 NextSpreadSeed{1};

	TMap<uint32, FMassEntityHandle> NetworkIdToEntity;
	TMultiMap<uint32, FMassEntityHandle> PredictionIdToEntity;
	TMap<uint32, TWeakObjectPtr<UProjectileNetComponent>> CommandOwners;
	TMap<uint32, uint32> NetworkIdToPredictionId;
	TMap<uint32, double> NetworkIdToPredictionTimestamp;
	IProjectileServerLaunchAuthorizer* LaunchAuthorizer{};
	struct FPendingBlock
	{
		uint8 Count{};
		double Start{};
		float Timeout{};
	};
	struct FEarlyTerminal
	{
		FProjectileNetTerminalEvent Event;
		double Received{};
	};
	TMap<uint32, FPendingBlock> PendingPredictionBlocks;
	TMap<uint32, FEarlyTerminal> PendingEarlyTerminalEvents;
	TSet<uint32> TerminatedPredictions;
	void ApplyPelletAck(const FProjectilePredictionAck& Ack);
	bool ReplayEarlyTerminal(uint32 NetworkId);
	void CorrectTrajectory(FMassEntityHandle Entity, const FProjectilePredictionAck& Ack, float BlendTime);
	TMap<uint32, FPendingPredictionRecord> PendingPredictions;

	TMap<TObjectKey<UMassEntityConfigAsset>, FCachedNetFXConfig> ConfigNetFXCache;
	TMap<uint32, TObjectKey<UMassEntityConfigAsset>> NetworkIdToConfigKey;
	TMap<uint32, double> NetworkIdToConfigTimestamp;

	TArray<FLocalCueRecord> LocalCueHistory;
	TArray<FProjectileNetLaunch> PendingMulticastLaunches;
	TArray<FProjectileNetTerminalEvent> PendingMulticastTerminalEvents;
	TSet<uint32> PendingTerminalIds;
	TMap<uint32, FReplicatedGuidancePublishState> GuidanceReplicationState;
	float GuidanceReplicationHz{20.0f};

	// M6 Lag Compensation State (server only)
	TArray<TWeakObjectPtr<UProjectileLagCompensatedComponent>> RegisteredLagCompComponents;
	TMap<uint32, FProjectileLagCompActorHistory> LiveLagCompHistories;
	FProjectileLagCompSnapshot PublishedLagCompSnapshot;
	double CachedFrameServerTime{0.0};
};

template<>
struct TMassExternalSubsystemTraits<UProjectileWorldSubsystem> final
{
	enum
	{
		GameThreadOnly = false,
		ThreadSafeWrite = false,
	};
};
