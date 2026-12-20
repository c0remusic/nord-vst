"""Find data tables that list parameter ids: runs of records where one field steps through a given
id sequence at a constant stride (bytes, halfwords or words).

    py -3.13 -I tools/wave2/id_tables.py IMAGE 0xAF 0xB0 0xB1 0xB2 0xB3 [--max-stride 64]

For each element size (1, 2, 4) and stride, prints every position where the ids appear in order,
`stride` bytes apart, with the load address of the first one.
"""

from __future__ import annotations

import argparse
import sys
from pathlib import Path

LOAD_BASE = 0xC0000000


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("image", type=Path)
    ap.add_argument("ids", nargs="+", type=lambda s: int(s, 0))
    ap.add_argument("--max-stride", type=int, default=64)
    ns = ap.parse_args(argv)
    data = ns.image.read_bytes()
    for size in (1, 2, 4):
        first = ns.ids[0].to_bytes(size, "little")
        pos = data.find(first)
        while pos >= 0:
            if pos % size == 0:
                for stride in range(size, ns.max_stride + 1, size):
                    ok = all(
                        data[pos + k * stride: pos + k * stride + size] == v.to_bytes(size, "little")
                        for k, v in enumerate(ns.ids)
                    )
                    if ok:
                        print(f"size {size} stride {stride:3d} at {LOAD_BASE + pos:#010x}")
            pos = data.find(first, pos + 1)
    return 0


if __name__ == "__main__":
    sys.exit(main())
