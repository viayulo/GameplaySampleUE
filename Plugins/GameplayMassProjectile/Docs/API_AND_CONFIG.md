# API & Config — GameplayMassProjectile

## Exported C++ APIs (`*_API`)

All public headers live under `Source/<Module>/Public/`.

`UProjectileConfigAsset` derives from `UMassEntityConfigAsset`. Launchers, equipment and the network registry accept both types. In **Add → Gameplay**, select **Projectile Config** in the **Projectile** section to start with **Projectile Core**. The editor validates a Projectile Config even if you remove its last trait.

`FProjectileHandle` is `[[nodiscard]]`, so the compiler checks launches and lookups that return it by value. Check `IsValid()` before relying on a handle. Keep the ID from `AcquireGuidanceChannel` for updates and `ReleaseGuidanceChannel`.

| Module | Key Exported Classes / Structs |
|---|---|
| `GameplayMassProjectile` (`GAMEPLAYMASSPROJECTILE_API`) | `UProjectileWorldSubsystem`, `UProjectileLauncherComponent`, `AProjectileBeam`, `FProjectileBeamSegment`, `AProjectileWaterStream`, `FProjectileWaterPath`, `AProjectileSpray`, `FProjectileSprayCone`, `UProjectileAreaEffectTrait`, `AProjectileAreaEffect`, `FProjectileAreaSettings`, `FProjectileAreaContact`, `ASimpleProjectileLauncherActor`, `UProjectileNetComponent`, `AProjectileNetManager`, `UProjectileLagCompensatedComponent`, `UProjectileNetConfigRegistry`, `UProjectileHandleBlueprintLibrary`, `UProjectileRicochetTrait`, `IProjectileImpactListener`, `IProjectileLaunchValidator`, `IProjectileTargetFilter`, `IProjectileImpactAudioSink`, `FProjectileHandle`, `FProjectileLaunchRequest`, `FProjectileImpactEvent`, `FProjectileImpactEventBP`, `FProjectileDetonationEvent`, `FProjectileDetonationEventBP`, `FProjectileDetonationTarget`, `FProjectileHitboxDesc`, `FProjectileRicochetSurfaceOverride` |
| `GameplayMassProjectileFX` (`GAMEPLAYMASSPROJECTILEFX_API`) | `AProjectileNiagaraWaterStream`, `AProjectileNiagaraSpray`, `AProjectileNiagaraAreaEffect`, `UProjectileFXRegistry`, `UProjectileFXTrait`, `FProjectileNDCChannelFrameStats`, `FProjectileISMPoolKey` |
| `GameplayMassProjectileEditor` (`GAMEPLAYMASSPROJECTILEEDITOR_API`) | `UProjectileConfigValidator`, `UProjectileEditorToolsLibrary` |

## Blueprint-Exposed Surface

### Functions (`BlueprintCallable` / `BlueprintPure`)

