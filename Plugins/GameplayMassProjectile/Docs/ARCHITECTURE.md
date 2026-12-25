# Architecture — GameplayMassProjectile

## Module Dependency Graph

Runtime vs. Editor boundaries derived from `Source/*/*.Build.cs` and `GameplayMassProjectile.uplugin`:

```mermaid
flowchart LR
    subgraph Runtime["Runtime Modules"]
        Core["GameplayMassProjectile"]
        FX["GameplayMassProjectileFX"]
    end
    subgraph Editor["Editor Module"]
        Ed["GameplayMassProjectileEditor"]
    end
    subgraph Optional["Optional Sibling Plugin"]
        GAS["GameplayMassProjectileGAS"]
    end

    FX --> Core
    Ed --> Core
    Ed --> FX
    GAS --> Core
```

| Module | Type | Public Dependencies | Private Dependencies | Notes |
|---|---|---|---|---|
| `GameplayMassProjectile` | Runtime | `Core`, `CoreUObject`, `Engine`, `MassCore`, `MassEntity`, `MassCommon`, `MassSpawner`, `MassSimulation`, `PhysicsCore`, `GameplayTags`, `NetCore`, `DeveloperSettings` | `RenderCore` | Calls `SetupGameplayDebuggerSupport(Target)` |
| `GameplayMassProjectileFX` | Runtime | `Core`, `CoreUObject`, `Engine`, `GameplayMassProjectile`, `MassCommon`, `MassEntity`, `MassSimulation`, `MassSpawner`, `Niagara`, `PhysicsCore` | `GameplayTags`, `MassCore` | No Editor dependencies |
| `GameplayMassProjectileEditor` | Editor | `Core`, `CoreUObject`, `Engine`, `GameplayMassProjectile`, `GameplayMassProjectileFX`, `MassCore`, `MassEntity`, `MassEntityEditor`, `MassSpawner`, `DataValidation`, `UnrealEd` | `AssetDefinition`, `AssetRegistry`, `AssetTools`, `Niagara`, `NiagaraEditor`, `Projects`, `Slate`, `SlateCore` | Must not be depended on by Runtime modules |

All modules use `PCHUsageMode.UseExplicitOrSharedPCHs`.

## Lifecycle & Initialization Order

1. **Module Startup / Shutdown:**
   - `FGameplayMassProjectileModule` (`Private/GameplayMassProjectileModule.cpp`): registers/unregisters GameplayDebugger category `MassProjectile` (`FGameplayDebuggerCategory_MassProjectile`) when `WITH_GAMEPLAY_DEBUGGER` is enabled.
   - `FGameplayMassProjectileFXModule` (`Private/GameplayMassProjectileFXModule.cpp`): empty lifecycle hooks.
   - `FGameplayMassProjectileEditorModule` (`Private/GameplayMassProjectileEditorModule.cpp`) registers the Projectile Config icon and thumbnail and the `mp.Editor.*` commands at startup. It unregisters both the style set and the commands at shutdown.
2. **World Subsystems:**
   - `UProjectileWorldSubsystem` (`Public/ProjectileWorldSubsystem.h`): owns staging queue, `FProjectileContextPool`, group detonation index, double-buffered guidance channels, camera location cache, frame buffers, lag-comp history, command MPSC queue, net clock/transport overrides, and dispatch delegates.
   - `UProjectileFXRegistry` (`GameplayMassProjectileFX/Public/ProjectileFXRegistry.h`): owns registered NDC channel writers (`FProjectileImpactNDCWriter`, `FProjectileTrailNDCWriter`, `FProjectileBodyNDCWriter`), per-channel stats/caps, and transient pooled `UInstancedStaticMeshComponent`s. A `TIndirectArray` keeps each writer and its variable accessors at stable addresses when the registry grows.
3. **World teardown** releases pending reservations in `PreDeinitialize` while Mass entity storage is available. `Deinitialize` clears the remaining caches and context pool.

## Mass Processor Pipeline

All processors set `bAutoRegisterWithProcessingPhases = true` and register into groups under `UE::MassProjectile::ProcessorGroups` (`Private/ProjectileLog.cpp`).

### `EMassProcessingPhase::PrePhysics`

