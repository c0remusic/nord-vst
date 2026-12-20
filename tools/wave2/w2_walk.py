"""Run the arpeggiator note walk of the Stage 4 and of the Wave 2 and diff them.

The walk picks, at arp step `s`, which entry of the note pool plays. Located by reading the listing
(docs/research/wave2-firmware.md section 1.5):

| field (byte offset in the walk object) | Stage 4 `0xC01DC280` | Wave 2 `0xC012936C` |
|---|---|---|
| direction code (0 UP, 1 DOWN, 2 UP/DOWN, 3 DOWN/UP, 4 RANDOM) | +0x20 | +0x1C |
| mode (0 Arp, else Poly / Gate: all notes of a step)          | +0x28 | +0x24 |
| zig zag (1 = on)                                              | +0x2C | +0x28 |
| step counter                                                  | +0x40 | +0x38 |
| held notes `n`                                                | +0x844 | +0x63C |
| whole octaves `o`                                             | +0x848 | +0x640 |
| notes of the partial octave `p`                               | +0x84C | +0x644 |
| RANDOM state: LCG word / Galois LFSR word (both 0x12345678 in the image) | 0xC052B8B8 / 0xC053B608 | 0xC03AE9D8 / 0xC03AE9C4 |

Pool size `N = n * (o + 1) + min(n, p)`. Output `out[0]` = pool index (Arp mode) or the list
`out[0..k)` (other modes), `out[0x200 / 4]` = 1 (Arp) or `k`; 0 = nothing plays.

    uv run --no-project --python 3.13 --with unicorn python -I tools/wave2/w2_walk.py \
        NS4_CODE W2_CODE [--selftest] [--json OUT]

`--selftest` runs the Wave 2 with the zig zag flag inverted: the diff must report differences.
"""

from __future__ import annotations

import argparse
import json
import sys
from dataclasses import dataclass
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))  # `-I` drops the script directory
from w2emu import SCRATCH, Emu  # noqa: E402

SEED = 0x12345678


@dataclass(frozen=True)
class Walk:
    name: str
    entry: int
    direction: int
    mode: int
    zigzag: int
    step: int
    count: int
    octaves: int
    partial: int
    lcg: int
    lfsr: int


NS4 = Walk("Stage 4", 0xC01DC280, 0x20, 0x28, 0x2C, 0x40, 0x844, 0x848, 0x84C, 0xC052B8B8, 0xC053B608)
W2 = Walk("Wave 2", 0xC012936C, 0x1C, 0x24, 0x28, 0x38, 0x63C, 0x640, 0x644, 0xC03AE9D8, 0xC03AE9C4)

OBJ = SCRATCH + 0x8000
OUT = SCRATCH + 0xA000
DIRECTIONS = {0: "UP", 1: "DOWN", 2: "UP/DOWN", 3: "DOWN/UP", 4: "RANDOM"}


