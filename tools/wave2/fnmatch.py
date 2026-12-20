"""Find the Wave 2 counterpart of a Stage 4 ARM function (or data table) by masked word matching.

Both images are ARM (A32) code linked at 0xC0000000. A routine shared by the two firmwares keeps
its instruction words except for the immediates that depend on the layout: branch offsets (B/BL)
and PC-relative literal loads. Those fields are masked, the first `--words` words of the Stage 4
routine are slid over the whole Wave 2 image, and the best positions are listed with the fraction
of words that agree.

    uv run --no-project --python 3.13 --with numpy python -I tools/wave2/fnmatch.py \
        NS4_CODE W2_CODE 0xC02424DC [0xC023B3EC ...] [--words 48] [--top 3] [--raw]

`--raw` compares the bytes unmasked (data tables). A score of 1.00 at one place and < 0.5 elsewhere
is a match; read the listing before trusting it.
"""

from __future__ import annotations

import argparse
import sys
from pathlib import Path

import numpy as np

LOAD_BASE = 0xC0000000


def masked(words: np.ndarray) -> np.ndarray:
    """Clear layout-dependent immediates: B/BL offsets, LDR/STR [pc, #imm] offsets."""
    w = words.copy()
    branch = (w & 0x0E000000) == 0x0A000000
    w[branch] &= 0xFF000000
    lit = (w & 0x0E5F0000) == 0x041F0000  # LDR/STR (imm) with Rn = pc
    w[lit] &= 0xFFFFF000
    lit_d = (w & 0x0E5F00F0) == 0x004F00D0  # LDRD (literal)
    w[lit_d] &= 0xFFFFF0F0
    vlit = (w & 0x0F3F0E00) == 0x0D1F0A00  # VLDR [pc, #imm]
    w[vlit] &= 0xFFFFFF00
    return w


def load_words(path: Path) -> np.ndarray:
    data = path.read_bytes()
    data = data[: len(data) // 4 * 4]
    return np.frombuffer(data, dtype="<u4")


def best_matches(src: np.ndarray, dst: np.ndarray, start: int, count: int, top: int):
    pat = src[start : start + count]
    n = len(dst) - count + 1
    score = np.zeros(n, dtype=np.int32)
    for k in range(count):
        score += dst[k : k + n] == pat[k]
    order = np.argsort(-score, kind="stable")[:top]
    return [(int(i), int(score[i]) / count) for i in order]


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawTextHelpFormatter)
    ap.add_argument("src", type=Path, help="Stage 4 bank0_CODE.bin")
    ap.add_argument("dst", type=Path, help="Wave 2 bank0_CODE.bin")
    ap.add_argument("addr", nargs="+", type=lambda s: int(s, 0))
    ap.add_argument("--words", type=int, default=48)
    ap.add_argument("--top", type=int, default=3)
    ap.add_argument("--raw", action="store_true")
    ns = ap.parse_args(argv)
    src, dst = load_words(ns.src), load_words(ns.dst)
    if not ns.raw:
        src, dst = masked(src), masked(dst)
    for a in ns.addr:
        start = (a - LOAD_BASE) // 4
        hits = best_matches(src, dst, start, ns.words, ns.top)
        text = "  ".join(f"{LOAD_BASE + 4 * i:#010x}={s:.2f}" for i, s in hits)
        print(f"{a:#010x} -> {text}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
