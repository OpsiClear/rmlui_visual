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
        self.assertEqual(len(proto["inboundMessages"]), 18)
        self.assertEqual(len(proto["outboundMessages"]), 13)
        self.assertEqual(len(proto["operators"]), 29)
        self.assertEqual(ui["viewKinds"], [
            "collection", "propertyPanel", "log", "viewport3d", "custom", "table", "jobs", "viewport2d",
        ])

    def test_dimensional_message_constant_names(self) -> None:
        self.assertEqual(MODULE.msg_const_name("Viewport2DStateMessage"), "msg_viewport2d_state")
        self.assertEqual(MODULE.py_msg_const_name("Viewport2DInvalidateMessage"), "MSG_VIEWPORT2D_INVALIDATE")


if __name__ == "__main__":
    unittest.main()