| Owner | Function | Specifier | Category |
|---|---|---|---|
| `UProjectileWorldSubsystem` | `LaunchProjectile` | `BlueprintCallable` | `Projectile` |
| `UProjectileWorldSubsystem` | `TriggerDetonation`, `TriggerDetonationByGroup` | `BlueprintCallable` | `Projectile\|Detonation` |
| `UProjectileWorldSubsystem` | `SetGuidanceTargetComponent`, `SetGuidanceTargetLocation` | `BlueprintCallable` | `Projectile\|Guidance` |
| `UProjectileWorldSubsystem` | `IsProjectileAlive` | `BlueprintPure` | `Projectile` |
| `UProjectileWorldSubsystem` | Net/FX helpers (declared in `Public/ProjectileWorldSubsystem.h` lines 204, 234, 253, 260, 285) | `BlueprintCallable` / `BlueprintPure` | `Projectile\|FX`, `Projectile\|Net` |
| `UProjectileLauncherComponent` | `LaunchProjectile`, `LaunchTowardLocation`, `LaunchWithPayload`, `LaunchBurst` | `BlueprintCallable` | `Projectile\|Launcher` |
| `UProjectileLauncherComponent` | `StartBeam`, `StartBeamWithPayload`, `StopBeam` | `BlueprintCallable`, `BlueprintAuthorityOnly` | `Projectile\|Beam` |
| `AProjectileBeam` | `GetBeamSegment`, `StopBeam`, `BeamUpdated` | Pure query, authority-only command, cosmetic event | `Projectile\|Beam` |
| `AProjectileWaterStream` | `GetWaterPath`, `SetWaterPressure`, `WaterStreamUpdated` | Pure query, authority-only command, cosmetic event | `Projectile\|Water` |
| `AProjectileSpray` | `GetSprayCone`, `GetSprayTips`, `SprayUpdated` | Pure queries, cosmetic event | `Projectile\|Spray` |
| `UProjectileLauncherComponent` | `SpawnAreaEffect` | `BlueprintCallable`, `BlueprintAuthorityOnly` | `Projectile\|Area` |
| `AProjectileAreaEffect` | `StopArea`, `GetAreaExtent`, `IsAreaActive`, `AreaUpdated` | Authority-only command, pure queries, cosmetic event | `Projectile\|Area` |
| `ASimpleProjectileLauncherActor` | `FireOnce`, `FireAtLocation` | `BlueprintCallable` | `Projectile\|Example` |
| `UProjectileLagCompensatedComponent` | `PopulateHitboxesFromPhysicsAsset` | `BlueprintCallable` | `Projectile\|LagComp` |
| `UProjectileHandleBlueprintLibrary` | `IsValid`, `Equal_ProjectileHandle` (`==`), `Conv_ProjectileHandleToString` (`->`, autocast) | `BlueprintPure` | `Projectile\|Handle` |
| `UProjectileEditorToolsLibrary` | `ValidateNetConfigRegistry`, `RegenerateNetConfigRegistry`, `GenerateSampleContent`, `ValidateSampleContent` | `BlueprintCallable` | `Projectile\|Editor` |

### Continuous laser beams

Attach a **Projectile Launcher** component to the muzzle. The beam follows the component's world position and forward (+X) axis. On the component, set **Details → Projectile → Launcher → Default Config** to a Mass Entity Config with **Projectile Core**. Set **Core Config → Max Range**, **Trace Channel** and **Trace Radius**. A radius of 0 cm uses a line. A positive radius uses a sphere sweep. The laser ends at the first blocking surface or the configured range. Speed, flight lifetime, burst, spread and ballistic traits do not affect it.

