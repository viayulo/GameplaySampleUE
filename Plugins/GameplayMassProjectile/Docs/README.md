# GameplayMassProjectile

Standalone, weapon-agnostic, Mass-based projectile simulation plugin. Provides high-throughput parallel flight simulation, ballistics (gravity, drag, ricochet, penetration), sticky attachment, radial detonation, homing guidance, client-side prediction & reconciliation, server-side lag compensation, batched Niagara Data Channel (NDC) / Instanced Static Mesh (ISM) FX rendering, and Editor validation/authoring tools.

Copy `GameplayMassProjectile` into the host project's `Plugins/` directory and enable it in the `.uproject`. Keep `Content/Samples/` for the editor tests that load the sample configs, FX and map. For Gameplay Ability System integration, install the optional [GAS bridge](../../GameplayMassProjectileGAS/Docs/README.md) alongside it.

In the Content Browser, open **Add → Gameplay** and select **Projectile Config** in the **Projectile** section. Rename `P_New` and open **Details → Entity Config → Config → Traits**. The factory adds **Projectile Core** for you. Set **Core Config → Initial Speed**, then assign the asset to **Projectile Launcher → Details → Projectile → Launcher → Default Config**.

Use **Start Beam** and **Stop Beam** on the launcher for a [continuous laser](API_AND_CONFIG.md#continuous-laser-beams), [ballistic water stream](API_AND_CONFIG.md#continuous-ballistic-water-streams) or [continuous cone spray](API_AND_CONFIG.md#continuous-cone-sprays). Each includes a native visual.

Add [Projectile Area Effect](API_AND_CONFIG.md#persistent-area-effects) to a projectile config to leave a fire pool or gas cloud on impact, detonation or expiry.

For [Global Niagara Data Channels](API_AND_CONFIG.md#global-niagara-data-channels), set **Body NDC System** or **Trail NDC System** on **Projectile FX**. The first write starts the reader in each world, so you can use the config across maps without placing Niagara actors.

## Metadata & Dependencies

From `GameplayMassProjectile.uplugin` (`FileVersion: 3`, `VersionName: 1.0`, `CanContainContent: true`):

- **Required Plugins:** `MassGameplay`, `Niagara`, `DataValidation`

### Modules

| Module | Type | LoadingPhase | Purpose |
|---|---|---|---|
| `GameplayMassProjectile` | `Runtime` | `Default` | Core Mass traits, fragments, simulation/outcome/detonation/dispatch/net/lag-comp processors, `UProjectileWorldSubsystem`, launcher & lag-comp components, networking (`UProjectileNetComponent`, `AProjectileNetManager`, `UProjectileNetConfigRegistry`), GameplayDebugger category. |
| `GameplayMassProjectileFX` | `Runtime` | `Default` | Client/Standalone FX layer: `UProjectileFXTrait`, `UProjectileFXRegistry` (NDC writers + pooled ISM components), `UProjectileNDCFlushProcessor`, `UProjectileISMSyncProcessor`. |
| `GameplayMassProjectileEditor` | `Editor` | `Default` | Projectile Config asset definition, factory and icons, `UProjectileConfigValidator`, `UProjectileEditorToolsLibrary`, `mp.Editor.*` console commands, sample generation and validation. |

## Directory Map

Relative to `Plugins/GameplayMassProjectile/`:

| Path | Contents |
|---|---|
| `GameplayMassProjectile.uplugin` | Plugin manifest, module declarations, plugin dependencies. |
| `Config/FilterPlugin.ini` | Packaging filter rules for `RunUAT BuildPlugin` (default template comments only). |
| `Content/Python/generate_sample_content.py` | Editor Python script for sample content generation (invoked alongside Editor tooling). |
| `Content/Samples/Configs/` | Projectile Config presets for `P_Simple`, `P_Ballistic`, `P_RicochetPenetration`, `P_StickyExplosive`, `P_GuidedMissile` and `P_FXShowcase`. |
| `Resources/Icons/` | Projectile Config SVG class icon (16×16) and thumbnail (64×64). |
| `Content/Samples/FX/` | 3 NDC assets (`NDC_Projectile_Body.uasset`, `NDC_Projectile_Impact.uasset`, `NDC_Projectile_Trail.uasset`) and `NS_Projectile_Sample.uasset`. |
| `Content/Samples/Maps/` | `L_ProjectileTestRange.umap` test range map. |
| `Source/GameplayMassProjectile/` | Core runtime module (`Public/`, `Private/`, `Private/Processors/`, `Private/Tests/`). |
| `Source/GameplayMassProjectileFX/` | FX runtime module (`Public/`, `Public/Processors/`, `Private/`, `Private/Processors/`, `Private/Tests/`). |
| `Source/GameplayMassProjectileEditor/` | Editor module (`Public/`, `Private/`, `Private/Tests/`). |
| `Docs/` | This documentation set. |

> **Binary assets note:** `.uasset` and `.umap` internals under `Content/Samples/` cannot be inspected directly from text tools; open them in **Unreal Editor** to inspect authored trait values, NDC variable layouts, Niagara emitters, and level layout.

## Documentation Index

| Document | When to Read |
|---|---|
| [ARCHITECTURE.md](ARCHITECTURE.md) | Understand module dependencies, Mass processor execution order, GC/context-pool ownership, threading rules, networking RPCs, and lag compensation flow. |
| [API_AND_CONFIG.md](API_AND_CONFIG.md) | Look up exported C++ APIs, Blueprint nodes/delegates/interfaces, `UProjectileNetConfigRegistry` (`UDeveloperSettings`), CVars, Editor console commands, and asset paths. |
| [MAINTENANCE.md](MAINTENANCE.md) | Check critical invariants before editing, follow step-by-step extension playbooks (traits, processors, BP nodes, CVars, tests), and review technical debt status. |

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

### Run projectile tests

After a successful build, use `GameplayMassProjectile.` in the Automation window or run the command below. The filter includes runtime, FX and editor tests, plus GAS tests when the bridge is enabled. Check the log for a nonzero test count and any failures.

```powershell
& "$engine\Binaries\Win64\UnrealEditor-Cmd.exe" $project.FullName `
    '-ExecCmds=Automation RunTests ^GameplayMassProjectile.' '-TestExit=Automation Test Queue Empty' `
    -unattended -nopause -nop4 -nosplash -NullRHI -stdout -FullStdOutLogOutput
```

Replace `-NullRHI` with `-RenderOffscreen` to run `GameplayMassProjectile.Editor.GlobalNDCSystem` and the pixel tests `GameplayMassProjectile.Beam.VisibleSegment`, `GameplayMassProjectile.Water.VisibleArc`, `GameplayMassProjectile.Spray.VisibleCone` and `GameplayMassProjectile.Area.VisiblePoolAndCloud`.

### Package the plugin

The example assumes the plugin folders are directly under `Plugins/`. Adjust the descriptor paths for nested folders. **BuildPlugin clears the destination directory** before packaging, so keep it dedicated to this plugin.

```powershell
$plugins = Join-Path $project.DirectoryName 'Plugins'
$package = Join-Path $project.DirectoryName 'Saved\PackagedPlugins\GameplayMassProjectile'
& "$engine\Build\BatchFiles\RunUAT.bat" BuildPlugin `
    "-Plugin=$plugins\GameplayMassProjectile\GameplayMassProjectile.uplugin" `
    "-Package=$package" -TargetPlatforms=Win64
```
