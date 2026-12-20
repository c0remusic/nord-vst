"""Decode an ARM `ldrls pc, [pc, rX, lsl #2]` jump table: case value -> handler address.

    py -3.13 -I tools/wave2/jumptable.py IMAGE LDRLS_ADDRESS COUNT [--base BIAS] [--names IDS_TXT]

The table starts at LDRLS_ADDRESS + 8 and has COUNT + 1 entries (the `cmp rX, #COUNT` bound).
`--base` is the value subtracted before the compare (`sub rX, rY, #BASE`), so case k is id BASE + k.
`--names` is the output of param_ids.py; ids are named from it (the last schema listed wins).
Cases sharing the most common target (the default) are folded into one line.
"""

from __future__ import annotations

import argparse
import collections
import struct
import sys
from pathlib import Path

LOAD_BASE = 0xC0000000


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("image", type=Path)
    ap.add_argument("at", type=lambda s: int(s, 0))
    ap.add_argument("count", type=lambda s: int(s, 0))
    ap.add_argument("--base", type=lambda s: int(s, 0), default=0)
    ap.add_argument("--names", type=Path)
    ns = ap.parse_args(argv)
    data = ns.image.read_bytes()
    names: dict[int, str] = {}
    if ns.names:
        for line in ns.names.read_text().splitlines():
            ident, name, *_ = line.split()
            if ident != "?":
                names[int(ident, 16)] = name.replace("Edt_Syn_k", "")
    table = struct.unpack_from(f"<{ns.count + 1}I", data, ns.at + 8 - LOAD_BASE)
    default, _ = collections.Counter(table).most_common(1)[0]
    for k, target in enumerate(table):
        ident = ns.base + k
        if target != default:
            print(f"{ident:#06x} {names.get(ident, '?'):28s} -> {target:#010x}")
    print(f"default -> {default:#010x} ({sum(t == default for t in table)} cases)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
