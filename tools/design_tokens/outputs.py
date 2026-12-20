"""Shared command-line and byte-exact output handling for the design generators."""

import argparse
from pathlib import Path
import sys


HERE = Path(__file__).resolve().parent
ROOT = HERE.parent.parent


def parser(description):
    parser = argparse.ArgumentParser(description=description)
    parser.add_argument("--check", action="store_true", help="Report stale or missing generated files without writing")
    return parser


def write_or_check(files, check, drift):
    failed = False
    for filename, content in files:
        path = ROOT / filename
        data = content.encode("utf-8")
        if path.is_file() and path.read_bytes() == data:
            continue
        if check:
            print(drift.format(filename), file=sys.stderr)
            failed = True
        else:
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(data)
    return failed
