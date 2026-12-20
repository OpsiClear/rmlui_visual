# /// script
# requires-python = ">=3.10"
# dependencies = ["fonttools==4.69.1", "brotli==1.2.1"]
# ///
"""Grade the bundled IBM Plex Sans masters and grid-fit web chrome advances.

Usage: uv run tools/typography/generate.py [--check]
"""
import argparse
import sys
from io import BytesIO
from pathlib import Path

from fontTools.fontBuilder import FontBuilder
from fontTools.misc.roundTools import otRound
from fontTools.ttLib import TTFont, newTable
from fontTools.ttLib.tables import otTables
from fontTools.ttLib.tables._g_l_y_f import flagOnCurve
from fontTools.ttLib.tables.TupleVariation import TupleVariation
from fontTools.varLib import builder
from fontTools.varLib.models import normalizeValue

ROOT = Path(__file__).resolve().parents[2]
SOURCE = ROOT / "examples/notes/resources"
OUTPUT = ROOT / "web/src/theme/generated"
REGULAR = SOURCE / "IBMPlexSans-Regular.ttf"
SEMIBOLD = SOURCE / "IBMPlexSans-Semibold.ttf"
# Grade along the masters' weight axis, not by reducing foreground contrast.
# Light-on-dark inset text needs more compensation than muted chrome.
REGULAR_GRADE = -0.83


def grade(font, peer, ratio, variations=None, *, minimum=None):
    if font.getGlyphOrder() != peer.getGlyphOrder() or font["head"].unitsPerEm != peer["head"].unitsPerEm:
        sys.exit("Incompatible screen font masters")
    glyphs, other = font["glyf"], peer["glyf"]
    metrics, other_metrics = font["hmtx"], peer["hmtx"]
    for name in font.getGlyphOrder():
        base, target = glyphs[name], other[name]
        if base.numberOfContours != target.numberOfContours:
            sys.exit(f"{name}: incompatible contour counts")
        if base.isComposite():
            if [c.glyphName for c in base.components] != [c.glyphName for c in target.components]:
                sys.exit(f"{name}: incompatible components")
            continue
        if not base.numberOfContours:
            continue
        if base.endPtsOfContours != target.endPtsOfContours or any(
            (a ^ b) & flagOnCurve for a, b in zip(base.flags, target.flags, strict=True)
        ):
            sys.exit(f"{name}: incompatible outline topology")
        # Align advance centers so changing the ink never changes text layout.
        shift = (other_metrics[name][0] - metrics[name][0]) / 2
        if variations is not None:
            original = base.coordinates.copy()
        for i, (x, y) in enumerate(base.coordinates):
            tx, ty = target.coordinates[i]
            base.coordinates[i] = otRound(x + ratio * (tx - x - shift)), otRound(y + ratio * (ty - y))
        if variations is not None:
            # Use the rounded masters directly; extrapolating the default would amplify rounding errors.
            original -= base.coordinates
            original.extend([(0, 0)] * 4)
            variations[name] = [TupleVariation({"GRAD": (0, 1, 1)}, original)]
            if minimum is not None:
                lighter = minimum[name].coordinates - base.coordinates
                lighter.extend([(0, 0)] * 4)
                variations[name].append(TupleVariation({"GRAD": (-1, -1, 0)}, lighter))

    # Composites retain their original placements and reference the newly graded outlines.
    for name in font.getGlyphOrder():
        glyph = glyphs[name]
        if glyph.numberOfContours:
            glyph.recalcBounds(glyphs)
            metrics[name] = metrics[name][0], glyph.xMin


