# GameplayModularEquipment

Data-driven equipment framework for **Unreal Engine 5.9**. It supports predicted slot and wielding transitions, FastArray/PushModel/Iris replication, tag-based input and trigger modes. Definitions combine optional components with ordered Local systems. Global systems integrate the results with the game. The full plugin includes GameplayAbilities (GAS). [Source exports](#select-integrations-for-a-source-distribution) can omit GAS.

## First-Time Project Setup

Use this checklist for a new UE 5.9 project. The settings belong to the **host project**. Apply them once even when using both plugins.

1. **Install the plugins.** Copy `GameplayModularEquipment` into your project's `Plugins/` directory. Add `CommonEquipmentComponents` alongside it for the standard components, input binder and HUD. Enable the installed plugins in your `.uproject`. The full Core distribution depends on `GameplayAbilities`. For the full Common plugin, install `GameplayMassProjectile` and `GameplayMassProjectileGAS` as siblings too. Its [descriptor](../../CommonEquipmentComponents/CommonEquipmentComponents.uplugin) also enables `EnhancedInput`, `ModelViewViewModel`, `MassGameplay`, `StateTree` and `GameplayStateTree`. For a [custom source distribution](#select-integrations-for-a-source-distribution), follow the dependencies in its `.uplugin` files.
2. **Register equipment definitions.** Merge the Asset Manager entry below into `Config/DefaultGame.ini`. If an `EquipmentDefinition` entry already exists, update its scan directories instead of adding a duplicate. The example scans project content under `/Game`.
3. **Choose replication.** To use Iris, enable the `Iris` plugin in the host `.uproject` and merge the `[SystemSettings]` values below into `Config/DefaultEngine.ini`. Keep registered subobject replication enabled on the owning pawn. Projects using generic replication can skip the Iris setup. Only slot roots replicate as equipment subobjects. Attachments are local instances reconstructed from the root's manifest, topology, state and shot tables. The GAS module provides an owner-only [grant registry](API_AND_CONFIG.md#ability-grants).

```ini
; Config/DefaultGame.ini
[/Script/Engine.AssetManagerSettings]
+PrimaryAssetTypesToScan=(PrimaryAssetType="EquipmentDefinition",AssetBaseClass="/Script/GameplayModularEquipment.EquipmentDefinition",bHasBlueprintClasses=False,bIsEditorOnly=False,Directories=((Path="/Game")),SpecificAssets=,Rules=(Priority=-1,ChunkId=-1,bApplyRecursively=True,CookRule=Unknown))
```

```ini
; Config/DefaultEngine.ini
[SystemSettings]
net.IsPushModelEnabled=1
net.SubObjects.DefaultUseSubObjectReplicationList=1
net.Iris.UseIrisReplication=1
InstancedStruct.MaxCachedReplicationStateDescriptors=32
```

4. **Build and verify.** Build your project's Editor target and restart the editor. Check **Content Browser → Add → Equipment → Equipment Definition**. Add `UEquipmentManagerComponent` to your pawn and configure its slots. For staged reloads, add [Equipment Reload Coordinator](API_AND_CONFIG.md#reload-commits-and-hud-events) to the same pawn. For Iris multiplayer, check the server and each client's startup log for `using replication model Iris`. See the [configuration reference](API_AND_CONFIG.md#3-configuration-cvars--native-gameplay-tags) for details.

## Plugin Metadata & Compatibility

| Property | Value | Source |
| :--- | :--- | :--- |
| Plugin Name | `GameplayModularEquipment` (`v1.0`) | [GameplayModularEquipment.uplugin](../GameplayModularEquipment.uplugin) |
| Category | `Gameplay` | [GameplayModularEquipment.uplugin](../GameplayModularEquipment.uplugin) |
| Engine | Unreal Engine 5.9 | [Project setup](#first-time-project-setup) |
| Plugin Dependencies | `GameplayAbilities` | [GameplayModularEquipment.uplugin](../GameplayModularEquipment.uplugin) |
| Content / Shaders / ThirdParty | None (`"CanContainContent": false`) | [GameplayModularEquipment.uplugin](../GameplayModularEquipment.uplugin) |
| Configuration | The host project owns Asset Manager and replication settings. | The plugin's [Config/FilterPlugin.ini](../Config/FilterPlugin.ini) only controls packaging. |

> [!NOTE]
> Core works independently of [CommonEquipmentComponents](../../CommonEquipmentComponents/Docs/README.md). Links to companion plugins assume sibling folders under `Plugins/`. Paths beginning with `Source/` in this guide are relative to the plugin unless they refer to a host target.

---

## Documentation Index

| Document | Audience & Purpose |
| :--- | :--- |
| [README.md](README.md) | **Start here.** Module overview, directory layout, build/package/test commands. |
| [ARCHITECTURE.md](ARCHITECTURE.md) | **System design.** Module dependency graph, strict isolation rules, initialization lifecycle, GC/ownership, replication/RPCs, and runtime data flows. |
| [API_AND_CONFIG.md](API_AND_CONFIG.md) | **Public surface.** Exported `*_API` classes, Blueprint APIs/delegates, CVars, native Gameplay Tags, required host `.ini` config, Editor extensions, and Gameplay Debugger. |
| [MAINTENANCE.md](MAINTENANCE.md) | **Safe modification.** Critical invariants, UHT/Shipping traps, step-by-step extension playbooks, and technical-debt watchpoints. |

---

## Modules Overview

| Module | Type | Loading Phase | Purpose | Build Rules |
| :--- | :--- | :--- | :--- | :--- |
| `GameplayModularEquipment` | `Runtime` | `Default` | Core slot/wielding manager, optional reload coordinator, prediction/rollback, `UEquipmentInstance`, `UEquipmentDefinition`, Local system presets and Global system registry, `UEquipmentActorInterface`, `UEquipmentResourceProviderInterface`, pure-tag input router, Core trigger mode base, loadout/transfer contracts, Gameplay Debugger (`"Equipment"`). | [GameplayModularEquipment.Build.cs](../Source/GameplayModularEquipment/GameplayModularEquipment.Build.cs) |
| `GameplayModularEquipmentEditor` | `Editor` | `Default` | **Add → Equipment** entries for Equipment Definition and Equipment Input Routing Policy, shared asset definition and factory bases, `FEquipmentDefinitionCustomization` and the Equipment Details section. | [GameplayModularEquipmentEditor.Build.cs](../Source/GameplayModularEquipmentEditor/GameplayModularEquipmentEditor.Build.cs) |
| `GameplayModularEquipmentGAS` | `Runtime` | `Default` | `FEquipmentComponent_AbilitySet` + `UEquipmentGlobalSystem_AbilitySet`, `UGameplayAbility_Equipment`, `UGameplayAbility_EquipmentTrigger` + `UAbilityTask_EquipmentTriggerWait`, `UGameplayAbility_EquipmentReload` and scoped `FEquipmentGameplayEffects`. | [GameplayModularEquipmentGAS.Build.cs](../Source/GameplayModularEquipmentGAS/GameplayModularEquipmentGAS.Build.cs) |
| `GameplayModularEquipmentXR` | `Runtime` | `Default` | Optional authority validation, tracked gestures and feedback. No headset SDK dependency. | [GameplayModularEquipmentXR.Build.cs](../Source/GameplayModularEquipmentXR/GameplayModularEquipmentXR.Build.cs) |

---

## Directory Map (`Plugins/GameplayModularEquipment/`)

```text
GameplayModularEquipment/
├── GameplayModularEquipment.uplugin
├── Docs/                                      # Maintenance documentation (this folder)
├── Resources/Icons/                           # 16x16 ClassIcon & 64x64 ClassThumbnail SVGs for Core assets
└── Source/
    ├── GameplayModularEquipment/              # Core Runtime (no GAS, StateTree, or EnhancedInput)
    │   ├── GameplayModularEquipment.Build.cs
    │   ├── Public/
    │   │   ├── Debug/                         # FGameplayDebuggerCategory_Equipment & debug snap types
    │   │   ├── Trigger/                       # Core FEquipmentTriggerMode, Scheduler, TriggerMode_Instant/Safety
    │   │   └── *.h                            # Manager, Instance, Definition, LocalSystem, GlobalSystem, GlobalContext, ActorInterface, ResourceTypes, Loadout, Transfer, Input, Tags
    │   └── Private/
    │       ├── Debug/
    │       ├── Trigger/
    │       ├── Manager/                       # Planning, execution, prediction, lifecycle, input, loadouts and definition loads
    │       ├── Tests/                         # EquipmentCoreTestTypes.h + Core/Input/Trigger/Loadout/Manager Specs
    │       └── *.cpp
    ├── GameplayModularEquipmentEditor/        # Editor-only module
    │   ├── GameplayModularEquipmentEditor.Build.cs
    │   ├── Public/                            # GameplayModularEquipmentEditorModule.h, EquipmentDataAssetEditor.h
    │   └── Private/                           # AssetDefinitions, Factories, DefinitionCustomization, EditorStyle, Module.cpp, Tests/
    ├── GameplayModularEquipmentGAS/           # GAS integration
    │   ├── GameplayModularEquipmentGAS.Build.cs
    │   ├── Public/
    │   │   ├── Abilities/                     # UGameplayAbility_Equipment, UGameplayAbility_EquipmentTrigger, UGameplayAbility_EquipmentReload, TriggerWait task
    │   │   ├── Components/                    # FEquipmentComponent_AbilitySet
    │   │   ├── EquipmentGameplayEffects.h      # Action-scoped cue and effect API
    │   │   └── GlobalSystems/                    # UEquipmentGlobalSystem_AbilitySet
    │   └── Private/                           # Implementations + Tests/EquipmentGASTest*
    └── GameplayModularEquipmentXR/            # Tracked reload adapter and simulated trajectories
```

---

## Quick-Start Build, Package & Test Commands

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

### Build the Shipping target

Use the host's game target to check that editor, automation and Gameplay Debugger code is guarded correctly.

```powershell
& "$engine\Build\BatchFiles\Build.bat" $project.BaseName Win64 Shipping "-Project=$($project.FullName)" -WaitMutex -FromMsBuild
```

### Select integrations for a source distribution

The full descriptors enable all the modules listed in each plugin. For a smaller distribution, start with Core and include only the integrations your project uses. In the distribution copy, keep the `.uplugin` module and plugin lists in sync with the included `Source/` directories and their `.Build.cs` dependencies. Use the same runtime modules on client and server. Check assets for references to omitted modules before cooking.

| Feature | Modules and dependencies |
| --- | --- |
| Core | `GameplayModularEquipment`, `GameplayModularEquipmentXR` and `GameplayModularEquipmentEditor` |
| Gameplay abilities | `GameplayModularEquipmentGAS` and `GameplayAbilities` |
| Standard components | `CommonEquipmentComponents` and `CommonEquipmentComponentsEditor` with `EnhancedInput` |
| [StateTree nodes](../../CommonEquipmentComponents/Docs/API_AND_CONFIG.md#statetree-equipment-nodes) | `CommonEquipmentAI` with `StateTree` and `GameplayStateTree`. This module can use Core without the standard components. |
| HUD | Standard components plus `CommonEquipmentUI` and `ModelViewViewModel` |
| Mass projectiles | Standard components plus `CommonEquipmentProjectile`, `MassGameplay` and the `GameplayMassProjectile` plugin |
| Projectile abilities | Mass projectiles and gameplay abilities plus `CommonEquipmentProjectileGAS` and the `GameplayMassProjectileGAS` plugin |

### Package the full plugin (`RunUAT BuildPlugin`)

The example assumes the plugin folders are directly under `Plugins/`. Adjust the descriptor paths for nested folders. **BuildPlugin clears the destination directory** before packaging, so keep it dedicated to this plugin.

```powershell
$plugins = Join-Path $project.DirectoryName 'Plugins'
$package = Join-Path $project.DirectoryName 'Saved\PackagedPlugins\GameplayModularEquipment'
& "$engine\Build\BatchFiles\RunUAT.bat" BuildPlugin `
    "-Plugin=$plugins\GameplayModularEquipment\GameplayModularEquipment.uplugin" `
    "-Package=$package" -TargetPlatforms=Win64
```

### Run Automation Test Suites (`Equipment.*`)

After a successful Editor build, use `Equipment.` in the Automation window or run the command below. Check the log for a nonzero test count and any failures.

```powershell
& "$engine\Binaries\Win64\UnrealEditor-Cmd.exe" $project.FullName `
    '-ExecCmds=Automation RunTests ^Equipment.' '-TestExit=Automation Test Queue Empty' `
    -unattended -nopause -nop4 -nosplash -NullRHI -stdout -FullStdOutLogOutput
```

The filter includes the installed equipment modules. Use `^Equipment.Core.` for Core alone, `^Equipment.GAS.` for gameplay abilities or `^Equipment.XR.` for tracked reloads. See [Common tests](../../CommonEquipmentComponents/Docs/README.md#run-equipment-tests) for the companion plugin. To include the projectile plugins in the same run, use `^Equipment.+^GameplayMassProjectile.` with both sets of plugins enabled.

Core plugin automation filters and their source files
- `Equipment.Core.Editor.AssetIcons` (`Source/GameplayModularEquipmentEditor/Private/Tests/EquipmentCoreAssetIconTests.cpp`)
- `Equipment.Core.Foundation` (`Source/GameplayModularEquipment/Private/Tests/EquipmentCoreFoundationTests.cpp`)
- `Equipment.Core.Foundation.ComponentOwnership` and `Equipment.Core.LocalSystems.Schedule` (`Source/GameplayModularEquipment/Private/Tests/EquipmentLocalSystemsTests.cpp`)
- `Equipment.Core.Input` & `Equipment.Core.Trigger` (`Source/GameplayModularEquipment/Private/Tests/EquipmentInputAndTriggerTests.cpp`)
- `Equipment.Core.Loadout` (`Source/GameplayModularEquipment/Private/Tests/EquipmentLoadoutTests.cpp`)
- `Equipment.Core.Manager` (`Source/GameplayModularEquipment/Private/Tests/EquipmentManagerTests.cpp`)
- `Equipment.GAS.AttachmentAbilities`, `Equipment.GAS.AbilitySet`, `Equipment.GAS.DualWieldAndCooldowns`, `Equipment.GAS.EquipmentTrigger`, `Equipment.GAS.ResourceAndReload` (`Source/GameplayModularEquipmentGAS/Private/Tests/EquipmentGASTests.cpp`)
- `Equipment.XR.Reload` (`Source/GameplayModularEquipmentXR/Private/Tests/EquipmentReloadTrackingTests.cpp`)
- `Equipment.Core.Attachments` and `Equipment.Core.StatAggregator` (`Source/GameplayModularEquipment/Private/Tests/EquipmentTreeTests.cpp`)
- `Equipment.Core.ModuleInputRouting` (`Source/GameplayModularEquipment/Private/Tests/EquipmentInputAndTriggerTests.cpp`)
- `Equipment.GAS.ActionEffects` (`Source/GameplayModularEquipmentGAS/Private/Tests/EquipmentGameplayEffectsTests.cpp`)

### Dedicated server regression tests

Implement these optional scenarios in your project's editor test module. To exercise replication over a real connection, start a dedicated server and two clients in Play In Editor (PIE). Use one client as the owner and the other as an observer. Run each scenario with the replication models your project supports.

1. Register the same equipment definition in each world and validate it before equipping. Check that both clients receive the pawn, slot, root subobject, topology and component states.
2. For reload tests, add the replicated reload coordinator and configure fire, reload and the HUD to use the same [named magazine](API_AND_CONFIG.md#shot-costs-and-resource-providers). Also test a pawn without the coordinator to check that unrelated actions still work.
3. Exercise prediction with a simulated delay, for example 80 ms each way. To test recovery, drop packets for 300 ms on the owning client during a trigger change or paid shot, or on the server during child replacement. Verify loss on the receiving driver before checking recovery.
4. In a playable map, repeat movement, aiming, shooting, mode selection, reload and weapon switching in standalone and multiplayer. Check the registered hand and stow targets on spawn and after each swap.

Choose scenarios that match your installed modules.

| Scenario | Expected result |
| --- | --- |
| Attach, switch and detach | Both clients resolve the attached module. The owner predicts a switch and recovers the rifle HUD on detach. The dedicated server skips local mesh setup. |
| Replace an active child during packet loss | Consecutive replacements during a packet gap resolve to the final serial. A replacement at the same path does not inherit selection. |
| Override shot feedback with a suppressor | The owner and observer receive one suppressor report and one host dry trigger. Each signal retains its originating node serial. |
| Detach a part that grants an ability | An unmapped spec cannot start. A mapped ability finishes after detachment and the owner drops the retired grant. |
| Apply a child projectile’s fallback effect | A child-originated impact with a fallback effect replicates the slot root as its source to both clients. |
| Launch with an unregistered config | Missing registration refuses a predicted launch without spending rounds. |
| Fire a multi-pellet shot with GAS | An attached part scales projectile speed and both damage specs. The server consumes one credit for eight pellets. |
| Close the ability before launch arrives | A missing launch spawns on the server once, reaches both clients and rejects a late duplicate. |
| Retry projectile authorization | Deferred requests, configuration and pellet mismatches, rollback, prediction ranges and retries preserve the original payment. |
| Deliver impacts before launch acknowledgements | Two issuers submit three 64-pellet shots each. All 384 server impacts reach the owner and observer before delayed launches and acknowledgements. |
| Change trigger mode from a listener | A predicted change listener immediately switches back. The server observes both modes in order, the owner receives the latest acknowledgement and both clients see a later server switch. |
| Change trigger mode during packet loss | The owner predicts safety immediately. Both clients receive the mode, only the owner gets the acknowledgement and a later server switch clears safety on both clients. |
| Replace an item with commands in flight | A replacement with the same definition survives stale remove and unequip RPCs. Only the owner receives the rejection and acknowledgement. The next valid unequip succeeds. |
| Replace a reloading item during predicted stow | The current owner requests reload cancellation once on predicted stow. A stale stow and late insert leave the replacement and remaining reserve intact. The owner clears the reload indicator and both clients reconcile a fresh shot. |
| Reject a shot, then accept the next | Server rejection restores ammo and spread before the next shot. Both clients receive the accepted shot's receipt and the owner HUD stops polling. |
| Drop packets during a paid shot | One predicted debit settles against one server payment. Both clients agree on ammo, spread and receipt. A second request using the reserve tag as a pool ID creates no debit. |
| Interrupt a rifle reload twice before replication | Two interruptions replicate a locked, full rifle. Chamber clears the lock without a second withdrawal. |
| Reject fire during a reload | A rejected predicted shot restores reload playback and the second insert completes. |
| Predict fire with a client-only tag | A tag visible only to the predicting owner allows a local shot. Server refusal restores the ammo display and reload playback, and the final shell loads. |
| Change possession with a child trigger | A child trigger uses the root weapon's rate and ammo. After possession changes, the new owner needs a fresh ASC grant and a new press to fire. |
| Press the trigger on Safety | A Safety press leaves the pending insert active and spends nothing. |
| Fire during an insert loop | One eligible paid shot interrupts the next insert. Both clients observe one interruption and no completion. |
| Overflow the reload history | Coalescing more than 16 transitions delivers one idle sync without old effects. |
| Submit manual and timed interactions | One action inserts the first shell. Both clients see the second action latch before its deadline. A duplicate submission cannot double the debit. |
| Reload a nested magazine | Owner input on a magazine beneath an underbarrel changes only the independent module's pool on both peers. |
| Simulate a tracked reload without rendering | Tracked poses use the same nested source. The server checks hand and object identity, spent shells, grip loss, latch revocation and tracking loss. |
| Insert one round at a time | The owner keeps the reload indicator between inserts. Both clients receive each balance. |
| Cancel a partial reload on the server | Server cancellation clears the owner indicator and a stale deadline leaves the partial magazine unchanged. |
| Change possession between inserts | Possession changes between inserts on the same pawn ASC. The former owner cleans up without sending a cancellation RPC. A late insert spends neither player's reserve. The new owner can start a fresh reload and pays for the final shell. |
| Replace the reserve provider during a reload | Replacing the provider while keeping the controller immediately interrupts the wait, preserves both reserves and clears the owner's reload indicator. |
| Transfer control and HUD ownership | The same item stays equipped while control and reticle registration move to the other client. The new owner's shot reaches both clients. |

### Separate-process check

For a host-level loopback test, run a dedicated server and one owning client in separate headless Editor processes. Register the same weapon definition in each process before replication so that each asset manager resolves it independently. Verify the selected replication model in both startup logs.

- **Server** — Compare three equal batches of paid shots. Start with empty reload history, repeat after an interruption, then repeat with all 16 history entries populated. Verify that firing alone leaves the reload history replication key unchanged. Compare the last two batches for additional traffic per shot. Connection totals include unrelated traffic, and in-memory snapshot size differs from wire size.
- **Client** — Verify the interrupt and reset records, predict a shot and reconcile its receipt and spread. Submit a manual insert and an insert that requires both interaction and elapsed time. Check the receipts and replicated latch, then predict stow and wait for the server acknowledgement.

Check packaged builds, rendered widgets, hand alignment and haptic timing separately.
