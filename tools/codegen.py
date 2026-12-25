# /// script
# requires-python = ">=3.10"
# dependencies = []
# ///
"""Run rmlui_visual code generators in dependency order.

Stages:
  0. Independent generators: design_tokens, data_types, themes, (and optional styles).
  1. Contract manifest & bindings: tools/contracts/generate.py.
  2. Derived design_rules profile: uv run tools/design_rules/generate_profile.py.

Usage:
  python tools/codegen.py           # regenerate all outputs
  python tools/codegen.py --check   # verify all outputs are up to date
"""

from __future__ import annotations

import argparse
from pathlib import Path
import subprocess
import sys


ROOT = Path(__file__).resolve().parent.parent


def stage_commands(check: bool) -> list[tuple[str, list[list[str]]]]:
    py = sys.executable
    flag = ["--check"] if check else []

    stage0: list[list[str]] = [
        [py, "tools/design_tokens/generate.py", *flag],
        [py, "tools/design_tokens/contrast_roles_gen.py", *flag],
        [py, "tools/contracts/ux_contracts_gen.py", *flag],
        [py, "tools/data_types/generate.py", *flag],
    ]
    themes_gen = ROOT / "tools/themes/generate.py"
    if themes_gen.is_file():
        stage0.append([py, "tools/themes/generate.py", *flag])
    else:
        stage0.append([
            py,
            "tools/vscode_themes/generate.py",
            "--from-cpp",
            "core/model/src",
            "--web-output",
            "web/src/theme/generated",
            *flag,
        ])
    styles_gen = ROOT / "tools/styles/generate.py"
    if styles_gen.is_file():
        stage0.append([py, "tools/styles/generate.py", *flag])

    stage1: list[list[str]] = [
        [py, "tools/contracts/generate.py", *flag],
    ]
    stage2: list[list[str]] = [
        ["uv", "run", "tools/design_rules/generate_profile.py", *flag],
    ]
    return [
        ("stage 0 (base generators)", stage0),
        ("stage 1 (contracts)", stage1),
        ("stage 2 (design_rules profile)", stage2),
    ]


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true", help="Verify generated files without writing.")
    args = parser.parse_args(argv)

    failed = False
    for label, cmds in stage_commands(args.check):
        for cmd in cmds:
            result = subprocess.run(cmd, cwd=ROOT)
            if result.returncode != 0:
                print(f"codegen failed in {label}: {' '.join(cmd)}", file=sys.stderr)
                failed = True
                if not args.check:
                    return result.returncode
    return 1 if failed else 0


if __name__ == "__main__":
    raise SystemExit(main())
