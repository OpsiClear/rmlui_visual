"""Run: uv run --with fonttools --with brotli python -m unittest discover -s tools/typography"""

import unittest

from fontTools.ttLib import TTFont
from fontTools.varLib.instancer import instantiateVariableFont

import generate as gen


class ChromeTest(unittest.TestCase):
    def setUp(self):
        self.chrome = TTFont(gen.OUTPUT / "WorkbenchScreen-Chrome.woff2")
        self.addCleanup(self.chrome.close)

    def test_native_advances_across_grades(self):
        cmap = self.chrome.getBestCmap()
        upem = self.chrome["head"].unitsPerEm
        for size, label, expected in ((11, "PROJECT", 47), (12, "Annotations (0)", 84), (13, "Image (#1)", 65)):
            for grade in ({}, {"GRAD": -0.83}, {"GRAD": -0.56}, {"GRAD": 0}):
                location = {"GRID": size, **grade}
                with self.subTest(label=label, location=location):
                    glyphs = self.chrome.getGlyphSet(location=location)
                    total = 0
                    for char in label:
                        scaled = glyphs[cmap[ord(char)]].width * size
                        pixels = round(scaled / upem)
                        # HVAR stores whole design units, not fractional pixels.
                        self.assertLessEqual(abs(scaled - pixels * upem), size / 2, char)
                        total += pixels
                    self.assertEqual(total, expected)

    def test_grid_preserves_both_grade_masters(self):
        axis = next(axis for axis in self.chrome["fvar"].axes if axis.axisTag == "GRAD")
        self.assertAlmostEqual(axis.minValue, -0.83, delta=1 / 65536)
        self.assertAlmostEqual(axis.defaultValue, -0.29, delta=1 / 65536)
        self.assertEqual(axis.maxValue, 0)
        grid = self.chrome.getGlyphSet(location={"GRID": 13})
        for grade, path in ((-0.83, gen.OUTPUT / "WorkbenchScreen-Regular.woff2"), (0, gen.REGULAR)):
            with TTFont(path) as master:
                instance = instantiateVariableFont(self.chrome, {"GRID": 13, "GRAD": grade})
                original, fitted = master["glyf"], instance["glyf"]
                for name, (width, bearing) in master["hmtx"].metrics.items():
                    with self.subTest(grade=grade, glyph=name):
                        self.assertEqual(self.chrome["hmtx"][name][0], width)
                        self.assertEqual(instance["hmtx"][name], (grid[name].width, bearing))
                        self.assertEqual(fitted[name].getCoordinates(fitted)[0], original[name].getCoordinates(original)[0])


if __name__ == "__main__":
    unittest.main()
