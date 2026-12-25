# Maintenance — GameplayMassProjectile

## Critical Invariants & Gotchas

| Area | Invariant / Trap |
|---|---|
| **Single-exit Destroy Funnel** | All projectile entity destruction, context slot release (`ReleaseContext`), group index removal, and ISM instance cleanup must funnel through `UProjectileDestroyFunnelProcessor`. Deleting entities directly elsewhere leaks context slots and ISM instances. |
| **`CustomPayload` Lifetime** | `FProjectileImpactEvent::CustomPayload` and `FProjectileDetonationEvent::CustomPayload` are raw `const FInstancedStruct*` pointers valid **only** for the duration of the dispatch callback. Blueprint structs (`*EventBP`) copy by value. |
| **NDC Channel Types** | `UProjectileFXTrait::ImpactNDC` must be a `UNiagaraDataChannel_GameplayBurst` asset (positive `CellSize`); `TrailNDC` and `BodyNDC` must be `UNiagaraDataChannel_Global` assets. All NDC writes/reads use `FNDCAccessContextInst`. The validator and sample generator share `Private/ProjectileNDCSchema.h` in the editor module. Keep its names and types in sync with the FX writers. |
| **FX sharing and writer lifetime** | Reflect every field of `FProjectileFXRoutingSharedFragment`, including all surface variants, so Mass compares routing values. Construct registered channels in stable storage because Niagara writers retain pointers to member accessors. |
| **Dedicated Server Zero-FX** | `ProjectileNDCFlushProcessor` and `ProjectileISMSyncProcessor` must keep `ExecutionFlags = Client \| Standalone`. Do not widen to `Server` or `AllNetModes`. |
| **Deterministic `ConfigIndex`** | `UProjectileNetConfigRegistry::RegisteredConfigs` maps array index → 16-bit network `ConfigIndex`. Reordering or removing entries breaks wire compatibility across client/server builds; always regenerate deterministically with `mp.Editor.RegenerateNetRegistry`. |
| **Core Redirects / Reflected Renames** | Renaming reflected `UCLASS`, `USTRUCT`, `UENUM`, or `UPROPERTY` fields breaks serialized `.uasset` data under `Content/Samples/` and any consumer projects. Add `CoreRedirects` before renaming. |
| **Module Boundary Rule** | `GameplayMassProjectile` must not depend on `GameplayMassProjectileFX`, `GameplayMassProjectileEditor`, or `GameplayMassProjectileGAS`. `GameplayMassProjectileFX` must not depend on Editor or GAS modules. |
| **Shared Test Harness** | `Private/Tests/ProjectileTestCommon.h` is strictly non-UHT (`#if WITH_AUTOMATION_TESTS`) and private to `GameplayMassProjectile`. `FX`, `GAS`, and `Editor` modules keep their own local test helpers. |
| **DLL Export Macros & IWYU** | Public symbols use `GAMEPLAYMASSPROJECTILE_API` / `GAMEPLAYMASSPROJECTILEFX_API` / `GAMEPLAYMASSPROJECTILEEDITOR_API`. Follow strict UE IWYU (never include `CoreMinimal.h`, `Engine.h`, `UnrealEd.h`, or `Slate.h`). Do not add copyright/license banners to new or edited files. |
| **Parallel Simulation Safety** | `ProjectileSimulationProcessor` runs off the Game Thread (`bRequiresGameThreadExecution = false`). Never call Game-Thread-only `UProjectileWorldSubsystem` methods or broadcast delegates from inside it; write to `FProjectileWorkerBuffer` and consume in `Outcomes` / `EventDispatch`. |

## Extension Playbook

### Adding a New Projectile Trait + Fragment + Processor
1. Add the fragment struct in `Source/GameplayMassProjectile/Public/ProjectileFragments.h` (or a new FX header in `GameplayMassProjectileFX/Public/`).
2. Create a `UMassEntityTraitBase` subclass following `Public/ProjectileStickyTrait.h` and `Private/ProjectileStickyTrait.cpp` implementing `BuildTemplate`.
3. Add a processor group `FName` in `UE::MassProjectile::ProcessorGroups` (`Private/ProjectileLog.cpp`).
4. Add a `UMassProcessor` subclass under `Private/Processors/` setting `ProcessingPhase`, `ExecutionFlags`, `bRequiresGameThreadExecution`, and explicit `ExecutionOrder.ExecuteInGroup` / `ExecuteAfter` / `ExecuteBefore`.
5. If the trait introduces authoring invariants, add checks to `UProjectileConfigValidator::ValidateProjectileConfigAsset` (`GameplayMassProjectileEditor/Private/ProjectileConfigValidator.cpp`).

### Exposing a Blueprint Function
- World-level API: add `UFUNCTION(BlueprintCallable)` or `BlueprintPure` on `UProjectileWorldSubsystem` (`Public/ProjectileWorldSubsystem.h`).
- Launcher convenience API: add on `UProjectileLauncherComponent` (`Public/ProjectileLauncherComponent.h`).
- Handle utilities: add static `BlueprintPure` functions on `UProjectileHandleBlueprintLibrary` (`Public/ProjectileTypes.h`).

