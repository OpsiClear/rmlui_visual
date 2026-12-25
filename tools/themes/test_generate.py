"""Offline coverage for the unified 21-theme generator (19 VS Code + Obsidian + Paper).

Run: python -m unittest discover -s tools/themes -p 'test_*.py'
"""

from pathlib import Path
import unittest

import generate as gen


ROOT = Path(__file__).resolve().parents[2]


class UnifiedThemeGeneratorTests(unittest.TestCase):
    def test_native_themes_and_enum_ordinals_match_spec(self):
        native_themes = gen.read_native_themes(ROOT / "specs/native_themes.json", ROOT)
        self.assertEqual([t.builtin for t in native_themes], ["Obsidian", "Paper"])
        self.assertEqual([t.type for t in native_themes], ["dark", "light"])
        enum_order = gen.read_enum_ordinals(ROOT / "core/model/include/rmlui_visual/color_theme.hpp")
        self.assertEqual(len(enum_order), 21)
        self.assertEqual(enum_order[-2:], ["Obsidian", "Paper"])

    def test_checked_in_outputs_are_byte_identical(self):
        rendered = gen.outputs(ROOT / "core/model/src", ROOT)
        expected_paths = {
            ROOT / "core/model/src/vscode_builtin_themes.cpp",
            ROOT / "core/model/src/native_builtin_themes.cpp",
            ROOT / "web/src/theme/generated/vscodeBuiltinThemes.generated.ts",
        }
        self.assertEqual(set(rendered), expected_paths)
        for path, expected in rendered.items():
            with self.subTest(path=path.relative_to(ROOT).as_posix()):
                self.assertEqual(expected, path.read_text(encoding="utf-8"))

    def test_check_mode_passes(self):
        self.assertEqual(gen.main(["--check"]), 0)


if __name__ == "__main__":
    unittest.main()
