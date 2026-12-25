# GameplayMassProjectileGAS

Optional **Gameplay Ability System (GAS)** bridge plugin for `GameplayMassProjectile`. Connects projectile impact and radial detonation batches to `UGameplayEffect` application, per-target context cloning, `SetByCaller` metadata population, target filtering, and non-replicated extra `GameplayCue` execution.

Install [GameplayMassProjectile](../../GameplayMassProjectile/Docs/README.md) and `GameplayMassProjectileGAS` alongside each other under the host project's `Plugins/` directory. Enable both in the `.uproject`.

## Metadata & Dependencies

From `GameplayMassProjectileGAS.uplugin` (`FileVersion: 3`, `VersionName: 1.0`, `CanContainContent: false`):

- **Required Plugins:** `GameplayMassProjectile`, `GameplayAbilities`, `MassGameplay`

### Module

| Module | Type | LoadingPhase | Public Dependencies | Private Dependencies |
|---|---|---|---|---|
| `GameplayMassProjectileGAS` | `Runtime` | `Default` | `Core`, `CoreUObject`, `Engine`, `GameplayAbilities`, `GameplayTags`, `GameplayMassProjectile`, `MassCore`, `MassEntity`, `MassSpawner` | *(none)* |

Uses `PCHUsageMode.UseExplicitOrSharedPCHs`.

```mermaid
flowchart LR
    GAS["GameplayMassProjectileGAS (Runtime)"]
    Core["GameplayMassProjectile (Runtime)"]
    GA["GameplayAbilities"]
    Mass["MassCore / MassEntity / MassSpawner"]

    GAS --> Core
    GAS --> GA
    GAS --> Mass
```

## Directory Map

Relative to `Plugins/GameplayMassProjectileGAS/`:

| Path | Contents |
|---|---|
| `GameplayMassProjectileGAS.uplugin` | Plugin manifest, module declaration, plugin dependencies. |
| `Config/FilterPlugin.ini` | Packaging filter rules for `RunUAT BuildPlugin` (default template comments only). |
| `Source/GameplayMassProjectileGAS/Public/` | `GameplayMassProjectileGASModule.h`, `ProjectileGASBridgeSubsystem.h`, `ProjectileGASEffectTrait.h`, `ProjectileGASLog.h`, `ProjectileGASTags.h`, `ProjectileGASTypes.h`. |
| `Source/GameplayMassProjectileGAS/Private/` | Corresponding `.cpp` implementations. |
| `Source/GameplayMassProjectileGAS/Private/Tests/` | `ProjectileGASTestHelpers.h`, `ProjectileGASTests.cpp` (10 automation tests under `GameplayMassProjectile.GAS.*`). |
| `Docs/` | `README.md` (this file) and [MAINTENANCE.md](MAINTENANCE.md). |

## Architecture & Public Surface

### Lifecycle

- `FGameplayMassProjectileGASModule`: empty `StartupModule` / `ShutdownModule`.
- `UProjectileGASBridgeSubsystem` (`UWorldSubsystem`): subscribes to `UProjectileWorldSubsystem::OnBuildServerPayload`, `OnProjectileImpactsBatch` and `OnProjectileDetonationsBatch` on `Initialize`, unsubscribes on `Deinitialize`.

### Key Classes & Structs (`GAMEPLAYMASSPROJECTILEGAS_API`)

`UProjectileGASEffectTrait::ValidateEffects` is `[[nodiscard]]`. Check the returned boolean to decide whether validation passed. On failure, `OutErrors` describes the effects that contain embedded cues.

