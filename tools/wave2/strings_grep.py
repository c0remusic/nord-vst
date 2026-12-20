"""Grep printable C strings in a firmware image and print them with their load address.

Read-only analysis of the Nord Wave 2 / Stage 4 ARM images (see docs/research/wave2-firmware.md).

    py -3.13 -I tools/wave2/strings_grep.py IMAGE REGEX [--base 0xC0000000] [--min 4]

Every string matching REGEX (Python `re`, case-sensitive) is printed as `address  text`.
"""

from __future__ import annotations

import argparse
import re
import sys
from pathlib import Path

LOAD_BASE = 0xC0000000


def cstrings(data: bytes, minimum: int):
    """Yield `(offset, text)` for every run of printable ASCII ended by NUL."""
    for m in re.finditer(rb"[\x20-\x7e]{%d,}\x00" % minimum, data):
        yield m.start(), m.group()[:-1].decode("ascii")


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("image", type=Path)
    ap.add_argument("regex")
    ap.add_argument("--base", type=lambda s: int(s, 0), default=LOAD_BASE)
    ap.add_argument("--min", type=int, default=4)
    ns = ap.parse_args(argv)
    pat = re.compile(ns.regex)
    data = ns.image.read_bytes()
    hits = 0
    for off, text in cstrings(data, ns.min):
        if pat.search(text):
            print(f"{ns.base + off:#010x}  {text}")
            hits += 1
    print(f"# {hits} strings", file=sys.stderr)
    return 0


if __name__ == "__main__":
    sys.exit(main())