1. On authority, connect the press event to **Start Beam** with the launcher as **Target**. **Return Value** is a **Projectile Beam** object reference. Check **Is Valid** before using it. **Start Beam With Payload** additionally accepts **Custom Payload** (Instanced Struct). Repeated starts return the existing beam and keep its payload.
2. Connect release and cancel to **Stop Beam** on the launcher. The server also stops tracking if the source disappears. In multiplayer, route input through your server action or use the [equipment beam ability](../../CommonEquipmentComponents/Docs/API_AND_CONFIG.md#continuous-laser-beams). Clients receive the authoritative visual segment.
3. Set **Details → Projectile → Beam → Beam Pulse Interval** in seconds. The first pulse occurs on start, then every 0.1 s by default. A frame can catch up at most four pulses. A miss consumes its interval. For hit handling use **On Projectile Impact → Break Projectile Impact Event BP → Impact Type** (Projectile Impact Type) and select **Beam Pulse**. Read **Beam** (Projectile Beam reference) and **Hit** (Hit Result). The flight **Handle** is empty.
4. For damage, choose one path. Assign an instant impact effect through the [GAS bridge](../../GameplayMassProjectileGAS/Docs/README.md#beam-pulses), handle the impact event yourself, or create a Blueprint child of **Projectile Beam** and set **Class Defaults → Projectile → Beam → Point Damage Per Pulse**. Native point damage defaults to 0. At 0.1 s per pulse, 5 damage per pulse gives 50 damage per second of steady contact.

The default red beam needs no visual asset. Assign a child class in **Details → Projectile → Beam → Beam Class** to change **Beam Color** and **Beam Width** (cm) in its class defaults. To supply a custom effect, set **Beam Width** to 0. In the child, connect **Event Beam Updated → New Segment** (Projectile Beam Segment) to **Break Projectile Beam Segment**. Use world-space **Start** and **End** (`FVector_NetQuantize10`) and **Blocking Hit** (Boolean) to update one looping effect owned by the beam. For a plain Vector pin, pass **X**, **Y** and **Z** (Double) from **Break Vector Net Quantize 10** to **Make Vector**. **Get Beam Segment** returns the same structure. Cosmetic updates happen when the segment changes, independently of damage pulses.

### Continuous ballistic water streams

On the muzzle's **Projectile Launcher** component, set **Details → Projectile → Beam → Beam Class** to **Projectile Water Stream**. This includes a blue jet and contact splashes. An empty **Beam Class** keeps the default laser.

1. Set **Details → Projectile → Launcher → Default Config** to a Mass Entity Config. Under **Projectile Core → Core Config**, set **Initial Speed** (cm/s), **Max Lifetime** (s), **Max Range** (cm along the arc), **Trace Channel** and **Trace Radius** (cm). Zero radius traces a line. A positive radius sweeps a sphere. For a short water gun, try 1000 cm/s, 1 s, 1500 cm and a 2 cm radius.
2. The stream uses world gravity by default. Optionally add **Projectile Ballistics → Ballistics Config** and tune **Gravity Scale** and **Drag Coefficient** (quadratic drag in 1/cm). The launcher reads **Speed Multiplier** when the stream starts.
3. On the server, connect press to **Start Beam** or **Start Beam With Payload** and release or cancel to **Stop Beam**. Use the launcher as **Target**. **Projectile → Beam → Beam Pulse Interval** controls gameplay contacts. The continuous visual follows the muzzle between pulses. Water already in flight keeps its original trajectory and can hit after release.
4. For adjustable pressure, wire **Start Beam → Return Value** (Projectile Beam object reference) to **Cast To Projectile Water Stream → Object**. Use **As Projectile Water Stream** as **Target** for **Set Water Pressure**. **New Pressure** is a Float from 0 to 1. **Return Value** is a Boolean indicating success. A value of 0.25 halves the exit speed, and 0 closes the nozzle. To change the first pulse, set **Class Defaults → Projectile → Water → Pressure** on a child class.
5. Use **On Projectile Impact → Break Projectile Impact Event BP** and check **Impact Type** for **Water Pulse**. Read **Water Pressure** (Float at emission), **Impact Velocity** (Vector), **Distance Traveled** (Float), **Hit** (Hit Result) and **Beam** (Projectile Beam object reference). Each pulse can hit once, at the first blocking surface. The flight **Handle** is empty. For a push, set **Class Defaults → Projectile → Water → Impact Impulse** above 0 on a child class. Only physics-simulating bodies receive the impulse. Damage and impulse default to 0.

For custom visuals use **Event Water Stream Updated → New Path** or **Get Water Path → Return Value** (Projectile Water Path) with **Break Projectile Water Path**. **Points** is a world-space array of up to 24 `FVector_NetQuantize10` positions, newest first. Skip the segment before point *i* when bit *i* of **Break Before Mask** (Integer) is set. **Pressure** (Float) drops to zero while draining. **Has Splash** (Boolean) gates **Splash Position** (`FVector_NetQuantize10`) and **Splash Normal** (`FVector_NetQuantizeNormal`). **Get Beam Segment** provides only the endpoints.

For Niagara, select a child of **Projectile Niagara Water Stream** from `GameplayMassProjectileFX`. Assign a looping Niagara System under **Class Defaults → Projectile → Water → Water System**. Set **Projectile → Beam → Beam Width** to 0 to hide the native visual. The component supplies `User.StreamPoints` (Position Array in world space), `User.BreakBeforeMask` (Int32), `User.Pressure` (Float), `User.HasSplash` (Boolean), `User.SplashPosition` (Position) and `User.SplashNormal` (Vector).

See [equipment setup](../../CommonEquipmentComponents/Docs/API_AND_CONFIG.md#continuous-ballistic-water-streams) for a water tank and [GAS effects](../../GameplayMassProjectileGAS/Docs/README.md#beam-pulses) for gameplay on impact.

### Continuous cone sprays

Use **Projectile Spray** for a flamethrower or healing mist. Press starts an expanding cone from the muzzle's forward (+X) axis. Each pulse immediately checks all exposed targets. Release removes the plume.

1. On the muzzle's **Projectile Launcher**, set **Details → Projectile → Beam → Beam Class** to **Projectile Spray** or a Blueprint child. Set **Projectile → Launcher → Default Config** to a Mass Entity Config containing **Projectile Core**.
2. In **Projectile Core → Core Config**, set **Max Range** and **Trace Channel**. The cone uses the shorter of **Max Range** and **Spray Range**. Its width comes from the half angle. **Trace Radius**, speed, gravity and projectile spread have no effect. On each target's collision component use **Details → Collision → Collision Presets → Custom → Trace Responses** for the selected channel. **Block** stops the spray on that line of sight, **Overlap** receives contact and lets the spray through, and **Ignore** skips the component. Set cover to **Block**.
3. On authority, call **Start Beam** on press and **Stop Beam** on release or cancel. Use the launcher as **Target**. **Start Beam With Payload** also takes **Custom Payload** (Instanced Struct). **Beam Pulse Interval** is 0.1 s by default. For fuel or a healing resource, see [equipment setup](../../CommonEquipmentComponents/Docs/API_AND_CONFIG.md#continuous-cone-sprays).
4. In a **Projectile Spray** child, tune **Class Defaults → Projectile → Spray**. **Spray Range** defaults to 800 cm along the axis. **Half Angle Deg** defaults to 20° for a 40° cone. **End Strength** controls linear falloff from 1 at the nozzle to the chosen value at full depth. The default of 1 keeps strength constant. **Target Interval** limits contact frequency per actor in seconds. The default of 0 permits every paid pulse.
5. Connect **On Projectile Impact → Event** (Projectile Impact Event BP) to **Break Projectile Impact Event BP** and check **Impact Type** for **Spray Pulse**. Read **Hit** (Hit Result), **Spray Strength** and **Distance Traveled** (Floats) and **Beam** (Projectile Beam object reference). The flight **Handle** is empty. One pulse can contact multiple actors, each at most once.

| Weapon | Suggested settings |
|---|---|
| Flamethrower | Keep the orange plume. Set **Class Defaults → Projectile → Beam → Point Damage Per Pulse** to 4 for 40 damage/s at full strength and 0.1 s intervals, or leave it at 0 and use a damage Gameplay Effect. |
| Healing spray | Keep **Point Damage Per Pulse** at 0. Set **Projectile → Beam → Beam Color** to mint and assign a positive health Gameplay Effect. Use **Overlap** on recipients if the spray should reach allies behind them. |

For [GAS effects](../../GameplayMassProjectileGAS/Docs/README.md#spray-damage-and-healing), set **Projectile GAS Effect → Effect Config → Impact Effect Class** in the config. To restrict recipients, implement **Projectile Target Filter → Should Affect Target** on the source or instigator. Check **Instigator** and **Target Actor** (Actor object references) and **Source Object** (Object reference), then return a Boolean. Team rules come from your game. Filtering leaves collision responses unchanged.

**Start Beam → Return Value** (Projectile Beam object reference) connects to **Cast To Projectile Spray → Object**. On **As Projectile Spray**, use **Get Spray Cone → Break Projectile Spray Cone** for **Origin** (`FVector_NetQuantize10`), **Direction** (`FVector_NetQuantizeNormal`), **Range** and **Half Angle Deg** (Floats). **Get Spray Tips** returns world-space endpoints (Vector Array). **Event Spray Updated** supplies the same **New Cone** and **Tips** when the visual state changes. **Get Beam Segment** reports only the center ray.

For Niagara, choose a child of **Projectile Niagara Spray** and assign a looping system at **Class Defaults → Projectile → Spray → Spray System**. Set **Projectile → Beam → Beam Width** to 0 to hide the native plume. The system receives `User.SprayOrigin` (Position), `User.SprayDirection` (Vector), `User.SprayRange` (Float), `User.HalfAngleDeg` (Float), `User.SprayColor` (Linear Color) and `User.SprayTips` (Position Array in world space).

### Persistent area effects

Add **Projectile Area Effect** to the Mass Entity Config that contains **Projectile Core**. Open **Projectile Area Effect → Area Config**. The default settings leave a stationary orange cylinder with a 250 cm radius and a six-second lifetime. It deals no damage until you set **Damage Per Pulse** or assign [area Gameplay Effects](../../GameplayMassProjectileGAS/Docs/README.md#persistent-area-effects).

1. Choose **On Terminal Impact**, **On Detonation** or **On Expiry**. The first two are enabled by default. A terminal impact and its detonation create one area per projectile. **On Detonation** needs **Projectile Detonation** to generate the detonation event. **On Expiry** can create a cloud when the shot runs out of range or lifetime.
2. Under **Area Config → Settings**, choose **Shape**. **Cylinder** uses **Radius** and **Half Height**. **Sphere** uses **Radius**. **Box** uses **Radius** along X, **Box Half Width** along Y and **Half Height** along Z. All are world-aligned half extents in cm. **Height Offset** moves the center along world Z. A terminal impact places the center 2 cm off the struck surface before this offset.
3. Set **Activation Delay**, **Duration** and **Pulse Interval** in seconds. The active lifetime starts after the delay. The first pulse occurs on activation. **End Scale** linearly scales the footprint through the lifetime, including Z for a sphere. Use 1 to hold size, 2 to double it or 0 to shrink to zero. **Edge Strength** controls linear falloff from 1 at the center to the selected value at the edge. Cylinder falloff uses horizontal distance.
4. Choose **Trace Channel**. Targets must respond with **Overlap** or **Block** on that channel. **Require Line Of Sight** checks blockers from the center to each contact. Use **Overlap** for actors that should receive effects without shielding others. **Affect Instigator** defaults off. The source and instigator can implement **Projectile Target Filter → Should Affect Target** for team rules.

| Example | Suggested settings |
|---|---|
| Fire pool | **Cylinder**, radius 250 cm, half height 40 cm, duration 6 s, pulse interval 0.5 s. Set **Damage Per Pulse** to 5 for 10 damage/s at full strength. |
| Poison gas | **Sphere**, radius 150 cm, end scale 2, delay 0.25 s, duration 8 s, pulse interval 1 s. Set **Color** to green. Use an area pulse Gameplay Effect for damage and an enter effect for a temporary debuff. |

**Blueprint controls.** For an explicit placement, use **Spawn Area Effect** on the server with **Target** (Projectile Launcher object reference) and **Origin** (Vector in world space). The launcher reads **Details → Projectile → Launcher → Default Config**. Check **Return Value** (Projectile Area Effect object reference) with **Is Valid**. Use **Stop Area** to end it early. **Is Area Active** returns a Boolean and **Get Area Extent** returns a Vector. Calling **Spawn Area Effect** alongside automatic creation creates a second area.

For automatic areas, assign an **Area Class** derived from **Projectile Area Effect**. In the child, connect **Event BeginPlay → Bind Event to On Area Contact** with **Target** set to **Self**. The bound custom event receives **Phase** (Projectile Area Phase) and **Contact** (Projectile Area Contact). Use **Switch on EProjectileAreaPhase** for **Enter**, **Pulse** and **Exit**. **Break Projectile Area Contact** gives **Hit** (Hit Result) and **Strength** (Float). These callbacks run on the server. Each actor gets one contact per phase even with several collision components.

**Visuals.** Use **Event Area Updated** for cosmetic changes with **Center** and **Half Extent** (Vectors) and **Life Fraction** (Float). For Niagara, assign a child of **Projectile Niagara Area Effect** in **Area Class** and set **Class Defaults → Projectile → Area → Area System** to a looping Niagara System. Disable **Settings → Native Visual** to hide the built-in effect. The system receives `User.AreaCenter` (Position), `User.AreaExtent` (Vector), `User.AreaShape` (Int32, cylinder 0, sphere 1, box 2), `User.AreaColor` (Linear Color) and `User.LifeFraction` (Float).

### Blueprint Interfaces (`BlueprintNativeEvent`)

All defined in `Source/GameplayMassProjectile/Public/ProjectileInterfaces.h`:

| Interface | Method | Category |
|---|---|---|
| `IProjectileImpactListener` | `OnProjectileImpact(const FProjectileImpactEventBP&)`, `OnProjectileDetonation(const FProjectileDetonationEventBP&)` | `Projectile` |
| `IProjectileLaunchValidator` | `ValidateProjectileLaunch(const FProjectileLaunchRequest&, FString& OutRejectReason)` | `Projectile` |
| `IProjectileTargetFilter` | `ShouldAffectTarget(AActor* Instigator, AActor* TargetActor, UObject* SourceObject)` | `Projectile` |
| `IProjectileImpactAudioSink` | `OnProjectileImpactAudio(Location, Normal, SurfaceVariant, ImpactCategory, Scale, bAuthoritative)` | `Projectile\|FX` |

Native C++ listeners should override `OnProjectileImpactNative` / `OnProjectileDetonationNative` for zero-copy dispatch without copying `CustomPayload`.

### Delegates

The event delegates are declared in `Source/GameplayMassProjectile/Public/ProjectileTypes.h`. The server payload delegate is declared in `ProjectileWorldSubsystem.h`.

- **Blueprint (`BlueprintAssignable`):**
  - `FOnAnyProjectileImpactBP` (`const FProjectileImpactEventBP&`)
  - `FOnAnyProjectileDetonationBP` (`const FProjectileDetonationEventBP&`)
  - `FOnPredictionRejectedBP` (`const FProjectileHandle&`)
  - Exposed on `UProjectileWorldSubsystem` and `UProjectileLauncherComponent` (`OnProjectileImpact`, `OnProjectileDetonation`).
- **Native C++:**
  - `FOnProjectileImpactNative`, `FOnProjectileImpactsBatchNative`
  - `FOnProjectileDetonationNative`, `FOnProjectileDetonationsBatchNative`
  - `FOnProjectileEntitiesDestroyedNative`
  - `FOnPredictionRejectedNative`
  - `FOnProjectileBuildServerPayload` (declared in `ProjectileWorldSubsystem.h`) runs on the server game thread for validated client launches. Bind to `UProjectileWorldSubsystem::OnBuildServerPayload` with `(const FProjectileLaunchRequest&, FInstancedStruct&)`. Leave an existing payload intact. Client `CustomPayload` data stays local.

### Projectile source identity

`FProjectileLaunchRequest::SourceObject` identifies the local source for listeners and target filters. When it is a local-only object, set `NetworkSourceObject` to the corresponding replicated object on authority. Impact and detonation events carry both weak references. `GetNetworkSourceObject()` falls back to the local source only when no network source was supplied. An expired explicit network reference resolves to null.

### Server lookups

Use `UProjectileNetComponent::GetOwnedProjectile(uint32 PredictionId)` for player-specific lookups. World-level prediction lookups return an empty handle if multiple players share the ID. `GetHandleByNetworkIdUInt` resolves the server-assigned ID. Server-originated shots have no client command owner unless one is explicitly supplied to `LaunchAuthoritativeNetworkedProjectile`.

### Authorized shot blocks

For a registered config, `bRequireExternalAuthorization` requires a valid `FProjectileLaunchToken` and a world service implementing `IProjectileServerLaunchAuthorizer`. Register it with `SetServerLaunchAuthorizer` and clear it during teardown. The service validates the issuer, activation, attempt, config and count and returns the authoritative request. `CommitServerLaunch` runs only after a successful reservation of the full block. Unbound launches on ordinary configs retain the fire-rate bucket and validator.

Call `CanLaunchPredictedProjectile` before paying costs. Clients need a local component and a nonzero owner index. `LaunchProjectileBatchTransactional` stages one to 64 contiguous pellets. The first prediction and network IDs identify the entire block. One client launch, one confirmation and one multicast describe the shot. Spread uses a shared seed, a half-angle in hundredths of a degree up to 90 degrees and the zero-based pellet index.

A deferred request waits up to 0.25 seconds. Call `ResolveDeferredLaunchesForShot` when the server grants or refuses the attempt. The connection buffers 128 shots. The external authorization path admits up to 256 incoming shots per second and bounds rejection traffic at 64 per second. A rejected block is cleaned up using the count recorded by the client. Live duplicate predictions retain their first confirmation.

The wire layout changed. Deploy matching client and server builds together. Iris uses the same custom serializers. For PIE on a project with generic replication defaults, append `-EnablePlugins=Iris -UseIrisReplication=1 "-ini:Engine:[SystemSettings]:net.SubObjects.DefaultUseSubObjectReplicationList=1,[SystemSettings]:net.IsPushModelEnabled=1"` to the Editor automation command.

## Settings & Configuration

### Global Niagara Data Channels

In a Projectile Config, open **Details → Entity Config → Config → Traits → Projectile FX → Projectile → FX**. Pair the Global channel with a looping Niagara System that reads it in world space.

| Effect | Channel | Optional reader |
|---|---|---|
| Flying particle body | Set **Body Mode** to `NDCParticle` and assign **Body NDC** | **Body NDC System** |
| Trail, including trails on ISM bodies | Assign **Trail NDC** | **Trail NDC System** |

In the Niagara System, select the **Data Channel Reader** used by the emitter, for example **User Parameters → Events**. In **Details → Data Channel**, set **Channel** to the same asset. Expand the advanced options and turn off **Auto Link to Spawning NDC**. For reliable reads across tick groups, leave **Read Current Frame** off and enable **Details → Data Channel → Keep Previous Frame Data** on the channel asset. This adds one frame of latency. Match the [channel variables](#editor-console-commands--extensions) in the reader. The included `NS_Projectile_Sample` is an empty starting point and needs an emitter.

The first successful write starts one component per Niagara System per world. If one system reads both channels, select it in both fields. Use the same reader across configs sharing a channel. The first valid assignment wins if they disagree. The registry reuses an active matching Niagara actor it finds before spawning and leaves that actor under level control.

For ribbons, group points by the full `TrailId` integer. Standalone shots use a generation-tagged launch context, so a new shot can reuse a Mass entity slot while the previous ribbon fades. A nonzero `NetworkId` takes precedence when available.

Leave a system field empty to manage the reader yourself. To disable a trail on one config, clear both **Trail NDC** and **Trail NDC System**. For **Impact NDC**, continue using **Gameplay Burst → Default System To Spawn** on the channel asset.

### `UProjectileNetConfigRegistry` (`UDeveloperSettings`)

Defined in `Source/GameplayMassProjectile/Public/ProjectileNetConfigRegistry.h` (`Config=Game, DefaultConfig`, DisplayName: `"Projectile Net Config Registry"`):

| Key | Type | Purpose |
|---|---|---|
| `RegisteredConfigs` | `TArray<TSoftObjectPtr<UMassEntityConfigAsset>>` | Deterministic ordered list mapping projectile configs to 16-bit `ConfigIndex`. Server rejects unregistered indices. |

Constants: `InvalidConfigIndex = 0xFFFF`, `TransientIndexFlag = 0x8000` (used by `RegisterTransientConfigForTests`).

### `Config/FilterPlugin.ini`

Contains only the default `[FilterPlugin]` header template comments (no custom rules).

## Console Variables (`CVars`)

| CVar | Default | Location | Purpose |
|---|---|---|---|
| `mp.FX.ParallelGatherMin` | `256` | `Private/ProjectileLog.cpp` | Minimum active projectile count to run FX body/trail gather on parallel simulation workers instead of Game Thread NDC flush. |
| `mp.Net.SimulatedRejectRate` | `0.0f` | `Private/ProjectileLog.cpp` | Simulated server launch rejection rate `[0.0..1.0]` for testing prediction rollbacks. |
| `mp.Debug.Draw` | `0` | `Private/ProjectileLog.cpp` | Enable projectile flight segment debug drawing (`0` = Off, `1` = Segments). |
| `mp.LagComp.Draw` | `0` | `Private/ProjectileLog.cpp` | Enable lag-compensation hitbox debug drawing (`0` = Off, `1` = Current/Recorded Hitboxes). |
| `mp.MaxResolveIterations` | `0` | `Private/Processors/ProjectileSimulationProcessor.cpp` | Optional override (`> 0`) for max projectile hit resolve iterations per frame. |

## Editor Console Commands & Extensions

Registered by `FGameplayMassProjectileEditorModule::StartupModule` (`GameplayMassProjectileEditor/Private/GameplayMassProjectileEditorModule.cpp`):

| Command | Args | Action |
|---|---|---|
| `mp.Editor.ValidateProjectileConfigs` | *(none)* | Validates `UProjectileNetConfigRegistry` and all sample projectile configs. |
| `mp.Editor.RegenerateNetRegistry` | `--dry-run` | Deterministically scans and regenerates `UProjectileNetConfigRegistry`. |
| `mp.Editor.GenerateSampleContent` | `--dry-run` | Generates sample NDC assets, Niagara system, 6 config presets, and `L_ProjectileTestRange` under `/GameplayMassProjectile/Samples/`. |

Editor Asset Validator:
- `UProjectileConfigValidator` (`UEditorValidatorBase`): enforces `UProjectileCoreTrait` presence, `FallWithInheritedVelocity` requiring `UProjectileBallisticsTrait`, `UProjectileFXTrait` asset presence and NDC types (`GameplayBurst` for `ImpactNDC`, `Global` for `TrailNDC`/`BodyNDC`), and forwards per-trait `IsDataValid`.

The validator checks that assigned Global readers load and contain emitters. It also checks that **Trail NDC System** has a **Trail NDC**. Verify the reader's channel selection in Niagara. The validator checks each assigned channel for the following names and Niagara types. Extra variables are allowed. `GameplayBurst` cell size must be positive on every axis.

| Slot | Required variables |
|---|---|
| `ImpactNDC` | `Location` Position, `Normal` Vector, `SurfaceVariant` Int, `Scale` Float, `bAuthoritative` Bool |
| `TrailNDC` | `Location` Position, `PrevLocation` Position, `TrailId` Int, `Age` Float |
| `BodyNDC` | `Location` Position, `PrevLocation` Position, `Velocity` Vector, `Scale` Float |

No custom Slate tabs or Detail Customizations are registered.

## Gameplay Tags

No production Gameplay Tags are defined inside `GameplayMassProjectile` (GAS `SetByCaller.*` tags live in `GameplayMassProjectileGAS`). Only one static test tag exists:
- `TAG_MassProjectile_Test_GroupC4` (`"Projectile.Test.GroupC4"`) in `Private/Tests/ProjectileStickyAndDetonationTests.cpp`.

## Asset Path References in C++

`GameplayMassProjectileEditor/Private/ProjectileEditorToolsLibrary.cpp`:

- `/GameplayMassProjectile/Samples/FX/NDC_Projectile_Impact`
- `/GameplayMassProjectile/Samples/FX/NDC_Projectile_Trail`
- `/GameplayMassProjectile/Samples/FX/NDC_Projectile_Body`
- `/GameplayMassProjectile/Samples/FX/NS_Projectile_Sample`
- `/GameplayMassProjectile/Samples/Maps/L_ProjectileTestRange`
- `/GameplayMassProjectile/Samples/Configs/P_Simple`
- `/GameplayMassProjectile/Samples/Configs/P_Ballistic`
- `/GameplayMassProjectile/Samples/Configs/P_RicochetPenetration`
- `/GameplayMassProjectile/Samples/Configs/P_StickyExplosive`
- `/GameplayMassProjectile/Samples/Configs/P_GuidedMissile`
- `/GameplayMassProjectile/Samples/Configs/P_FXShowcase`

`GameplayMassProjectileEditor/Private/Tests/ProjectileEditorTests.cpp` also references these paths to verify sample asset loading and registry regeneration.
