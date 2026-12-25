import io
import itertools
import json
import unittest
from zipfile import ZipFile

from export_equipment_plugins import COMMON, CORE, selected_plugins, write_source


class EquipmentSourceExportTests(unittest.TestCase):
    def test_integration_combinations(self):
        for gas, common, ui, projectile, ai in itertools.product((False, True), repeat=5):
            with self.subTest(gas=gas, common=common, ui=ui, projectile=projectile, ai=ai):
                stream = io.BytesIO()
                options = selected_plugins(gas=gas, common=common, ui=ui, projectile=projectile, ai=ai)
                with ZipFile(stream, "w") as archive:
                    write_source(archive, options)
                with ZipFile(stream) as archive:
                    self.check_archive(archive, gas, common or ui or projectile, ui, projectile, ai)

    def check_archive(self, archive, gas, common, ui, projectile, ai):
        expected = {CORE: ({CORE, CORE + "XR", CORE + "Editor"}, set())}
        if gas:
            expected[CORE][0].add(CORE + "GAS")
            expected[CORE][1].add("GameplayAbilities")
        if common:
            expected[COMMON] = ({COMMON, COMMON + "Editor"}, {CORE, "EnhancedInput"})
        if ai:
            modules, deps = expected.setdefault(COMMON, (set(), {CORE}))
            modules.add("CommonEquipmentAI")
            deps.update(("StateTree", "GameplayStateTree"))
        if ui:
            expected[COMMON][0].add("CommonEquipmentUI")
            expected[COMMON][1].add("ModelViewViewModel")

        if projectile:
            mass = "GameplayMassProjectile"
            expected[mass] = ({mass, mass + "FX", mass + "Editor"}, {"MassGameplay", "Niagara", "DataValidation"})
            expected[COMMON][0].add("CommonEquipmentProjectile")
            expected[COMMON][1].update({mass, "MassGameplay"})
            if gas:
                expected[mass + "GAS"] = ({mass + "GAS"}, {mass, "GameplayAbilities", "MassGameplay"})
                expected[COMMON][0].add("CommonEquipmentProjectileGAS")
                expected[COMMON][1].update({mass + "GAS", "GameplayAbilities"})

        files = archive.namelist()
        self.assertEqual({f.split("/")[1] for f in files}, set(expected))
        expected_icons = {
            CORE: {
                f"Plugins/{CORE}/Resources/Icons/{asset}_{size}.svg"
                for asset in ("EquipmentDefinition", "EquipmentInputRoutingPolicy", "EquipmentLocalSystemPreset")
                for size in (16, 64)
            },
            COMMON: {
                f"Plugins/{COMMON}/Resources/Icons/{asset}_{size}.svg"
                for asset in (
                    "EquipmentInputConfig",
                    "EquipmentRecoilProfile",
                    "EquipmentSpreadProfile",
                    "EquipmentSkinDefinition",
                    "EquipmentCamoDefinition",
                )
                for size in (16, 64)
            },
        }
        for name, (modules, dependencies) in expected.items():
            base = f"Plugins/{name}"
            descriptor = json.loads(archive.read(f"{base}/{name}.uplugin"))
            self.assertEqual({m["Name"] for m in descriptor["Modules"]}, modules)
            self.assertEqual({p["Name"] for p in descriptor["Plugins"] if p["Enabled"]}, dependencies)
            self.assertEqual({f.split("/")[3] for f in files if f.startswith(f"{base}/Source/")}, modules)
            if name in expected_icons:
                exported_resources = {f for f in files if f.startswith(f"{base}/Resources/")}
                has_editor = any(m.get("Type") == "Editor" for m in descriptor["Modules"])
                self.assertEqual(exported_resources, expected_icons[name] if has_editor else set())
            for module in modules:
                folder = f"{base}/Source/{module}/"
                rules = archive.read(folder + module + ".Build.cs").decode()
                self.assertTrue(any(f.startswith(folder) and f.endswith(".cpp") for f in files))
                if module == "CommonEquipmentAI":
                    self.assertTrue(ai)
                    for dependency in ("StateTreeModule", "GameplayStateTreeModule", "AIModule", CORE):
                        self.assertIn(f'"{dependency}"', rules)
                else:
                    self.assertNotIn("StateTree", rules)
                if not common:
                    self.assertNotIn('"EnhancedInput"', rules)
                for enabled, dependency in ((gas, "GameplayAbilities"), (ui, "ModelViewViewModel")):
                    if not enabled:
                        self.assertNotIn(f'"{dependency}"', rules)


if __name__ == "__main__":
    unittest.main()
