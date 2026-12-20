import importlib.util
import json
from pathlib import Path
import unittest


GENERATE_PATH = Path(__file__).resolve().parent / "generate.py"
SPEC = importlib.util.spec_from_file_location("contracts_generate", GENERATE_PATH)
assert SPEC and SPEC.loader
MODULE = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(MODULE)


class ContractGeneratorTests(unittest.TestCase):
    def test_generated_files_match_specs(self) -> None:
        self.assertEqual(MODULE.main(["--check"]), 0)

    def test_specs_have_unique_entries(self) -> None:
        proto = json.loads((MODULE.SPECS_DIR / "protocol.json").read_text(encoding="utf-8"))
        ui = json.loads((MODULE.SPECS_DIR / "ui_config.json").read_text(encoding="utf-8"))
        for key, items in proto.items():
            self.assertEqual(len(items), len(set(items)), f"Duplicate entries in protocol.json:{key}")
        for key, items in ui.items():
            if isinstance(items, list):
                self.assertEqual(len(items), len(set(items)), f"Duplicate entries in ui_config.json:{key}")
        # The live workbench needs both command availability and its context after reconnect.
        self.assertLessEqual(
            {"WorkbenchConfigMessage", "ActionStateSnapshotMessage", "ContextKeysSnapshotMessage"},
            set(proto["inboundMessages"]),
        )
        self.assertIn("WorkbenchAgentCommandMessage", proto["outboundMessages"])
        self.assertIn("AgentSnapshotMessage", proto["inboundMessages"])
        self.assertEqual(len(proto["operators"]), 29)
        self.assertEqual(ui["viewKinds"], [
            "collection", "propertyPanel", "log", "viewport3d", "custom", "table", "jobs", "viewport2d",
        ])

    def test_appearance_ids_cannot_collide_or_shadow_each_other(self) -> None:
        with self.assertRaisesRegex(ValueError, "Duplicate"):
            json.loads('{"appearance.scale": {}, "appearance.scale": {}}', object_pairs_hook=MODULE.unique_fields)
        spec = json.loads((MODULE.SPECS_DIR / "appearance.json").read_text(encoding="utf-8"))
        spec["settings"]["host.scale"] = spec["settings"].pop("appearance.scale")
        with self.assertRaisesRegex(ValueError, "IDs"):
            MODULE.appearance_settings(spec)

    def test_rejects_unrepresentable_appearance_options(self) -> None:
        source = (MODULE.SPECS_DIR / "appearance.json").read_text(encoding="utf-8")
        for key, changes in [
            ("appearance.theme", {"highContrast": ["system"]}),
            ("appearance.density", {"id": "appearance.scale"}),
            ("appearance.density", {"default": "narrow"}),
            ("appearance.scale", {"range": {"minimum": 1, "maximum": 3, "step": 0.25}}),
            ("appearance.scale", {"choices": [0.8, 1, 0.9]}),
            ("appearance.textSize", {"choices": [1, 1.001]}),
            ("appearance.textSize", {"choices": [1, 1]}),
            ("accessibility.signals", {"default": 0}),
            ("accessibility.reducedMotion", {"choices": [False]}),
        ]:
            with self.subTest(key=key, changes=changes), self.assertRaises(ValueError):
                spec = json.loads(source)
                spec["settings"][key].update(changes)
                MODULE.appearance_settings(spec)

    def test_dimensional_message_constant_names(self) -> None:
        self.assertEqual(MODULE.msg_const_name("Viewport2DStateMessage"), "msg_viewport2d_state")
        self.assertEqual(MODULE.py_msg_const_name("Viewport2DInvalidateMessage"), "MSG_VIEWPORT2D_INVALIDATE")


if __name__ == "__main__":
    unittest.main()