| Order | Processor | Group | ExecutionFlags | GameThread Only | Dependencies |
|---|---|---|---|---|---|
| 1 | `ProjectileCommandProcessor` | `Commands` | `AllNetModes` | Yes | Entry point; drains MPSC command queue |
| 2 | `ProjectileFrameSnapshotProcessor` | `Snapshot` | `AllNetModes` | Yes | After `Commands` |
| 3 | `ProjectileSimulationProcessor` | `Simulation` | `AllNetModes` | **No (Parallel)** | After `Snapshot` |
| 4 | `ProjectileOutcomeProcessor` | `Outcomes` | `AllNetModes` | Yes | After `Simulation` |
| 5 | `ProjectileDetonationProcessor` | `Detonation` | `AllNetModes` | Yes | After `Outcomes` |
| 6 | `ProjectileEventDispatchProcessor` | `EventDispatch` | `AllNetModes` | Yes | After `Detonation` |
| 7 | `ProjectileNetSendProcessor` | `NetSend` | `Server \| Client` | Yes | After `EventDispatch`, Before `DestroyFunnel` |
| 8 | `ProjectileDestroyFunnelProcessor` | `DestroyFunnel` | `AllNetModes` | Yes | After `EventDispatch` and `NetSend` |
| 9 | `ProjectileNDCFlushProcessor` *(FX)* | `NDCFlush` | `Client \| Standalone` | Yes | After `DestroyFunnel` |

Destroy, detonate, prediction rejection, timeout and terminal corrections set `bSkipFlight` immediately. Both simulation paths skip these shots even while Mass tag changes are deferred. A successful stick resumes command handling after attachment sync. The destroy funnel releases active contexts after event dispatch.

Both simulation paths measure the distance to the swept center at contact before applying the skin offset. Misses contribute the entire step. Ricochet parameters (`MaxGrazingAngleDeg`, `SpeedRetention`, `RicochetChance`, `DirectionSpreadHalfAngleDeg`) are baked into a flat per-`EPhysicalSurface` table (`SurfaceParams[63]`) from base defaults and `UProjectileRicochetTrait::SurfaceOverrides`, and chance/direction variation are derived deterministically from each projectile's replicated `SpreadSeed` and per-entity `AttemptCount`, keeping client prediction, authoritative server simulation, and remote cosmetic trajectories synchronized.

### `EMassProcessingPhase::PostPhysics`

| Order | Processor | Group | ExecutionFlags | GameThread Only | Dependencies |
|---|---|---|---|---|---|
| 1 | `ProjectileAttachmentSyncProcessor` | `AttachmentSync` | `AllNetModes` | Yes | Syncs stuck projectiles to moving hosts/bones |
| 2 | `ProjectileISMSyncProcessor` *(FX)* | `ISMSync` | `Client \| Standalone` | Yes | After `AttachmentSync` |
| 3 | `ProjectileLagCompRecordProcessor` | `LagCompRecord` | `Server` | Yes | After `ISMSync` |

```mermaid
flowchart LR
    subgraph Pre["PrePhysics"]
        Cmd["Commands"] --> Snap["Snapshot"] --> Sim["Simulation (Parallel)"] --> Out["Outcomes"] --> Det["Detonation"] --> Evt["EventDispatch"]
        Evt --> Net["NetSend (Srv/Cli)"]
        Evt --> DF["DestroyFunnel"]
        Net --> DF
        DF --> NDC["NDCFlush (Cli/SA)"]
    end
    subgraph Post["PostPhysics"]
        Att["AttachmentSync"] --> ISM["ISMSync (Cli/SA)"] --> LC["LagCompRecord (Srv)"]
    end
```

### Continuous beam lifecycle

A server-owned `AProjectileBeam` tracks each held beam. It holds its launch request as a transient property, including the payload and config. The live aim delegate supplies a fresh pose in PostPhysics. A single channel trace or sphere sweep clips the segment to the nearest blocker. The launcher controls start and stop, and a lost aim source ends the beam. No Mass flight slot, launch token, terminal event or rewind history is allocated for the beam.

