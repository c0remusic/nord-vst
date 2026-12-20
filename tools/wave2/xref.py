"""Find the code that references an address in an ARM image linked at 0xC0000000.

For each TARGET (or any value in [TARGET, TARGET + --span)), list the literal-pool words holding it
and every `LDR Rd, [pc, #imm]` that loads such a word, i.e. the instruction that takes the address.
The enclosing function start is guessed by walking back to the nearest `PUSH {..., lr}`
(`STMDB sp!` with lr) -- a guess, printed as such.

    py -3.13 -I tools/wave2/xref.py IMAGE TARGET [TARGET ...] [--span 0]
"""

from __future__ import annotations

import argparse
import struct
import sys
from pathlib import Path

LOAD_BASE = 0xC0000000


def words_of(data: bytes) -> tuple[int, ...]:
    return struct.unpack_from(f"<{len(data) // 4}I", data)


def literal_loads(words: tuple[int, ...]) -> dict[int, list[int]]:
    """Map pool word index -> indices of the `LDR Rd, [pc, #+-imm]` instructions that load it."""
    out: dict[int, list[int]] = {}
    for i, w in enumerate(words):
        if (w & 0x0F7F0000) == 0x051F0000 and (w >> 28) != 0xF:
            imm = w & 0xFFF
            off = imm if w & 0x00800000 else -imm
            addr = 4 * i + 8 + off
            if addr % 4 == 0:
                out.setdefault(addr // 4, []).append(i)
    return out


def function_start(words: tuple[int, ...], i: int, limit: int = 4096) -> int | None:
    """Nearest preceding `STMDB sp!, {..., lr}` (push with lr)."""
    for k in range(i, max(i - limit, -1), -1):
        w = words[k]
        if (w & 0x0FFF4000) == 0x092D4000:
            return k
    return None


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("image", type=Path)
    ap.add_argument("targets", nargs="+", type=lambda s: int(s, 0))
    ap.add_argument("--span", type=lambda s: int(s, 0), default=1)
    ns = ap.parse_args(argv)
    words = words_of(ns.image.read_bytes())
    loads = literal_loads(words)
    for t in ns.targets:
        pools = [i for i, w in enumerate(words) if t <= w < t + max(ns.span, 1)]
        print(f"== {t:#010x}: {len(pools)} pool words")
        for p in pools:
            users = loads.get(p, [])
            desc = []
            for u in users:
                f = function_start(words, u)
                fs = f"{LOAD_BASE + 4 * f:#010x}?" if f is not None else "?"
                desc.append(f"ldr@{LOAD_BASE + 4 * u:#010x} (fn {fs})")
            print(f"   pool@{LOAD_BASE + 4 * p:#010x} = {words[p]:#010x}: " + (", ".join(desc) or "no LDR"))
    return 0


if __name__ == "__main__":
    sys.exit(main())
