"""List ARM literal-pool words that look like DSP routine addresses ("stage ids").

The Wave 2 voice program keeps per-channel routine pointers in DM (`DM(0xC16E4)` = `0x1249A2`,
the silent stub, after boot), the way the Stage 4's strip word 0 holds a stage id (`0x061215FB`,
nd-matrix-1 `synth-voice-control.md`). A word is listed when its low 24 bits fall inside the
voice program's code range [LO, HI) and its top byte is at most `--max-top`; the LDR sites that
load it are printed with it.

    py -3.13 -I tools/wave2/stage_ids.py IMAGE [--lo 0x120000] [--hi 0x12C640] [--max-top 0x0F]
"""

from __future__ import annotations

import argparse
import collections
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))  # `-I` drops the script directory
from xref import LOAD_BASE, literal_loads, words_of  # noqa: E402


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("image", type=Path)
    ap.add_argument("--lo", type=lambda s: int(s, 0), default=0x120000)
    ap.add_argument("--hi", type=lambda s: int(s, 0), default=0x12C640)
    ap.add_argument("--max-top", type=lambda s: int(s, 0), default=0x0F)
    ns = ap.parse_args(argv)
    words = words_of(ns.image.read_bytes())
    loads = literal_loads(words)
    found: dict[int, list[int]] = collections.defaultdict(list)
    for i, w in enumerate(words):
        if ns.lo <= (w & 0xFFFFFF) < ns.hi and (w >> 24) <= ns.max_top and i in loads:
            found[w] += [LOAD_BASE + 4 * u for u in loads[i]]
    for w in sorted(found):
        sites = found[w]
        print(f"{w:#010x}  {len(sites):3d} loads  " + " ".join(f"{s:#010x}" for s in sites[:6]))
    print(f"# {len(found)} distinct words", file=sys.stderr)
    return 0


if __name__ == "__main__":
    sys.exit(main())
