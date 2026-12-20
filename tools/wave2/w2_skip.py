"""Capture the Wave 2 SKIP ATK goldens from the booted ARM (wave2-port ticket 67).

`Edt_Syn_kSmpFastAtk` (0xE8, SKIP ATK) has no MIDI CC. Its edit handler `0xC00B8508` reads
kOscBank (0xA7) and the parameter, and sends the oscillator module message 5 with 0x10000 when the
bank is 4 and SKIP ATK is 1, else 0 (listing); a bank edit sends message 5 too (2.2.26). This
carries the edit on CC 14 (parameter 0x5A rewritten to 0xE8 where the CC path calls the
dispatcher, as `w2_routine.py --panel` does for the oscillator), with the bank on CC 13 and the
wave on CC 12, and records, per event, the last value the ARM writes to the voice core's key-on
start flags `DM(0xC20BA)` / `DM(0xC20BB)` (port 0x6200401C, core 1), or none.

    uv run --no-project --python 3.13 --with unicorn --with capstone python -I tools/wave2/w2_skip.py \\
        W2_CODE W2_SRAM --json OUT
"""

from __future__ import annotations

import argparse
import json
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
from w2_wheel import run  # noqa: E402

FLAGS = (0xC20BA, 0xC20BB)
CARRY = ("--set-midi", "0xc008d9c0:0x8001f600=0xa7/0x59", "--set-midi", "0xc008d9c0:0x8001f600=0xa8/0x58",
         "--set-midi", "0xc008d9c0:0x8001f600=0xe8/0x5a")
NOTE, WAVE0 = "903c64", "b00c00"


def bank(b: int) -> str:
    return f"b00d{b:02x}"


def skip(s: int) -> str:
    return f"b00e{s:02x}"


def cases() -> list[tuple[str, list[str]]]:
    # SKIP ATK in bank 4, then bank changes with it held, a wave edit, and SKIP ATK in the others
    inbank4 = [NOTE, WAVE0, bank(4), skip(1), skip(0), skip(1), "b00c05", bank(0), bank(4), bank(3), bank(4),
               skip(0)]
    before = [NOTE, WAVE0, skip(1), bank(1), bank(2), bank(3), bank(4), skip(1), skip(0), bank(2), skip(1)]
    # the other types: bank 1's variants 0 and 1 (waves 0, 64, 127), bank 0's waves 5, 0, 1, 2, 38, 60
    others = [NOTE, WAVE0, bank(1), "b00c40", skip(1), "b00c7f", bank(0), "b00c05", "b00c00", "b00c01", "b00c02",
              "b00c26", "b00c3c", "b00c00"]
    return [("bank4", inbank4), ("before", before), ("others", others)]


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawTextHelpFormatter)
    ap.add_argument("code")
    ap.add_argument("sram")
    ap.add_argument("--json", type=Path, required=True)
    ns = ap.parse_args(argv)
    selected = cases()
    with ThreadPoolExecutor(len(selected)) as pool:
        results = list(pool.map(lambda c: run(ns.code, ns.sram, c[1], CARRY, FLAGS), selected))
    out = {"source": "w2_skip.py: Wave 2 OS v1.24 host firmware in w2_boot.py (unicorn)",
           "capture": "per MIDI event, the last word the ARM writes to DM(0xC20BA) and DM(0xC20BB) "
                      "(null: none); CC 13 = kOscBank, CC 12 = kOscWave, CC 14 = SKIP ATK (0xE8)",
           "cases": {}}
    for (name, midi), events in zip(selected, results, strict=True):
        flags = [[ws.get(a) for a in FLAGS] for ws in events]
        out["cases"][name] = {"midi": midi, "flags": flags}
        print(f"{name:8s} {flags}")
    ns.json.write_text(json.dumps(out, indent=1), newline="\n")
    return 0


if __name__ == "__main__":
    sys.exit(main())
