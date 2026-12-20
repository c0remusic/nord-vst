"""Where does a code window of one SHARC core image reappear in another core image?

Flat SRAM images from nd-matrix-1's `ns4_dsp_ldr.py --sram` are indexed by `2 * short-word
address`. The window [START, END) (short-word addresses) of image A is cut into 12-byte chunks
(stride 2 bytes = one 16-bit parcel); each chunk found in B votes for the offset
`B position - A position`. The best offsets are printed with their vote counts; a routine that
survived with moved addresses shows one dominant offset with many votes.

    py -3.13 -I tools/wave2/sharc_window.py A_SRAM B_SRAM START END [--top 5]
"""

from __future__ import annotations

import argparse
import collections
import sys
from pathlib import Path


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("a", type=Path)
    ap.add_argument("b", type=Path)
    ap.add_argument("start", type=lambda s: int(s, 0))
    ap.add_argument("end", type=lambda s: int(s, 0))
    ap.add_argument("--top", type=int, default=5)
    ap.add_argument("--chunk", type=int, default=12)
    ns = ap.parse_args(argv)
    a, b = ns.a.read_bytes(), ns.b.read_bytes()
    where: dict[bytes, list[int]] = collections.defaultdict(list)
    for i in range(0, len(b) - ns.chunk, 2):
        c = b[i: i + ns.chunk]
        if c.strip(b"\0"):
            where[c].append(i)
    votes: collections.Counter[int] = collections.Counter()
    chunks = 0
    for i in range(2 * ns.start, 2 * ns.end - ns.chunk, 2):
        c = a[i: i + ns.chunk]
        if not c.strip(b"\0"):
            continue
        chunks += 1
        hits = where.get(c, [])
        if len(hits) <= 4:  # ignore chunks that are everywhere
            for h in hits:
                votes[h - i] += 1
    print(f"{chunks} chunks in A [{ns.start:#x}, {ns.end:#x})")
    for off, n in votes.most_common(ns.top):
        sw = off // 2
        print(f"  offset {sw:+#x} short words: {n} votes -> B [{ns.start + sw:#x}, {ns.end + sw:#x})")
    return 0


if __name__ == "__main__":
    sys.exit(main())
