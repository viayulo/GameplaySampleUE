# GameplaySample

A collection of reusable **Unreal Engine** C++ gameplay plugins paired with a playable third-person shooting range demo.

## Plugins

| Plugin | Description | Docs |
| --- | --- | --- |
| `GameplayModularEquipment` | Data-driven modular equipment framework with replicated slots, client prediction/rollback, hierarchical attachments and stat aggregation, tag-based input routing, trigger modes, optional GAS & XR modules, and Iris/PushModel/Generic replication. | [Docs](Plugins/GameplayModularEquipment/Docs/README.md) |
| `CommonEquipmentComponents` | Companion standard components (7 trigger modes, visual actors, animation layers, sound, recoil, spread, resources, cosmetics), Enhanced Input binder, SaveGame loadouts, MVVM HUD (`CommonEquipmentUI`), standalone StateTree AI nodes (`CommonEquipmentAI`), and Mass projectile bridges. | [Docs](Plugins/CommonEquipmentComponents/Docs/README.md) |
| `GameplayMassProjectile` | Standalone Mass-based parallel projectile simulation with ballistics (gravity, drag, ricochet, penetration), sticky attachment, radial detonation, homing guidance, prediction/reconciliation, server lag compensation, and batched NDC/ISM FX. | [Docs](Plugins/GameplayMassProjectile/Docs/README.md) |
| `GameplayMassProjectileGAS` | Optional GAS bridge applying per-target cloned `UGameplayEffect` specs, `SetByCaller` metadata tags, target filtering, and non-replicated `GameplayCue` execution. | [Docs](Plugins/GameplayMassProjectileGAS/Docs/README.md) |

## Playable Demo (`L_TPSRange`)

The default map (`/Game/_Game/Maps/L_TPSRange`) is a World Partition shooting range with hinged target plates and spread pattern boards. Start with the carbine and scattergun, or turn around and walk to the **equipment wall**. Select a slot with **1** or **2**, point at a weapon and press **F** to try the laser rifle, water gun, flamethrower, healing spray, fire pool or poison gas.

The range demonstrates modular equipment, GAS fire, reload and sprint abilities, a Gameplay Cameras shoulder rig with recoil, procedural MetaSounds, Niagara Data Channel bursts and Mass projectiles. See [Range 01](Docs/TPSRange.md) for the [equipment wall](Docs/TPSRange.md#equipment-wall), camera graph, controls and asset locations.

**Controls** · `WASD` move · hold `Left Shift` while moving forward to sprint · `Space` jump · hold `RMB` to aim · tap `Left Shift` while aiming to switch shoulders · `LMB` fire · `B` cycle trigger mode · `R` reload · `1` / `2` switch weapon

## Repository Layout

- `Plugins/` — The four gameplay plugins listed above (each with its own `Docs/` folder).
- `Source/GameplaySample/` — Host game module and TPS range demo actors.
- `Source/GameplaySampleNet/` — Editor-only automation, CQTest multiplayer regression suite, and Iris scale/smoke harnesses.
- `Content/` — TPS range map, demo assets, and sample material function (`MF_EquipmentCamoLayer`).
- `Docs/` — Range demo walkthrough (`TPSRange.md`).
- `Tools/` — PowerShell test/benchmark runners, ownership/export checks, and plugin source exporter.

## Requirements

- **Unreal Engine 5.9** (C++20)
- Visual Studio / MSVC toolchain compatible with UE 5.9
- **Git LFS** (used for `.uasset` and `.umap` files)

## Quick Start

1. Clone the repository and fetch binary assets:
   ```powershell
   git lfs pull
   ```
2. Build the Development Editor target (replace `<UE_ROOT>` and `<REPO_ROOT>` with your local paths):
   ```powershell
   & "<UE_ROOT>\Engine\Build\BatchFiles\Build.bat" GameplaySampleEditor Win64 Development -Project="<REPO_ROOT>\GameplaySample.uproject" -WaitMutex -FromMsBuild
   ```
3. Open `GameplaySample.uproject` in Unreal Engine 5.9 and press **Play** (opens `L_TPSRange` by default).

## Tests & Plugin Export

Run the [automation suites](Plugins/GameplayModularEquipment/Docs/README.md#run-automation-test-suites-equipment) from the repository root after building `GameplaySampleEditor`. Use `-EngineRoot "<UE_ROOT>"` to select an engine installation. Generic replication is the default.

```powershell
# Quick runs all four plugins and the in-memory game tests without starting PIE
.\Tools\RunEquipmentTests.ps1

# Choose plugin tests, game tests or a specific group
.\Tools\RunEquipmentTests.ps1 -Suite Plugins
.\Tools\RunEquipmentTests.ps1 -Suite Game
.\Tools\RunEquipmentTests.ps1 -TestPrefix Equipment.Core.Loadout

# Include multiplayer and the range under both replication drivers
.\Tools\RunEquipmentTests.ps1 -Suite Full -Replication Both

# Python architecture & export matrix checks
python -B Tools/test_equipment_ownership.py
python -B Tools/test_export_equipment_plugins.py
```

To export a trimmed source ZIP containing only selected equipment integrations (leaving this repo unchanged):

```powershell
python Tools/export_equipment_plugins.py Equipment.zip --common --gas [--ui] [--projectile] [--ai]
```

Add `--dry-run` to preview the selected modules without creating the archive.

## License

MIT — see [LICENSE](LICENSE).
