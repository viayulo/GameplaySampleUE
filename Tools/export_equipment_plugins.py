"""Export UE equipment plugin source with only the selected integrations."""

import argparse
import json
import os
from pathlib import Path
from zipfile import ZIP_DEFLATED, ZipFile


ROOT = Path(__file__).resolve().parents[1]
CORE = "GameplayModularEquipment"
COMMON = "CommonEquipmentComponents"
SKIP = {"Binaries", "Intermediate", "Saved", "DerivedDataCache", ".vs", ".idea",
        "__ExternalActors__", "__ExternalObjects__"}


def selected_plugins(*, gas=False, common=False, ui=False, projectile=False, ai=False):
    """Filter the existing descriptors, preserving module names and load order."""
    disabled_modules = set()
    disabled_plugins = set()
    if not gas:
        disabled_modules.add(CORE + "GAS")
        disabled_plugins.add("GameplayAbilities")
    if not ui:
        disabled_modules.add("CommonEquipmentUI")
        disabled_plugins.add("ModelViewViewModel")

    names = [CORE]
    if common or ui or projectile or ai:
        names.append(COMMON)
    if not (common or ui or projectile):
        disabled_modules.update((COMMON, COMMON + "Editor"))
        disabled_plugins.add("EnhancedInput")
    if not ai:
        disabled_modules.add("CommonEquipmentAI")
        disabled_plugins.update(("StateTree", "GameplayStateTree"))
    if projectile:
        names.append("GameplayMassProjectile")
        if gas:
            names.append("GameplayMassProjectileGAS")
    else:
        disabled_modules.add("CommonEquipmentProjectile")
        disabled_plugins.update(("GameplayMassProjectile", "MassGameplay"))
    if not (gas and projectile):
        disabled_modules.add("CommonEquipmentProjectileGAS")
        disabled_plugins.add("GameplayMassProjectileGAS")

    for name in names:
        path = ROOT / "Plugins" / name / f"{name}.uplugin"
        descriptor = json.loads(path.read_text(encoding="utf-8-sig"))
        for field, disabled in (("Modules", disabled_modules), ("Plugins", disabled_plugins)):
            descriptor[field] = [entry for entry in descriptor[field] if entry["Name"] not in disabled]
        if name == COMMON and not projectile:
            descriptor["Plugins"] = [p for p in descriptor["Plugins"] if p["Name"] != "GameplayAbilities"]
        yield path, descriptor


def write_source(archive, plugins):
    for path, descriptor in plugins:
        archive.writestr(path.relative_to(ROOT).as_posix(), json.dumps(descriptor, indent=4) + "\n")
        for module in descriptor["Modules"]:
            name = module["Name"]
            source = path.parent / "Source" / name
            if not (source / f"{name}.Build.cs").is_file():
                raise FileNotFoundError(f"Missing rules for {name}")
            for directory, folders, files in os.walk(source):
                folders[:] = sorted(set(folders) - SKIP)
                for file in sorted(files):
                    if file.endswith((".h", ".cpp", ".cs", ".inl")):
                        item = Path(directory) / file
                        archive.write(item, item.relative_to(ROOT).as_posix())
        resources = path.parent / "Resources"
        if resources.is_dir() and any(module.get("Type") == "Editor" for module in descriptor["Modules"]):
            for directory, folders, files in os.walk(resources):
                folders[:] = sorted(set(folders) - SKIP)
                for file in sorted(files):
                    if file.endswith((".svg", ".png")):
                        item = Path(directory) / file
                        archive.write(item, item.relative_to(ROOT).as_posix())


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path, help="New .zip file, relative to the current directory")
    parser.add_argument("--dry-run", action="store_true", help="List modules without writing files")
    parser.add_argument("--gas", action="store_true", help="Include GameplayAbilities integration")
    parser.add_argument("--common", action="store_true", help="Include Common components and Enhanced Input")
    parser.add_argument("--ui", action="store_true", help="Include Common components and the MVVM HUD")
    parser.add_argument("--projectile", action="store_true", help="Include Common and Mass projectiles, with the GAS bridge when selected")
    parser.add_argument("--ai", action="store_true", help="Include standalone equipment StateTree nodes")
    args = parser.parse_args()
    if args.output.suffix.lower() != ".zip":
        parser.error("Choose a new .zip file")
    plugins = list(selected_plugins(gas=args.gas, common=args.common, ui=args.ui, projectile=args.projectile, ai=args.ai))
    for path, descriptor in plugins:
        print(path.stem, "includes", ", ".join(m["Name"] for m in descriptor["Modules"]))
    if not args.dry_run:
        with ZipFile(args.output, "x", compression=ZIP_DEFLATED) as archive:
            write_source(archive, plugins)


if __name__ == "__main__":
    main()
