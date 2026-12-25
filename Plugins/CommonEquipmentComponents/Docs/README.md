# CommonEquipmentComponents

Common adds optional equipment components, seven trigger modes, Enhanced Input, SaveGame loadouts and Global systems for visuals, animation, resource pools, recoil and shot geometry. The full plugin also includes [StateTree equipment nodes](API_AND_CONFIG.md#statetree-equipment-nodes), an MVVM HUD and Mass projectile integrations.

## First-Time Project Setup

Start with the [shared project setup checklist](../../GameplayModularEquipment/Docs/README.md#first-time-project-setup) for installation, Asset Manager scanning and Iris configuration. For the full distribution, install `GameplayModularEquipment`, `CommonEquipmentComponents`, `GameplayMassProjectile` and `GameplayMassProjectileGAS` side by side under `Plugins/` and enable them in your `.uproject`. For staged reloads, add [Equipment Reload Coordinator](../../GameplayModularEquipment/Docs/API_AND_CONFIG.md#reload-commits-and-hud-events) alongside the pawn's Equipment Manager. The full Common distribution uses `EnhancedInput` for input binding and `ModelViewViewModel` for the HUD. For skins and camos, add the [cosmetic Asset Manager rules](API_AND_CONFIG.md#attachment-visuals-and-cosmetics) to `Config/DefaultGame.ini`.

After rebuilding and restarting the editor, open **Content Browser → Add → Equipment**. The stripe beneath each icon shows its section's asset type color.

| Section | Color (sRGB) | Asset types |
| --- | --- | --- |
| Core | Amber `#D28C2D` | Equipment Definition, Equipment Local System Preset |
| Cosmetics | Violet `#C487FF` | Equipment Camo, Equipment Skin |
| Input | Blue `#46AEFF` | Equipment Input Config, Equipment Input Routing Policy |
| Weapon Tuning | Green `#50D288` | Equipment Recoil Profile, Equipment Spread Profile |

## Plugin Metadata & Compatibility

| Property | Value | Source |
| :--- | :--- | :--- |
| Plugin Name | `CommonEquipmentComponents` (`v1.0`) | [CommonEquipmentComponents.uplugin](../CommonEquipmentComponents.uplugin) |
| Category | `Gameplay` | [CommonEquipmentComponents.uplugin](../CommonEquipmentComponents.uplugin) |
| Engine | Unreal Engine 5.9 | [Project setup](#first-time-project-setup) |
| Full plugin dependencies | `GameplayModularEquipment`, `EnhancedInput`, `ModelViewViewModel`, `GameplayMassProjectile`, `GameplayMassProjectileGAS`, `MassGameplay`, `GameplayAbilities`, `StateTree`, `GameplayStateTree` | [CommonEquipmentComponents.uplugin](../CommonEquipmentComponents.uplugin) |
| Content | Optional ADS recoil samples for [rifles](API_AND_CONFIG.md#ads-rifle-sample) and [shotguns](API_AND_CONFIG.md#ads-shotgun-sample) | [CommonEquipmentComponents.uplugin](../CommonEquipmentComponents.uplugin) (`"CanContainContent": true`) |
| Packaging filter | Packaging rules only | [Config/FilterPlugin.ini](../Config/FilterPlugin.ini) |
| Shaders / ThirdParty | None | |

> [!NOTE]
> The base Common runtime and editor modules do not link GAS or MVVM. `CommonEquipmentProjectileGAS` uses GAS and `CommonEquipmentUI` uses MVVM. Ordered Local systems use the definition's **Local System Preset**.

---

## Documentation Index

| Document | Audience & Purpose |
| :--- | :--- |
| [README.md](README.md) | **Start here.** Module overview, directory layout, build/package/test commands. |
| [ARCHITECTURE.md](ARCHITECTURE.md) | **System design.** Module dependency graph, component and system catalog, runtime data flows (visual actor, resource regen, input, MVVM HUD). |
| [API_AND_CONFIG.md](API_AND_CONFIG.md) | **Public surface.** Exported `*_API` types, Blueprint/MVVM `FieldNotify` surface, `MustImplement`/validation rules, and soft asset references. |
| [MAINTENANCE.md](MAINTENANCE.md) | **Safe modification.** Critical invariants, UHT/IWYU rules, HUD widget + ViewModel + Resource + Input extension playbooks. |

---

## Modules Overview

| Module | Type | Loading Phase | Purpose | Build Rules |
| :--- | :--- | :--- | :--- | :--- |
| `CommonEquipmentComponents` | `Runtime` | `Default` | Components and Global systems (`EquipmentActor`, `Animation`, `Metadata`, `Resource`, [camera recoil](API_AND_CONFIG.md#camera-recoil)), `UAnimNotify_EquipmentEvent`, `UEquipmentInputBinderComponent` + `UEquipmentInputConfig`, `UEquipmentLoadoutProvider_SaveGame`, 7 trigger modes. | [CommonEquipmentComponents.Build.cs](../Source/CommonEquipmentComponents/CommonEquipmentComponents.Build.cs) |
| `CommonEquipmentAI` | `Runtime` | `Default` | Slot status, conditions and authority tasks for AI and pawn StateTrees. | [CommonEquipmentAI.Build.cs](../Source/CommonEquipmentAI/CommonEquipmentAI.Build.cs) |
| `CommonEquipmentComponentsEditor` | `Editor` | `Default` | Adds input configs, recoil and spread profiles, skins and camos to **Content Browser → Add → Equipment**, and provides the custom `UEquipmentRecoilProfile` and `UEquipmentSpreadProfile` asset editors (Details + live 2D target/reticle previews and sequence playback). | [CommonEquipmentComponentsEditor.Build.cs](../Source/CommonEquipmentComponentsEditor/CommonEquipmentComponentsEditor.Build.cs) |
| `CommonEquipmentUI` | `Runtime` | `Default` | Unreal Engine built-in `ModelViewViewModel` HUD integration: `FEquipmentComponent_HUD`, `UEquipmentGlobalSystem_HUD`, `UEquipmentHUDSubsystem`, `UEquipmentHUDSlotWidget`, and `UEquipmentHUDViewModel` (Reticle, optional ResourceBar, dual-wielding fields). | [CommonEquipmentUI.Build.cs](../Source/CommonEquipmentUI/CommonEquipmentUI.Build.cs) |
| `CommonEquipmentProjectile` | `Runtime` | `Default` | Mass projectile settings, trace queries and server authorization. | [CommonEquipmentProjectile.Build.cs](../Source/CommonEquipmentProjectile/CommonEquipmentProjectile.Build.cs) |
| `CommonEquipmentProjectileGAS` | `Runtime` | `Default` | Projectile, [continuous laser](API_AND_CONFIG.md#continuous-laser-beams), [water stream](API_AND_CONFIG.md#continuous-ballistic-water-streams) and [cone spray](API_AND_CONFIG.md#continuous-cone-sprays) fire actions with optional gameplay effects. | [CommonEquipmentProjectileGAS.Build.cs](../Source/CommonEquipmentProjectileGAS/CommonEquipmentProjectileGAS.Build.cs) |

---

## Directory Map (`Plugins/CommonEquipmentComponents/`)

```text
CommonEquipmentComponents/
├── CommonEquipmentComponents.uplugin
├── Content/Samples/Recoil/                    # ERP_SampleRifle_ADS and ERP_SampleShotgun_ADS
├── Docs/                                      # Maintenance documentation (this folder)
├── Resources/Icons/                           # 16x16 ClassIcon & 64x64 ClassThumbnail SVGs for Common assets
└── Source/
    ├── CommonEquipmentAI/                     # Standalone StateTree nodes over Core
    ├── CommonEquipmentComponents/             # Standard runtime components (no UMG/MVVM/GAS/StateTree)
    │   ├── CommonEquipmentComponents.Build.cs
    │   ├── Public/
    │   │   ├── Animation/                     # UAnimNotify_EquipmentEvent
    │   │   ├── Components/                    # Visual, resource, muzzle, recoil, spread and sound settings
    │   │   ├── Hands/                         # UEquipmentHandInteractionComponent and reservation types
    │   │   ├── Input/                         # UEquipmentInputBinderComponent, UEquipmentInputConfig
    │   │   ├── Loadout/                       # UEquipmentLoadoutProvider_SaveGame
    │   │   ├── GlobalSystems/                    # Global systems for components and world interaction
    │   │   ├── Recoil/                        # UEquipmentRecoilProfile, FEquipmentRecoilAxis, FEquipmentRecoilRecovery, and UE::Equipment::Recoil::FAxisMotion
    │   │   ├── Spread/                        # UEquipmentSpreadProfile and UE::Equipment::Spread math helpers
    │   │   ├── Trigger/                       # Auto, AutoUnstoppable, Binary, Burst, Charge*, SemiAuto
    │   │   └── CommonEquipment*.h             # Module & LogCommonEquipment
    │   └── Private/                           # Implementations + Tests/CommonTriggerModeTests & *TestTypes.h
    ├── CommonEquipmentComponentsEditor/       # Asset definitions, factories, EditorStyle, custom Recoil/Spread Profile editors and automation tests
    ├── CommonEquipmentProjectile/             # Mass launch authorization and trace settings
    ├── CommonEquipmentProjectileGAS/          # GAS projectile fire action
    └── CommonEquipmentUI/                     # MVVM HUD module (UMG + ModelViewViewModel)
        ├── CommonEquipmentUI.Build.cs
        ├── Public/
        │   ├── Components/                    # FEquipmentComponent_HUD
        │   ├── HUD/                           # HUD slots, subsystem, UEquipmentReticleWidget and reticle style
        │   ├── GlobalSystems/                    # UEquipmentGlobalSystem_HUD
        │   ├── ViewModels/                    # UEquipmentHUDViewModel (FieldNotify)
        │   └── CommonEquipmentUI*.h           # Module & LogCommonEquipmentUI
        └── Private/                           # Implementations + Tests/EquipmentUITests.cpp
```

---

## Quick-Start Build, Package & Test Commands

For a [custom source distribution](../../GameplayModularEquipment/Docs/README.md#select-integrations-for-a-source-distribution), check the modules in your copy of `CommonEquipmentComponents.uplugin`. The base components and editor tools require Core and Enhanced Input. The StateTree nodes need only Core, `StateTree` and `GameplayStateTree`. The HUD and projectile integrations have additional dependencies.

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

### Package the full plugin

Supply each project plugin as a separate build dependency. UAT packages only Common, so distribute its dependencies separately. The example assumes the plugin folders are directly under `Plugins/`. Adjust the descriptor paths for nested folders. **BuildPlugin clears the destination directory** before packaging, so keep it dedicated to this plugin.

```powershell
$plugins = Join-Path $project.DirectoryName 'Plugins'
$package = Join-Path $project.DirectoryName 'Saved\PackagedPlugins\CommonEquipmentComponents'
& "$engine\Build\BatchFiles\RunUAT.bat" BuildPlugin `
    "-Plugin=$plugins\CommonEquipmentComponents\CommonEquipmentComponents.uplugin" `
    "-Dependencies=$plugins\GameplayModularEquipment\GameplayModularEquipment.uplugin" `
    "-Dependencies=$plugins\GameplayMassProjectile\GameplayMassProjectile.uplugin" `
    "-Dependencies=$plugins\GameplayMassProjectileGAS\GameplayMassProjectileGAS.uplugin" `
    "-Package=$package" -TargetPlatforms=Win64
```

### Run equipment tests

After a successful Editor build, use `Equipment.` in the Automation window or run the command below. Check the log for a nonzero test count and any failures.

```powershell
& "$engine\Binaries\Win64\UnrealEditor-Cmd.exe" $project.FullName `
    '-ExecCmds=Automation RunTests ^Equipment.' '-TestExit=Automation Test Queue Empty' `
    -unattended -nopause -nop4 -nosplash -NullRHI -stdout -FullStdOutLogOutput
```

The filter covers Core and all installed equipment integrations. Use `^Equipment.Common.` for Common runtime and HUD tests, `^Equipment.Editor.` for Common editor tests or `^Equipment.AI.` for StateTree tests. Run the [projectile tests](../../GameplayMassProjectile/Docs/README.md#run-projectile-tests) separately when those plugins are installed.

For multiplayer coverage in your project, use the [dedicated server scenarios](../../GameplayModularEquipment/Docs/README.md#dedicated-server-regression-tests) and [separate-process check](../../GameplayModularEquipment/Docs/README.md#separate-process-check). Include [manual and hybrid reloads](API_AND_CONFIG.md#manual-and-hybrid-steps), projectile authorization, recovery after packet loss and transfer of the HUD to a new owner.

Use `Equipment.Common.ModularVisualsAndCosmetics` for inheritance and persistence, `Equipment.Common.DynamicTargets` and `Equipment.Common.AttachmentMeshSwap` for [pawn-mounted gear, shared hidden bones, sockets and material changes](API_AND_CONFIG.md#attachment-visuals-and-cosmetics), `Equipment.Common.SafeMuzzleResolution` for clearance and `Equipment.Common.AttachmentStats` for cadence.

### Automation coverage
- `Equipment.Common.TriggerModes` (`Source/CommonEquipmentComponents/Private/Tests/CommonTriggerModeTests.cpp`)
- `Equipment.Common.Components` (`Source/CommonEquipmentComponents/Private/Tests/CommonTriggerModeTests.cpp`)
- `Equipment.Common.Metadata` (`Source/CommonEquipmentComponents/Private/Tests/CommonTriggerModeTests.cpp`)
- `Equipment.Common.EquipmentActor` (`Source/CommonEquipmentComponents/Private/Tests/CommonTriggerModeTests.cpp`)
- `Equipment.Common.HandInteraction` checks [holding modes and hand reservations](API_AND_CONFIG.md#hand-reservations-and-holding-modes), trigger and reload permissions, attachment restoration, concurrent requests and replicated state application.
- `Equipment.Common.Animation` (`Source/CommonEquipmentComponents/Private/Tests/EquipmentAnimationTests.cpp`) records layer calls for dual wielding, rollback, independent classes and mesh replacement without animation assets.
- `Equipment.Common.Resource` (`Source/CommonEquipmentComponents/Private/Tests/CommonTriggerModeTests.cpp`)
- `Equipment.Common.InputBinder` (`Source/CommonEquipmentComponents/Private/Tests/EquipmentInputBinderTests.cpp`)
- `Equipment.Common.Recoil` (`Source/CommonEquipmentComponents/Private/Tests/EquipmentRecoilTests.cpp`) covers per-shot variation, migration of saved scalar values, camera motion, recovery and counter-input.
- `Equipment.Common.Spread` (`Source/CommonEquipmentComponents/Private/Tests/EquipmentSpreadTests.cpp`) covers the host shot sequence, prediction and accurate shots without Spread.
- `Equipment.Common.Sound.Local` and `Equipment.Common.Sound.Delivery` check [per-stage sound overrides](API_AND_CONFIG.md#trigger-and-shot-sounds) across a weapon and its modifiers.
- `Equipment.Common.UI` (`Source/CommonEquipmentUI/Private/Tests/EquipmentUITests.cpp`)
- `Equipment.Editor.AssetMenu` (`Source/CommonEquipmentComponentsEditor/Private/Tests/EquipmentAssetMenuTests.cpp`) checks the section, asset color, menu stripe, creation, SVG class icon and thumbnail for each of the eight entries.
- `Equipment.Editor.RecoilProfileEditor` (`Source/CommonEquipmentComponentsEditor/Private/Tests/EquipmentRecoilProfileEditorTests.cpp`) checks runtime solver parity, overlapping kicks at 1,200 RPM, slow bursts, recovery timeouts, projection and seeding, burst density sampling and playback, pattern and FPS fitting, wheel zoom, external curve key deletion, and toolkit opening and teardown.
- `Equipment.Editor.SpreadProfileEditor` (`Source/CommonEquipmentComponentsEditor/Private/Tests/EquipmentSpreadProfileEditorTests.cpp`) checks runtime spread math, first-shot bloom, recovery at 700 RPM, curved and instant recovery, slow bursts and timeouts, distance, stance, seed, bounds and 89° projection. It also covers fitting with and without reference cones, wheel zoom, external curve key deletion, the toolbar toggle, Auto Zoom, and toolkit opening and teardown.