def sequence(emu: Emu, w: Walk, direction: int, mode: int, zigzag: int, n: int, o: int, p: int,
             steps: int) -> list:
    """Fresh RANDOM state, then the walk's output for steps 0..steps-1."""
    for off in range(0, 0x900, 4):
        emu.write32(OBJ + off, 0)
    emu.write32(OBJ + w.direction, direction)
    emu.write32(OBJ + w.mode, mode)
    emu.write32(OBJ + w.zigzag, zigzag)
    emu.write32(OBJ + w.count, n)
    emu.write32(OBJ + w.octaves, o)
    emu.write32(OBJ + w.partial, p)
    emu.write32(w.lcg, SEED)
    emu.write32(w.lfsr, SEED)
    out = []
    for s in range(steps):
        emu.write32(OBJ + w.step, s)
        for off in range(0, 0x204, 4):
            emu.write32(OUT + off, 0xA5A5A5A5)
        emu.call(w.entry, OBJ, OUT)
        k = emu.read32(OUT + 0x200)
        if mode == 0:
            out.append(emu.read32(OUT) if k else None)
        else:
            out.append([emu.read32(OUT + 4 * i) for i in range(min(k, 0x80))])
    return out


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawTextHelpFormatter)
    ap.add_argument("ns4", type=Path)
    ap.add_argument("w2", type=Path)
    ap.add_argument("--steps", type=int, default=48)
    ap.add_argument("--selftest", action="store_true")
    ap.add_argument("--json", type=Path)
    ap.add_argument("--header", type=Path, help="write the C++ golden (tests/golden/arp_walk_golden.h)")
    ns = ap.parse_args(argv)
    en, ew = Emu.load(ns.ns4), Emu.load(ns.w2)
    rows, problems = [], []
    for direction in DIRECTIONS:
        for zigzag in (0, 1):
            for mode in (0, 1):
                for n in range(1, 7):
                    for o in range(0, 4):
                        for p in sorted({0, 1, n}):
                            a = sequence(en, NS4, direction, mode, zigzag, n, o, p, ns.steps)
                            zw = 1 - zigzag if ns.selftest else zigzag
                            b = sequence(ew, W2, direction, mode, zw, n, o, p, ns.steps)
                            key = f"{DIRECTIONS[direction]} zz{zigzag} mode{mode} n{n} o{o} p{p}"
                            if a != b:
                                problems.append(f"{key}: NS4 {a[:12]} W2 {b[:12]}")
                            rows.append({"direction": direction, "zigzag": zigzag, "mode": mode,
                                         "n": n, "o": o, "p": p, "w2": b})
    # Long RANDOM runs: 1000 draws from the boot seeds, Arp and Poly.
    for mode in (0, 1):
        a = sequence(en, NS4, 4, mode, 0, 5, 2, 3, 1000)
        b = sequence(ew, W2, 4, mode, 0, 5, 2, 3, 1000)
        if a != b:
            problems.append(f"RANDOM 1000 mode{mode}: differ")
        rows.append({"direction": 4, "zigzag": 0, "mode": mode, "n": 5, "o": 2, "p": 3, "w2": b})
    print(f"{len(rows)} sequences, {len(problems)} differ")
    for line in problems[:10]:
        print("  " + line)
    if ns.json:
        ns.json.write_text(json.dumps(rows, separators=(",", ":")))
    if ns.header:
        ns.header.write_text(header(rows))
    return 1 if problems else 0


def header(rows: list[dict]) -> str:
    """C++ golden: per sequence its inputs and an offset into one stream holding, per step, the
    output count k then k pool indices (Arp mode: k = 0 when nothing plays)."""
    stream: list[int] = []
    seqs = []
    for r in rows:
        start = len(stream)
        for out in r["w2"]:
            if r["mode"] == 0:
                stream += [0] if out is None else [1, out]
            else:
                stream += [len(out), *out]
        seqs.append(f"    {{{r['direction']}, {r['mode']}, {r['zigzag']}, {r['n']}, {r['o']}, "
                     f"{r['p']}, {len(r['w2'])}, {start}}},")
    body = ",".join(str(v) if i % 32 else f"\n    {v}" for i, v in enumerate(stream))
    return (
        "#pragma once\n"
        "// Generated by tools/wave2/w2_walk.py --header from the Wave 2 OS v1.24 routine 0xC012936C\n"
        "// run in unicorn (equal to the Stage 4's 0xC01DC280 on every sequence). Do not edit.\n"
        "#include <cstdint>\n\n"
        "namespace arp_walk_golden {\n\n"
        "struct Sequence { int direction, mode, zigzag, n, o, p, steps, offset; };\n\n"
        f"inline constexpr Sequence kSequences[] = {{\n" + "\n".join(seqs) + "\n};\n\n"
        f"inline constexpr int16_t kStream[] = {{{body}\n}};\n\n"
        "}  // namespace arp_walk_golden\n"
    )


if __name__ == "__main__":
    sys.exit(main())
