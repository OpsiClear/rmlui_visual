import contextlib
import importlib.util
import io
import json
from pathlib import Path
import re
import sys
import unittest
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parent))

GENERATE_PATH = Path(__file__).resolve().parent / "generate.py"
SPEC = importlib.util.spec_from_file_location("contracts_generate", GENERATE_PATH)
assert SPEC and SPEC.loader
MODULE = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(MODULE)


class ContractGeneratorTests(unittest.TestCase):
    def test_generated_files_match_specs(self) -> None:
        self.assertEqual(MODULE.main(["--check"]), 0)

    def test_check_reports_a_text_that_moved_to_another_part(self) -> None:
        parts = MODULE.sdk_parts(MODULE.ROOT, MODULE.sdk_texts(MODULE.ROOT))
        moved = "Use the arrow keys to browse nodes."
        self.assertIn(moved, parts.web)
        output = io.StringIO()
        with (mock.patch.object(MODULE, "sdk_parts", return_value=parts._replace(web=parts.web - {moved})),
              contextlib.redirect_stderr(output)):
            self.assertEqual(MODULE.main(["--check"]), 1)
        self.assertRegex(output.getvalue(), r"^Stale generated contract files: .*locales\.ts.*\. Run tools/contracts/generate\.py again\.")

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

    def test_framework_settings_are_complete_and_ordered_by_section(self) -> None:
        appearance = MODULE.appearance_settings(
            json.loads((MODULE.SPECS_DIR / "appearance.json").read_text(encoding="utf-8")))
        source = (MODULE.SPECS_DIR / "settings.json").read_text(encoding="utf-8")
        row, hidden = "editor.pinnedRow", "appearance.previousTheme"
        for name, change in {
            "defined in both specs": lambda spec: spec["settings"].update({"appearance.theme": spec["settings"][row]}),
            "neither core nor optional": lambda spec: spec["optional"].remove(row),
            "core and optional": lambda spec: spec["core"].append(row),
            "split section": lambda spec: spec["optional"].insert(0, spec["optional"].pop(spec["optional"].index(row))),
            "unknown field": lambda spec: spec["settings"][row].update({"scope": "user"}),
            "no description": lambda spec: spec["settings"][row].pop("description"),
            "portable field of another setting": lambda spec: spec["settings"][row].update({"portable": "zoom"}),
            "default outside the choices": lambda spec: spec["settings"]["editor.pinnedSizing"].update({"default": "wide"}),
            "hidden, but found by words": lambda spec: spec["settings"][hidden].update({"keywords": "theme"}),
            "hidden without a title": lambda spec: spec["settings"][hidden].pop("title"),
            "hidden by another value": lambda spec: spec["settings"][hidden].update({"hidden": "yes"}),
        }.items():
            spec = json.loads(source)
            change(spec)
            with self.subTest(name), self.assertRaises(ValueError):
                MODULE.framework_settings(appearance, spec)

    def test_message_rows_have_one_text_per_language(self) -> None:
        languages, rows = ["de", "fr"], {"Save": ["Sichern", None]}
        self.assertEqual(MODULE.message_table({"languages": languages, "messages": rows}, languages), rows)
        for spec in (
            {"languages": ["fr", "de"], "messages": rows},
            {"languages": languages, "messages": {"Save": ["Sichern"]}},
            {"languages": languages, "messages": {"Save": ["Sichern", ""]}},
            {"languages": languages, "messages": {"": ["Sichern", None]}},
            {"languages": languages, "messages": rows, "locale": "de"},
        ):
            with self.subTest(spec=spec), self.assertRaises(ValueError):
                MODULE.message_table(spec, languages)

    def test_cpp_literals_keep_every_byte_within_compiler_limits(self) -> None:
        def value(code: str) -> str:
            pieces = re.findall(r'"((?:[^"\\]|\\.)*)"', code)
            self.assertLessEqual(max(len(piece.encode("utf-8")) for piece in pieces), 16380)
            octal = re.compile(rb"\\(?:([0-7]{3})|(.))")
            return b"".join(octal.sub(lambda m: bytes([int(m[1], 8)]) if m[1] else m[2], piece.encode("utf-8"))
                            for piece in pieces).decode("utf-8")

        for text in ['caf\u00e92 "quoted" \\ C:\\123', "Move\x003D view\x00\x00", "\u754c" * 9000]:
            for utf8_source in (False, True):
                with self.subTest(text=text[:20], utf8_source=utf8_source):
                    code = MODULE.cpp_text(text, utf8_source)
                    self.assertEqual(value(code), text)
                    # MSVC warns about a digit after an octal escape.
                    self.assertNotRegex(code.replace(r"\\", ""), r"\\[0-7]{3}[0-9]")

    def test_dimensional_message_constant_names(self) -> None:
        self.assertEqual(MODULE.msg_const_name("Viewport2DStateMessage"), "msg_viewport2d_state")
        self.assertEqual(MODULE.py_msg_const_name("Viewport2DInvalidateMessage"), "MSG_VIEWPORT2D_INVALIDATE")

    def test_builtin_and_native_theme_aliases(self) -> None:
        builtins = json.loads((MODULE.ROOT / "tools/vscode_themes/builtins.json").read_text(encoding="utf-8"))
        native = json.loads((MODULE.SPECS_DIR / "native_themes.json").read_text(encoding="utf-8"))
        by_builtin = {item["builtin"]: item for item in builtins}
        self.assertNotIn("native", by_builtin["Dark2026"])
        self.assertNotIn("native", by_builtin["Light2026"])
        self.assertEqual(by_builtin["HighContrastDark"]["native"], "hc-dark")
        self.assertEqual(by_builtin["HighContrastLight"]["native"], "hc-light")
        self.assertEqual([(item["builtin"], item["native"]) for item in native], [
            ("Obsidian", "dark"),
            ("Paper", "light"),
        ])
        self.assertEqual(
            [item["builtin"] for item in builtins] + [item["builtin"] for item in native],
            json.loads((MODULE.SPECS_DIR / "ui_config.json").read_text(encoding="utf-8"))["builtinThemes"],
        )

    def test_version_header_and_contract_manifest(self) -> None:
        sdk_version, contract_version = MODULE.read_contract_version()
        self.assertEqual(sdk_version, MODULE.read_sdk_version())
        self.assertGreaterEqual(contract_version, 1)
        manifest = json.loads((MODULE.SPECS_DIR / "contract_manifest.json").read_text(encoding="utf-8"))
        self.assertEqual(manifest["sdkVersion"], sdk_version)
        self.assertEqual(manifest["contractVersion"], contract_version)
        self.assertFalse(any("/detail/" in h for h in manifest["publicHeaders"]))
        self.assertIn("folder", manifest["validIcons"])
        self.assertIn("mountWorkbench", manifest["publicWebExports"])
        self.assertIn("workbench.action.showCommands", manifest["builtinWorkbenchActions"])
        for name in ("ui_config", "workbench_manifest", "action_stories", "messages"):
            schema_path = MODULE.SPECS_DIR / "schemas" / f"{name}.schema.json"
            schema = json.loads(schema_path.read_text(encoding="utf-8"))
            self.assertEqual(schema["$schema"], "https://json-schema.org/draft/2020-12/schema")


if __name__ == "__main__":
    unittest.main()