| Symbol | File | Purpose |
|---|---|---|
| `UProjectileGASBridgeSubsystem` | `Public/ProjectileGASBridgeSubsystem.h` | Bridges impact/detonation batches to GAS. Clones specs/contexts per target, sets `SetByCaller` magnitudes, applies via `TargetASC->ApplyGameplayEffectSpecToSelf`, enforces target filtering (`SetTargetFilter`), and executes optional extra cues via `UGameplayCueManager::ExecuteGameplayCue_NonReplicated`. |
| `UProjectileGASEffectTrait` | `Public/ProjectileGASEffectTrait.h` | Optional Mass trait attaching fallback `UGameplayEffect` classes and radial falloff settings (`FProjectileGASEffectConfigSharedFragment`). Implements `IsDataValid` (`#if WITH_EDITOR`) to enforce the no-embedded-cue rule. |
| `FProjectileGASPayload` | `Public/ProjectileGASTypes.h` | `BlueprintType` struct passed inside `FProjectileLaunchRequest::CustomPayload` carrying pre-built `ImpactEffectSpec`, `DetonationEffectSpec`, `AdditionalEffectSpecs`, area enter, pulse and exit specs, optional `AreaMagnitudeTag`, `SprayMagnitudeTag`, `ExtraImpactCueTags` / `ExtraDetonationCueTags`, and `CueDedupeDistanceCm` (default `50.0f`). |
| `FProjectileGASEffectConfigSharedFragment` | `Public/ProjectileGASTypes.h` | `FMassConstSharedFragment` storing fallback `ImpactEffectClass`, `DetonationEffectClass`, area effect classes, `AdditionalEffectClasses`, `EffectLevel` (`1.0f`), `RadialFalloff` (`FRuntimeFloatCurve`, empty = linear), extra cue tags, and `CueDedupeDistanceCm` (`50.0f`). |

### Blueprint & Delegate Surface

- `UProjectileGASBridgeSubsystem::SetTargetFilter(UObject* InTargetFilter)` (`BlueprintCallable`, Category `Projectile|GAS`) — registers an optional world-level `IProjectileTargetFilter`.
- `OnNonReplicatedCueExecutedNative` (`FOnProjectileGASCueExecutedNative`) — native multicast delegate fired immediately before `UGameplayCueManager::ExecuteGameplayCue_NonReplicated`.

### Effect sources

For equipment, set `SourceObject` to the execution host and `NetworkSourceObject` to its replicated slot root on the launch request. Filtering uses the local source. The bridge uses `GetNetworkSourceObject()` for fallback effects, cloned contexts and cues on both impact and detonation. Use the same replicated root when constructing template effect contexts.

### Beam pulses

An authoritative `BeamPulse` enters the impact batch on each blocking pulse. It uses the normal target filters, per-hit effect context, source identity and impact SetByCaller values. The bridge resolves fallback effects from **Projectile GAS Effect → Effect Config → Impact Effect Class** on the beam's config because there is no flying Mass entity. A supplied `FProjectileGASPayload::ImpactEffectSpec` takes precedence.

