"""Print every C string between two load addresses of a firmware image, in order.

    py -3.13 -I tools/wave2/strings_range.py IMAGE START END [--base 0xC0000000]
"""

from __future__ import annotations

import argparse
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))  # `-I` drops the script directory
from strings_grep import LOAD_BASE, cstrings  # noqa: E402


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("image", type=Path)
    ap.add_argument("start", type=lambda s: int(s, 0))
    ap.add_argument("end", type=lambda s: int(s, 0))
    ap.add_argument("--base", type=lambda s: int(s, 0), default=LOAD_BASE)
    ns = ap.parse_args(argv)
    data = ns.image.read_bytes()
    lo, hi = ns.start - ns.base, ns.end - ns.base
    for off, text in cstrings(data[lo:hi], 2):
        print(f"{ns.start + off:#010x}  {text}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
