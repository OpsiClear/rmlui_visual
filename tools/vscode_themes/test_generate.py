"""Offline coverage for both output modes and the generated C++ grammar.

Run: python -m unittest discover -s tools/vscode_themes -p 'test_*.py'
"""

import contextlib
import io
from pathlib import Path
import tempfile
import unittest

import generate as gen


ROOT = Path(__file__).resolve().parents[2]


class GeneratorTests(unittest.TestCase):
    def test_every_emitted_expression_round_trips(self):
        literal = gen.parse_hex("#12345678")
        reference = ("reference", "foreground")
        expressions = [gen.NONE, literal, ("literal", 12, 34, 56, 0.123), reference]
        expressions += [(kind, reference, 0.3) for kind in ("darken", "lighten", "transparent", "opacity")]
        expressions += [
            ("opaque", literal, reference),
            ("one_of", (gen.NONE, literal, reference)),
            ("one_of", ()),
            ("less_prominent", literal, reference, 0.3, 0.6),
            ("if_defined_then_else", "foreground", literal, gen.NONE),
            ("mix", literal, reference, None),
            ("mix", literal, reference, 0.5),
            ("mix", literal, reference, 0.25),
            ("darken", ("lighten", reference, 0.1), -0.2),
        ]
        for expression in expressions:
            with self.subTest(expression=expression):
                self.assertEqual(gen.CppReader(gen.cpp_value(expression)).value(), expression)
        self.assertEqual(gen.CppReader("{}").value(), ())
        self.assertEqual(gen.CppReader("same(no_color())").value(), (gen.NONE,) * 4)
        defaults = (gen.NONE, literal, reference, expressions[-1])
        self.assertEqual(gen.CppReader(gen.cpp_defaults(defaults)).value(), defaults)
        with self.assertRaises(gen.GenerateError):
            gen.CppReader("unknown(no_color())").value()

    def test_checked_in_cpp_round_trip_is_byte_identical(self):
        source = ROOT / "core/model/src"
        registry, themes = gen.load_cpp(source)
        self.assertFalse(set(gen.read_ids(gen.IDS)).difference(registry))
        for defaults in registry.values():
            for value in defaults:
                self.assertFalse(gen.references(value).difference(registry))
        self.assertEqual(len(themes), 19)
        self.assertEqual(gen.registry_source(registry), (source / gen.REGISTRY_FILE).read_text(encoding="utf-8"))
        # vscode_builtin_themes.cpp holds all 21 themes (19 VS Code + Obsidian + Paper) and is owned by tools/themes/generate.py.
        for name, text in gen.web_sources(registry, themes).items():
            self.assertEqual(text.encode(), (ROOT / "web/src/theme/generated" / name).read_bytes())

    def test_package_labels_inheritance_and_manifest_coverage(self):
        specs = [gen.Builtin("Child", "child", "theme-example", "Child"),
                 gen.Builtin("Parent", "parent", "theme-example", "Parent")]
        files = {
            "LICENSE.txt": gen.LICENSE.read_text(encoding="utf-8"),
            "extensions/theme-example/package.json": """{
                "name": "theme-example", "publisher": "vscode", "license": "MIT",
                "contributes": {"themes": [
                    {"id": "Parent", "path": "./themes/base.json", "label": "Original"},
                    {"id": "Child", "path": "./themes/nested/child.json", "label": "%label%", "uiTheme": "vs"}
                ]}
            }""",
            "extensions/theme-example/package.nls.json": '{"label": "Localized"}',
            "extensions/theme-example/themes/base.json": '{"colors": {"x": "#123", "y": "#456"}}',
            "extensions/theme-example/themes/nested/child.json": """{
                "include": "../base.json", // A contribution may itself be an include.
                "colors": {"y": "default", "z": "#0008",}
            }""",
        }
        child, parent = gen.load_themes(files.__getitem__, specs)
        self.assertEqual((child.label, child.type), ("Localized", "Light"))
        self.assertEqual(child.colors, {"x": gen.parse_hex("#123"), "z": gen.parse_hex("#0008")})
        self.assertEqual(parent.colors["y"], gen.parse_hex("#456"))
        with self.assertRaisesRegex(gen.GenerateError, "omits themes: Parent"):
            gen.load_themes(files.__getitem__, specs[:1])
        manifest = "extensions/theme-example/package.json"
        files[manifest] = files[manifest].replace('"MIT"', '"Other"')
        with self.assertRaisesRegex(gen.GenerateError, "MIT"):
            gen.load_themes(files.__getitem__, specs)
        files["LICENSE.txt"] = "Changed"
        with self.assertRaisesRegex(gen.GenerateError, "LICENSE.txt differs"):
            gen.load_themes(files.__getitem__, specs)

    def test_check_reports_all_drift_and_never_writes(self):
        source = ROOT / "core/model/src"
        with tempfile.TemporaryDirectory() as directory:
            output = Path(directory)
            args = ["--from-cpp", str(source), "--web-output", str(output)]
            with contextlib.redirect_stdout(io.StringIO()):
                self.assertEqual(gen.main(args), 0)
                self.assertEqual(gen.main(args + ["--check"]), 0)
                paths = sorted(output.iterdir())
                original = paths[0].read_bytes()
                paths[0].write_bytes(original + b"// drift\n")
                paths[1].unlink()
                error = io.StringIO()
                with contextlib.redirect_stderr(error):
                    self.assertEqual(gen.main(args + ["--check"]), 1)
                for path in paths:
                    self.assertIn(path.name, error.getvalue())
                self.assertEqual(paths[0].read_bytes(), original + b"// drift\n")
                self.assertFalse(paths[1].exists())
                self.assertEqual(gen.main(args), 0)
                self.assertEqual(gen.main(args + ["--check"]), 0)


if __name__ == "__main__":
    unittest.main()
