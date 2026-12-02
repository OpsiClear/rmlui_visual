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
        self.assertEqual(len(registry), 158)
        self.assertEqual(len(themes), 4)
        self.assertEqual(gen.registry_source(registry), (source / gen.REGISTRY_FILE).read_text(encoding="utf-8"))
        self.assertEqual(gen.themes_source(themes), (source / gen.THEMES_FILE).read_text(encoding="utf-8"))
        for name, text in gen.web_sources(registry, themes).items():
            self.assertEqual(text.encode(), (ROOT / "web/src/theme/generated" / name).read_bytes())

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
