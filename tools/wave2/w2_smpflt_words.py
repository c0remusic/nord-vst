"""Capture the Wave 2 sample filter's words from the booted ARM (wave2-port tickets 73, 74).

The five sample filter edits (`SmpFltEnable/Type/Freq/KbdTrk/VelAmt`, ids 0xC3..0xC7) have no MIDI
CC. Each is carried on CC 14 (parameter 0x5A rewritten to the id where the CC path calls the
dispatcher, as `w2_skip.py` does), with the bank on CC 13 and the wave on CC 12 (or, for the
type cases, Enable on CC 12). Per MIDI event it records the last value the ARM writes to each of
the voice core's four filter words of channel 0 (port 0x6200401C, core 1), or none:
DM(0xC1B35) enable/type, DM(0xC1B36) keyboard tracking, DM(0xC1B37) frequency, DM(0xC1C27)
velocity amount (wave2-firmware.md 2.2.69).

`--bank-words FILE` also writes, as oracle message-script lines at pass 100, every core-1 word the
ARM writes for wave 0 then bank 4: the sample bank, which the SHARC goldens of `w2_smpflt.py`
need (the filter routine runs in bank 4 only: ticket 73).

    uv run --no-project --python 3.13 --with unicorn --with capstone python -I \\
        tools/wave2/w2_smpflt_words.py W2_CODE W2_SRAM --json OUT [--bank-words FILE]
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

WORDS = (0xC1B35, 0xC1B36, 0xC1B37, 0xC1C27)
NOTE, WAVE0, BANK4 = "903c64", "b00c00", "b00d04"
BANK = ("--set-midi", "0xc008d9c0:0x8001f600=0xa7/0x59")
WAVE = ("--set-midi", "0xc008d9c0:0x8001f600=0xa8/0x58")


def carry(on12: int, on14: int) -> tuple[str, ...]:
    return BANK + ("--set-midi", f"0xc008d9c0:0x8001f600={on12:#x}/0x58",
                   "--set-midi", f"0xc008d9c0:0x8001f600={on14:#x}/0x5a")


def cc(n: int, v: int) -> str:
    return f"b0{n:02x}{v:02x}"


def cases() -> list[tuple[str, tuple[str, ...], list[str]]]:
    def sweep(pid: int, values: tuple[int, ...]) -> tuple[str, tuple[str, ...], list[str]]:
        return (f"id={pid:#x}", carry(0xA8, pid), [NOTE, WAVE0, BANK4] + [cc(14, v) for v in values])
    return [sweep(0xC5, (0, 1, 32, 63, 64, 65, 96, 126, 127)),
            sweep(0xC6, (0, 1, 2, 3, 4, 5, 3, 2, 1, 0, 2, 5)),  # 2 then 5: clamped to 3, or ignored
            sweep(0xC7, (0, 1, 32, 64, 96, 127, 0)),
            sweep(0xC3, (0, 1, 0, 1)),
            # Type with Enable on CC 12: off, on, the three types, off, on
            ("type", carry(0xC3, 0xC4), [NOTE, BANK4, cc(12, 1), cc(14, 0), cc(14, 1), cc(14, 2), cc(14, 0),
                                         cc(12, 0), cc(14, 1), cc(12, 1)]),
            ("type,bank0", carry(0xC3, 0xC4), [NOTE, "b00d00", cc(12, 1), cc(14, 1), cc(12, 0), BANK4, cc(12, 1)])]


class _All:
    def __contains__(self, _: object) -> bool:
        return True


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawTextHelpFormatter)
    ap.add_argument("code")
    ap.add_argument("sram")
    ap.add_argument("--json", type=Path, required=True)
    ap.add_argument("--bank-words", type=Path, help="write the bank 4 words here (message-script lines)")
    ns = ap.parse_args(argv)
    selected = cases()
    with ThreadPoolExecutor(len(selected) + 1) as pool:
        bank = pool.submit(run, ns.code, ns.sram, [NOTE, WAVE0, BANK4], BANK + WAVE, _All()) \
            if ns.bank_words else None
        results = list(pool.map(lambda c: run(ns.code, ns.sram, c[2], c[1], WORDS), selected))
    out = {"source": "w2_smpflt_words.py: Wave 2 OS v1.24 host firmware in w2_boot.py (unicorn)",
           "capture": "per MIDI event, the last word the ARM writes to DM(0xC1B35), DM(0xC1B36), DM(0xC1B37), "
                      "DM(0xC1C27) as 8 hex digits per word, '--------' none; CC 13 = kOscBank, CC 12 = kOscWave or SmpFltEnable, "
                      "CC 14 = the case's id",
           "cases": {}}
    for (name, _, midi), events in zip(selected, results, strict=True):
        words = [" ".join("-" * 8 if ws.get(a) is None else f"{ws[a]:08x}" for a in WORDS) for ws in events]
        out["cases"][name] = {"midi": midi, "words": words}
        print(f"{name:12s} {words}")
    ns.json.write_text(json.dumps(out, indent=1), newline="\n")
    if bank:
        events = bank.result()
        lines = [f"100 {a:#x} {v:#x}" for ws in events[1:] for a, v in ws.items()]
        ns.bank_words.write_text("\n".join(lines) + "\n", newline="\n")
        print(f"{len(lines)} bank words")
    return 0


if __name__ == "__main__":
    sys.exit(main())