### Adding a Console Variable
- Add a `static TAutoConsoleVariable<T>` under `namespace UE::MassProjectile` in `Private/ProjectileLog.cpp` (prefix `mp.<Area>.<Name>`) with a thread-safe getter using `GetValueOnAnyThread()` if read by `ProjectileSimulationProcessor`.

### Adding an Automation Test
- Place tests in the matching feature-grouped file under `Private/Tests/` (no milestone names):
  - Runtime tests live in `ProjectileCoreTests.cpp`, `ProjectileBeamTests.cpp`, `ProjectileWaterStreamTests.cpp`, `ProjectileSprayTests.cpp`, `ProjectileAreaEffectTests.cpp`, `ProjectileBallisticsTests.cpp`, `ProjectileStickyAndDetonationTests.cpp`, `ProjectileGuidanceTests.cpp`, `ProjectileNetTests.cpp` and `ProjectileLagCompTests.cpp`. Reuse `Tests/ProjectileTestCommon.h`.
  - FX: `ProjectileFXTests.cpp`.
  - Editor: `ProjectileEditorTests.cpp`.
- Name test paths `GameplayMassProjectile.<Feature>.<TestName>`.
- In runtime tests, use `UE::MassProjectile::Tests::MakeConfigAsset(Name, Core, Net)` for a fresh transient config. Omit `Net` for the default settings. Check `FScopedTestWorld::Init` before using any subsystem. The fixture clears test overrides and its `FTestWorldWrapper` handles world teardown.
- Rebuild the host project’s Development Editor target. In the [test command](README.md#run-projectile-tests), narrow the filter to your feature, for example `^GameplayMassProjectile.Ballistics.`.

### Regression checks

Run the [full projectile tests](README.md#run-projectile-tests) with `GameplayMassProjectile.` after rebuilding the host Editor. Runtime tests use transient worlds. The editor tests also load assets from the plugin’s `Content/Samples/` directory. NullRHI exercises Niagara data readback and simulated network delivery. Rendered output and live packet transport need separate playtesting.

- `Core.PayloadGarbageCollection` checks retention during flight and collection after release.
- The Ballistics tests also cover deterministic ricochet probability (`RicochetChance`), uneven-surface cone spread (`DirectionSpreadHalfAngleDeg`) with outgoing-hemisphere reflection, `AttemptCount` progression across penetrate-then-ricochet impacts, per-pellet burst seeds, baked per-physical-surface ricochet overrides (`SurfaceOverrides` -> `SurfaceParams[63]`), and Mass shared-fragment isolation.
- The FX tests cover routing in both creation orders, writer rebinding after growth, cancellation, command detonation at the launch point, distance for lines and sweeps, signed `GameplayBurst` grid cells with `FNDCAccessContextInst` readback, and body/trail continuity at 255 and 256 active shots.
- `FX.TrailIdOnEntityReuse` reads the trail channel across two shots that reuse a Mass slot. The first shot keeps its ID through the terminal segment and the second gets a new one. `FX.GatherThresholdContinuity` checks that both gather paths preserve the remote shot's network ID.
- The Net tests cover owner checks before and after commit, prediction reuse, bounded early commands, timeout and rejection, visual correction continuity, delayed guidance, child-component corrections, ordered terminal batches, and multi-world deterministic ricochet parity across predicted, authoritative, and remote shots. The ownership test intentionally tears down with a staged launch.
- `Editor.ProjectileConfigAsset` checks the **Projectile** section of the **Gameplay** menu, `P_New` default name, initial Core trait, validation and both SVG brushes. Registry tests load all six Projectile Config samples. Editor validation also covers empty and mistyped NDC layouts.
- Run `Editor.GlobalNDCSystem` with `-RenderOffscreen`. It compiles a transient CPU emitter and checks first-write activation, sharing across body and trail, restart, reuse of a placed actor, recovery after actor removal and the dedicated-server guard. `Editor.TraitAndFXChannelValidation` covers missing trail channels and empty systems under NullRHI.

`FX.NDCFlushPerformanceBudget` warms up for four ticks, checks 1,000 bodies and trails for 20 ticks at 60 Hz, then measures 1,000 simultaneous impacts separately. The steady flush p95 must be positive and below 1 ms. Record flush and simulation times for both phases, along with the queue times from `Net.TerminalBurst`. Compare runs on the same hardware with the same build and rendering settings.

## Known Technical Debt

Automated scan of `Source/` (excluding `Intermediate/` and `Binaries/`) found **0** `TODO`, `FIXME`, `HACK`, or `XXX` markers.

| Area | Observation | Location |
|---|---|---|
| Binary Sample Asset Verification | `.uasset`/`.umap` contents under `Content/Samples/` cannot be diffed or reviewed in plain text; validate changes via `mp.Editor.ValidateProjectileConfigs` and Unreal Editor inspection. | `Content/Samples/` |
| Packaging Filter | `Config/FilterPlugin.ini` contains only default template comments; review before adding non-standard runtime/extra files to package. | `Config/FilterPlugin.ini` |
