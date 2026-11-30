# /// script
# requires-python = ">=3.10"
# dependencies = ["fonttools>=4.50"]
# ///
"""Builds the embedded Material Symbols subset.

Usage: uv run tools/material_symbols/subset.py <directory>

The directory holds the two files of google/material-design-icons at the pinned commit (see
third_party/material-symbols/README.md): MaterialSymbolsOutlined[FILL,GRAD,opsz,wght].ttf and the matching
.codepoints file. The script writes the static subset and codepoints.txt next to icons.txt.
"""
import subprocess
import sys
import tempfile
from pathlib import Path

STEM = "MaterialSymbolsOutlined[FILL,GRAD,opsz,wght]"
OUT = Path(__file__).resolve().parents[2] / "third_party" / "material-symbols"
AXES = ["FILL=0", "GRAD=0", "opsz=20", "wght=300"]


def read_names(path):
    return [n for n in (line.strip() for line in path.read_text().splitlines()) if n and not n.startswith("#")]


def main(argv):
    if len(argv) != 2:
        sys.exit(__doc__)
    source = Path(argv[1])
    font = source / (STEM + ".ttf")
    table = {}
    for line in (source / (STEM + ".codepoints")).read_text().splitlines():
        name, code = line.split()
        table[name] = int(code, 16)

    names = read_names(OUT / "icons.txt")
    if len(set(names)) != len(names):
        sys.exit("icons.txt has a duplicate name")
    missing = [n for n in names if n not in table]
    if missing:
        sys.exit("Not in the codepoints file: " + ", ".join(missing))

    with tempfile.TemporaryDirectory() as tmp:
        subset = Path(tmp) / "subset.ttf"
        unicodes = ",".join("%04X" % table[n] for n in names)
        subprocess.run([sys.executable, "-m", "fontTools.subset", str(font), "--unicodes=" + unicodes,
                        "--layout-features=", "--no-hinting", "--output-file=" + str(subset)], check=True)
        subprocess.run([sys.executable, "-m", "fontTools.varLib.instancer", str(subset), *AXES, "--static",
                        "--no-recalc-timestamp", "-o", str(OUT / "MaterialSymbolsOutlined-subset.ttf")], check=True)

    (OUT / "codepoints.txt").write_text("".join("%s %04x\n" % (n, table[n]) for n in names), newline="\n")


main(sys.argv)