Use an instant damage effect and set the magnitude per pulse. Keep **Point Damage Per Pulse** at 0 when using GAS. A held beam has no detonation and sends no client impact events. Use [Beam Updated](../../GameplayMassProjectile/Docs/API_AND_CONFIG.md#continuous-laser-beams) for client-side visuals.

The [ballistic water stream](../../GameplayMassProjectile/Docs/API_AND_CONFIG.md#continuous-ballistic-water-streams) delivers `WaterPulse` through the same filters and fallback config. Each pulse keeps its own payload until contact, which can occur after release. Visual samples produce no effects. Use **Water Stream Updated** for the replicated arc and splash.

### Spray damage and healing

A [cone spray](../../GameplayMassProjectile/Docs/API_AND_CONFIG.md#continuous-cone-sprays) dispatches one impact batch per pulse with a `SprayPulse` for each visible actor. The bridge applies effects once per Ability System Component in that batch, using the closest eligible contact. Each recipient gets its own effect context. The source and instigator filters run before dispatch. **Set Target Filter → In Target Filter** (Object reference implementing **Projectile Target Filter**) further restricts GAS recipients for the world.

Choose an instant damage or healing effect under **Projectile GAS Effect → Effect Config → Impact Effect Class**. For a health attribute, an additive positive modifier heals and a negative one damages. Keep **Point Damage Per Pulse** at 0. If you add a lingering burn, configure its stacking and refresh policy for repeated contacts.

All spray specs receive `SetByCaller.Projectile.SprayStrength` from 0 to 1. For a prebuilt **Impact Effect Spec**, **Spray Magnitude Tag** (Gameplay Tag) on **Make Projectile GAS Payload** selects the SetByCaller value to multiply by strength on each target's copy. Equipment supplies its damage SetByCaller tag automatically. Use a separate tag for the amount. Constant modifiers and additional effects can read strength through a calculation. They receive no automatic scaling.

### Persistent area effects

Add [Projectile Area Effect](../../GameplayMassProjectile/Docs/API_AND_CONFIG.md#persistent-area-effects) and **Projectile GAS Effect** to the same config. Set **Projectile Area Effect → Area Config → Settings → Damage Per Pulse** to 0 when the Gameplay Effect handles damage. In **Projectile GAS Effect → Effect Config**, choose any combination of the following classes.

| Setting | When it applies |
|---|---|
| **Area Enter Effect Class** | Once on entry. An active duration or infinite effect is removed on departure or area expiry. Use an independent, non-stacking effect for a temporary debuff. |
| **Area Pulse Effect Class** | On activation and on each scheduled pulse while inside. Use an instant health modifier for damage or healing. A duration effect can continue after the target leaves. |
| **Area Exit Effect Class** | Once when the last eligible actor for an Ability System Component leaves, or when the area ends during play. |

These effects are separate from impact and radial detonation effects. The server snapshots the specs before the projectile is retired. A world-level target filter still applies to each scan. When several actors share one Ability System Component, the area uses the nearest eligible contact and tracks one visit for that component. Separate areas track their own enter handles.

On **Make Projectile GAS Payload**, **Area Enter Spec**, **Area Pulse Spec** and **Area Exit Spec** (Gameplay Effect Spec Handle) override their corresponding classes. Each cloned spec receives the area origin, hit, `SetByCaller.Projectile.Distance` and `SetByCaller.Projectile.AreaStrength`. **Area Magnitude Tag** (Gameplay Tag) selects a separate SetByCaller value to multiply by strength on the pulse spec. Equipment sets it from **Damage Set By Caller Tag**. Constant modifiers retain their authored values.

### Effects for predicted launches

`LaunchWithPayload` supplies local data. The network launch carries no gameplay effect specs. For fixed effects, configure `UProjectileGASEffectTrait` on the registered projectile config. For per-shot effects, bind `UProjectileGASBridgeSubsystem::ServerPayloadBuilder` on the server. The bridge calls it after launch validation when the payload is empty. Build specs from server-owned ability and weapon state.

```cpp
void UMyWeaponSystem::BindProjectileEffects(UProjectileGASBridgeSubsystem& Bridge)
{
    Bridge.ServerPayloadBuilder.BindUObject(this, &UMyWeaponSystem::BuildProjectilePayload);
}

bool UMyWeaponSystem::BuildProjectilePayload(const FProjectileLaunchRequest& Request, FProjectileGASPayload& Out)
{
    UAbilitySystemComponent* ASC{UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Request.Instigator.Get())};
    if (!ASC || Request.Config != ProjectileConfig || !DamageEffect)
    {
        return false;
    }
    Out.ImpactEffectSpec = ASC->MakeOutgoingSpec(DamageEffect, 1.0f, ASC->MakeEffectContext());
    return Out.ImpactEffectSpec.IsValid();
}
```

The example assumes a world-level system with a trusted `ProjectileConfig` and `DamageEffect`. Returning false leaves the trait fallback available. With no payload or fallback, the shot has no GAS effect. Use `IProjectileLaunchValidator` to reject a launch that requires authorization. Server-originated launches can pass `CustomPayload` directly.

### Native `SetByCaller` Gameplay Tags

Registered in C++ under `UE::MassProjectile::GASTags` (`Public/ProjectileGASTags.h`, `Private/ProjectileGASTags.cpp`):

| C++ Symbol | Tag String | Meaning |
|---|---|---|
| `SetByCaller_Projectile_Distance` | `SetByCaller.Projectile.Distance` | Total distance traveled in cm at impact. |
| `SetByCaller_Projectile_SpeedRatio` | `SetByCaller.Projectile.SpeedRatio` | Ratio of impact speed to initial launch speed (`\|V\| / InitialSpeed`). |
| `SetByCaller_Projectile_PenetrationCount` | `SetByCaller.Projectile.PenetrationCount` | Number of surfaces penetrated prior to or at this impact. |
| `SetByCaller_Projectile_BounceCount` | `SetByCaller.Projectile.BounceCount` | Number of ricochet bounces prior to this impact. |
| `SetByCaller_Projectile_AreaStrength` | `SetByCaller.Projectile.AreaStrength` | Area strength after falloff at the target's closest contact. |
| `SetByCaller_Projectile_SprayStrength` | `SetByCaller.Projectile.SprayStrength` | Per-contact multiplier at the target's depth in the cone. |
| `SetByCaller_Projectile_ExplosionDistanceRatio` | `SetByCaller.Projectile.ExplosionDistanceRatio` | Radial falloff multiplier from `clamp(1 - ClosestPointDist / Radius, 0, 1)`. |

Test-only static tags in `Private/Tests/ProjectileGASTests.cpp`: `Tag_TestSourceTag` (`"Projectile.GASTest.SourceActive"`), `Tag_TestReactionCue` (`"GameplayCue.Projectile.GASTest.Reaction"`), `Tag_TestHeal` (`"Projectile.GASTest.Heal"`).

## Navigation

| Document | When to Read |
|---|---|
| [MAINTENANCE.md](MAINTENANCE.md) | Critical invariants (per-target context cloning, dead-instigator safety, no-cue Damage GE policy), extension playbook, and technical debt status. |

## Quick-Start Commands

Start PowerShell in the host project directory with `UE_ROOT` set to the UE 5.9 installation containing `Engine/`. Run the Editor build first, then choose the commands you need in the same session. These Win64 examples derive target names from the single `.uproject` file in that directory. For custom targets, use the names from the host’s `Source/*.Target.cs` files.

### Build the host Editor

```powershell
if (-not $env:UE_ROOT) { throw 'Set UE_ROOT to your Unreal Engine installation.' }
$projects = @(Get-ChildItem -File -Filter *.uproject)
if ($projects.Count -ne 1) { throw 'Run from the directory containing one .uproject file.' }
$project = $projects[0]
$engine = Join-Path $env:UE_ROOT 'Engine'
$editorTarget = "$($project.BaseName)Editor"
& "$engine\Build\BatchFiles\Build.bat" $editorTarget Win64 Development "-Project=$($project.FullName)" -WaitMutex -FromMsBuild
```

### Run GAS bridge tests

After a successful build, use `GameplayMassProjectile.GAS.` in the Automation window or run the command below. Check the log for a nonzero test count and any failures.

```powershell
& "$engine\Binaries\Win64\UnrealEditor-Cmd.exe" $project.FullName `
    '-ExecCmds=Automation RunTests ^GameplayMassProjectile.GAS.' '-TestExit=Automation Test Queue Empty' `
    -unattended -nopause -nop4 -nosplash -NullRHI -stdout -FullStdOutLogOutput
```

### Package the bridge

Pass the simulation plugin to UAT as a build dependency. Distribute it separately alongside the bridge. The example assumes the plugin folders are directly under `Plugins/`. Adjust the descriptor paths for nested folders. **BuildPlugin clears the destination directory** before packaging, so keep it dedicated to this plugin.

```powershell
$plugins = Join-Path $project.DirectoryName 'Plugins'
$package = Join-Path $project.DirectoryName 'Saved\PackagedPlugins\GameplayMassProjectileGAS'
& "$engine\Build\BatchFiles\RunUAT.bat" BuildPlugin `
    "-Plugin=$plugins\GameplayMassProjectileGAS\GameplayMassProjectileGAS.uplugin" `
    "-Dependencies=$plugins\GameplayMassProjectile\GameplayMassProjectile.uplugin" `
    "-Package=$package" -TargetPlatforms=Win64
```