def screen_axes(font, ratio, variations, *, grid_fit):
    # Zero disables the grid. A power-of-two range gives exact F2DOT14 knots.
    grid = (0, 0, 32)
    fb = FontBuilder(font=font)
    settings = [("GRAD", REGULAR_GRADE, ratio, 0, "Grade")]
    if grid_fit:
        settings.insert(0, ("GRID", *grid, "Pixel grid"))
    fb.setupFvar(settings, [])
    axes = font["fvar"].axes
    records = font["STAT"].table.DesignAxisRecord.Axis
    for axis in axes:
        record = otTables.AxisRecord()
        record.AxisTag = axis.axisTag
        record.AxisNameID = axis.axisNameID
        record.AxisOrdering = len(records)
        records.append(record)

    if not grid_fit:
        fb.setupGvar(variations)
        return

    sizes = range(1, grid[2] + 1)
    supports = [
        {"GRID": tuple(normalizeValue(p, grid) for p in (size - 1, size, size + 1))}
        for size in sizes
    ]
    upem = font["head"].unitsPerEm
    # FreeType applies a 16.16 scale and rounds to 26.6 before pixel fitting.
    scales = [otRound(size * 64 * 65536 / upem) / 65536 for size in sizes]
    rows = []
    for name in font.getGlyphOrder():
        width = font["hmtx"][name][0]
        glyph = font["glyf"][name]
        points = glyph.components if glyph.isComposite() else getattr(glyph, "coordinates", ())
        offsets = [None] * (len(points) + 4)
        tuples = variations.setdefault(name, [])
        row = []
        for size, scale, support in zip(sizes, scales, supports, strict=True):
            pixels = otRound(otRound(width * scale) / 64)
            delta = otRound(pixels * upem / size) - width
            row.append(delta)
            if delta:
                # TrueType instancers use gvar's right phantom point instead of HVAR.
                offsets[-3] = (delta, 0)
                tuples.append(TupleVariation(support, offsets))
        rows.append(row)
    fb.setupGvar(variations)

    regions = builder.buildVarRegionList(supports, [axis.axisTag for axis in axes])
    data = builder.buildVarData(range(len(supports)), rows)
    font["HVAR"] = newTable("HVAR")
    table = font["HVAR"].table = otTables.HVAR()
    table.Version = 0x00010000
    table.VarStore = builder.buildVarStore(regions, [data])
    table.AdvWidthMap = table.LsbMap = table.RsbMap = None


def unhint(font):
    font["glyf"].removeHinting()
    for tag in ("fpgm", "prep", "cvt "):
        del font[tag]
    maxp = font["maxp"]
    maxp.maxZones = 1
    maxp.maxTwilightPoints = maxp.maxStorage = maxp.maxFunctionDefs = 0
    maxp.maxInstructionDefs = maxp.maxStackElements = maxp.maxSizeOfInstructions = 0
    font["gasp"] = newTable("gasp")
    font["gasp"].gaspRange = {65535: 10}


def rename(font, face, license_text):
    family = "Workbench Screen Chrome" if face == "Chrome" else "Workbench Screen"
    style = "Semibold" if face == "Semibold" else "Regular"
    full = f"{family} {style}"
    postscript = f"WorkbenchScreen-{face}"
    names = {1: family if style == "Regular" else full, 2: "Regular", 3: postscript,
             4: full, 6: postscript, 13: license_text, 16: family, 17: style}
    for name_id, text in names.items():
        font["name"].setName(text, name_id, 3, 1, 0x409)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    if not args.check:
        OUTPUT.mkdir(parents=True, exist_ok=True)
    license_text = (SOURCE / "IBMPlexSans-OFL.txt").read_text(encoding="utf-8")

    def generate(face, font, peer, ratio, *, minimum=None):
        variations = None if face == "Semibold" else {}
        grade(font, peer, ratio, variations, minimum=minimum)
        # The retained renderer grid-fits small labels; the inset renderer
        # samples fractional outlines. Preserve Plex hints only for the former.
        if variations is not None:
            screen_axes(font, ratio, variations, grid_fit=face == "Chrome")
        if face != "Chrome":
            unhint(font)
        rename(font, face, license_text)
        font.flavor = "woff2"
        path = OUTPUT / f"WorkbenchScreen-{face}.woff2"
        if args.check:
            expected = BytesIO()
            font.save(expected)
            if not path.is_file() or path.read_bytes() != expected.getbuffer():
                sys.exit(f"{path}: stale or missing; run uv run tools/typography/generate.py")
        else:
            font.save(path)

    with TTFont(SEMIBOLD, recalcTimestamp=False) as semibold:
        with TTFont(REGULAR, recalcTimestamp=False) as regular, TTFont(REGULAR, recalcTimestamp=False) as chrome:
            generate("Regular", regular, semibold, REGULAR_GRADE)
            generate("Chrome", chrome, semibold, -0.29, minimum=regular["glyf"])
        with TTFont(REGULAR) as original:
            generate("Semibold", semibold, original, 0.92)


if __name__ == "__main__":
    main()