The server replicates the segment endpoints at 0.1 cm precision and the blocking flag. Actor replication supplies current state to newly relevant clients and removes the visual on destruction. Clients do no beam collision or damage work. The built-in visual updates a primitive transform and skips dedicated servers. Custom effects use the same segment.

`FirePulse` samples contact immediately. A blocking pulse uses the same synchronous `UProjectileWorldSubsystem::DispatchImpacts` path as Mass impacts. Source and launcher callbacks run before the batch and per-event listeners. The event carries a weak beam reference and an empty flight handle. A callback can end the beam. When several automatic pulses are due together the launcher rechecks cover between pulses. An interval of zero is reserved for an external native caller that supplies every paid pulse, such as the [equipment bridge](../../CommonEquipmentComponents/Docs/API_AND_CONFIG.md#continuous-laser-beams).

### Ballistic water streams

`AProjectileWaterStream` uses the beam lifecycle with delayed contact. Each `FirePulse` stores the emission pose, velocity, pressure and a GC-visible payload. The server samples additional nozzle poses at 24 Hz to fill the visible stream. Each sample follows gravity and quadratic drag independently, with up to 32 swept substeps per frame. Contact, arc length and lifetime limit each flight. Only gameplay pulses can dispatch a `WaterPulse` or apply a physics impulse.

One actor holds up to 256 live samples. Visual sampling stops at 128 to reserve capacity for gameplay. The server replicates up to 24 positions, a mask for breaks in the jet, pressure and the latest splash. A single dynamic primitive renders the path. The optional Niagara subclass lives in `GameplayMassProjectileFX`. Release stops emission and lets existing samples and the final splash finish. Losing the source destroys the actor.

### Continuous cone sprays

`AProjectileSpray` reuses the beam's authoritative aim and payment cadence. Each pulse overlaps an oriented box enclosing the cone and rejects bounds outside its sides. For each candidate component the server traces toward its bounds center, then tries the nearest collision point if needed. Each ray stays inside the cone and ends at the range plane or first blocker. Overlap hits can share a ray. This samples visibility, so a narrow exposed edge can be missed when both probes are occluded.

The server deduplicates actors, checks individual cooldowns and source filters, and sends contacts in one batch in order of increasing distance. The GAS bridge can then deduplicate shared Ability System Components per payment. Each contact carries the actual trace distance and a strength computed from axial depth.

For visuals the server replicates the cone pose and dimensions plus 19 one-byte reach fractions. One center ray and two concentric rings sample cover at 20 Hz and after abrupt pose changes. These samples drive the native plume, Blueprint and optional Niagara effects. Gameplay checks each paid pulse independently.

### Persistent areas

`UProjectileAreaEffectTrait` adds a const shared fragment to the flight template. During event dispatch, the server creates at most one `AProjectileAreaEffect` per terminating entity. The actor copies source identity, ignored actors and the instanced payload. The `OnProjectileAreaCreated` delegate gives integrations access to the entity before the destroy processor releases the flight context. Explicit placement through `SpawnAreaEffect` uses the launcher's config and allocates no flight entity.

The server checks occupancy on each pulse and about every 0.1 seconds between pulses. It queries a sphere or box, clips cylinder corners using the closest collision point, checks cover and deduplicates actors. A hitch advances the schedule without replaying missed pulses against new arrivals. Brief crossings between scans can go undetected. Each area owns its own contacts and expires independently of its weapon.

Clients reconstruct the current extent from replicated settings and the activation time using the server clock. The native visual uses one primitive per area. `AProjectileNiagaraAreaEffect` is an optional subclass in `GameplayMassProjectileFX`. Only the server evaluates contacts, damage and Gameplay Effects.

## Core Types & Ownership / GC Model

- **Key `UCLASS` / Components:** `UProjectileWorldSubsystem`, `UProjectileFXRegistry`, `UProjectileLauncherComponent`, `UProjectileNetComponent`, `AProjectileNetManager`, `UProjectileLagCompensatedComponent`, `UProjectileNetConfigRegistry` (`UDeveloperSettings`), `UProjectileConfigValidator`, `UProjectileEditorToolsLibrary`, `UProjectileHandleBlueprintLibrary`.
- **Mass Traits (`UMassEntityTraitBase`):** `UProjectileCoreTrait`, `UProjectileBallisticsTrait`, `UProjectilePenetrationTrait`, `UProjectileRicochetTrait`, `UProjectileStickyTrait`, `UProjectileDetonationTrait`, `UProjectileGuidanceTrait`, `UProjectileFXTrait`.
- **Key `USTRUCT`s (`Public/ProjectileTypes.h`):** `FProjectileHandle` (Mass `FMassEntityHandle` + `NetworkId` + `PredictionId`), `FProjectileLaunchRequest`, `FProjectileImpactEvent` / `FProjectileImpactEventBP`, `FProjectileDetonationEvent` / `FProjectileDetonationEventBP`, `FProjectileDetonationTarget`, `FProjectileHitboxDesc`.
- **Key `UENUM`s:** `EProjectileImpactType`, `EProjectileDetachPolicy`, `EProjectileGuidanceLaw`, `EProjectileLockLossPolicy`, `EProjectileGuidanceMode`, `EProjectileBodyMode`, `EProjectileOrientationMode`, `ELagCompMode`, `EProjectileNetCommandType`, `EProjectileHitboxShape`, `EProjectileNDCChannelKind`.
- **Key `UINTERFACE`s (`Public/ProjectileInterfaces.h`):** `IProjectileImpactListener`, `IProjectileLaunchValidator`, `IProjectileTargetFilter`, `IProjectileImpactAudioSink`.
- **GC & Ownership:**
  - `FProjectileContextPool` stores per-projectile context data (`Instigator`, `SourceObject`, `NetworkSourceObject`, `Launcher`, `ActorsToIgnore`, `CustomPayload`) indexed by a generation-tagged `uint32 ContextHandle`, keeping stale handles from accessing reused slots. `UProjectileWorldSubsystem::AddReferencedObjects` visits occupied payloads via `FInstancedStruct::AddStructReferencedObjects`. Strong references in the payload survive until slot release.
  - Ref-counted/transient UObject ownership uses `UPROPERTY(Transient)` + `TObjectPtr<>` (e.g., `KeepAliveChannelAssets`, `ISMHostActor`, `KeepAliveISMComponents` on `UProjectileFXRegistry`; `DefaultConfig` on `UProjectileLauncherComponent`; `TargetMeshOverride` on `UProjectileLagCompensatedComponent`).
  - Non-owning references across entities/events use `TWeakObjectPtr<>` (`Instigator`, `SourceObject`, `NetworkSourceObject`, `Launcher`, `GuidanceTargetComponent`, `ActorsToIgnore`, `ChannelAsset`, `ISMPools`).
  - `IProjectileNetClock` / `IProjectileNetTransport` are pluggable interfaces allowing deterministic mock injection in tests.

## Threading & Async Constraints

- **Parallel worker execution:** Only `ProjectileSimulationProcessor` sets `bRequiresGameThreadExecution = false`. It reads immutable context slots (`ResolveContext`), published guidance front-buffer snapshots (`ReadGuidanceChannelSnapshot`), and cached camera locations (`GetCachedCameraLocations`), and writes outcomes/FX entries into per-worker buffers acquired from `FProjectileWorkerBufferPool` via `FScopedWorkerBuffer`.
- **FX gathering** runs in parallel simulation at or above `mp.FX.ParallelGatherMin` (default 256) and in the game-thread NDC flush below it. Both use `GatherFlightFX` with separate previous and current visual offsets. ISM uses the same offsets. A normal terminal segment can contribute a final trail without a body. Cancelled shots contribute neither.
- **Impact bursts** (`UNiagaraDataChannel_GameplayBurst`) bucket hits into world-aligned grid cells of `CellSize`, flooring signed coordinates and flushing each cell batch with `FNDCAccessContextInst` at the cell center. Body and trail channels batch globally with `FNDCAccessContextInst`.
- **Global readers** are optional. In rendering game worlds, `UProjectileFXRegistry` resolves the soft system references during template construction. The game-thread flush calls `EnsureGlobalSystem` after a successful body or trail write. The registry checks for an active matching `ANiagaraActor` before creating a transient component at the world origin. Spawned readers disable pre-culling and component scalability because entries can be far from the origin. The registry keeps a weak reference to placed components and owns one spawned component per system until world teardown. A later write restarts an inactive owned component or replaces a destroyed one. Dedicated servers and NullRHI skip reader registration.
- **Thread-safe command ingress:** `UProjectileWorldSubsystem::QueueCommand` pushes to an `MpscQueue` drained on the Game Thread by `ProjectileCommandProcessor`.
- **Game Thread only:** `LaunchProjectile`, `TriggerDetonation*`, `SetGuidance*`, `AcquireGuidanceChannel`/`UpdateGuidanceChannel`/`ReleaseGuidanceChannel`, `ReleaseContext`, `IsProjectileAlive`, all delegate broadcasts, all NDC/ISM writes, and all DestroyFunnel cleanups.

## Networking & Replication Model

- **Always-relevant multicast actor (`AProjectileNetManager`):**
  - `Multicast_Launches` (`NetMulticast, Unreliable`): spawns remote cosmetic projectiles on non-owning clients; skipped on server and listen server.
  - `Multicast_TerminalEvents` (`NetMulticast, Reliable`): delivers hit, expiry and stick corrections to `Commands`. A set of network IDs retains the first event per shot per batch while the array preserves order. Stick corrections identify the actor, optional non-root primitive by name, bone and relative position. A missing named primitive ends the local shot to avoid applying its offset to the wrong transform. Use matching client and server builds for this wire change.
  - `Multicast_GuidanceChannels` (`NetMulticast, Unreliable`): throttled guidance channel position updates. Acquisition and launch both schedule the initial location for publication. A client awaiting its first snapshot continues in flight with shared guidance selected. Once a snapshot arrives, the configured lock-loss policy applies.
- **Per-player RPC component (`UProjectileNetComponent`):**
  - `OwnerPlayerIndex` (`UPROPERTY(Replicated)` via `GetLifetimeReplicatedProps`).
  - Externally authorized configs require an authorizer on the world. A token represents one paid attempt regardless of pellet count. Reservation failure releases the staged entities, contexts, group entries and ID mappings before any network message or credit commit. Command ownership stays scoped to the originating component.
  - A terminal arriving before confirmation can match directly by prediction ID only when its nonzero owner index matches the local player. Other early terminals wait by network ID for up to one second in a 2,048-entry buffer.
  - Confirmation preserves terminal, bounced, penetrated, stuck and guided state. A staged pellet takes the server's initial conditions. Free flight uses straight or parabolic collision sweeps with up to 32 chords. Drag, gravity corrections older than one second and arcs exceeding two centimeters of chord error sweep from the current position. Visual offsets absorb the correction.
  - `Server_LaunchProjectiles` (`Server, Reliable`): ordinary predicted launch payloads validated by server rate-limit token buckets (`FFireRateBucket`), `UProjectileNetConfigRegistry`, origin error bounds, shared-channel generation and optional `IProjectileLaunchValidator`. A live channel selects `SharedChannel` on the server and remote clients. After validation, `OnBuildServerPayload` lets server code supply local data.
  - `Server_ProjectileCommand` (`Server, Reliable`) checks the submitting component against the accepted launch, including pending reservations. If both IDs are supplied they must resolve to the same shot. Group detonation uses the shooter's group index. Each component buffers up to 16 early commands per prediction for up to 128 prediction IDs. Commands expire after two seconds.
  - `Client_ConfirmLaunches` (`Client, Reliable`): batched accept/reject acks (`FProjectilePredictionAck`) mapping contiguous blocks starting at `PredictionId` → `NetworkId`. Prediction IDs are local to each owner. Cleanup removes only the terminating shot's mapping.
- **Dedicated Server FX skip:** `ProjectileNDCFlushProcessor` and `ProjectileISMSyncProcessor` execute with `EProcessorExecutionFlags::Client | EProcessorExecutionFlags::Standalone` only, performing zero FX/ISM work on dedicated servers.
- **Lag Compensation:** `ProjectileLagCompRecordProcessor` runs `PostPhysics` on `Server` only, recording ring-buffered bone/socket hitbox poses (`UProjectileLagCompensatedComponent`) for rewind validation and analytic segment-vs-sphere/capsule/box narrowphase (`ProjectileLagCompMath`).
