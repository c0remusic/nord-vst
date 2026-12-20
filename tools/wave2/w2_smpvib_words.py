"""Capture the core-1 words the Wave 2 ARM writes for each sample vibrato id (wave2-port ticket 76).

The 32 sample vibrato and loop fluctuation ids (`SmpVib*`, `SmpLoopFluct*`, 0xC8..0xE7) have no
MIDI CC. Each is carried on CC 14 (parameter 0x5A rewritten to the id where the CC path calls the
dispatcher, as `w2_smpflt_words.py` does), with the bank on CC 13 (bank 4) and, with `--state`,
`SmpVibState` (0xC9) on CC 12 set to 1 first. Per CC 14 event (values 0, 1, 64, 127, 0) it records
every core-1 word the ARM writes (last value per address), except the 129-word run at
DM(0xE2F02..0xE2F82), which it counts.

`--vib-words FILE` instead writes, as oracle message-script lines, the words of one vibrato setting
(wave2-port ticket 82, for `w2_smpvib.py`): after the sample bank, the panel's `kVibratoMode` on
its own CC 51 at 32 (pass 150), then `SmpVibState` = 1 on CC 15 (parameter 0x5B rewritten),
`SmpVibPitchModEnable` = 1 on CC 12 and `SmpVibPitchModC4` = 127 on CC 14 (pass 200).

    uv run --no-project --python 3.13 --with unicorn --with capstone python -I \\
        tools/wave2/w2_smpvib_words.py W2_CODE W2_SRAM (--json OUT [--state] | --vib-words FILE)
"""

from __future__ import annotations

import argparse
import json
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
from w2_smpflt_words import BANK, BANK4, NOTE, WAVE0, _All, carry, cc  # noqa: E402
from w2_wheel import run  # noqa: E402

VALUES = (0, 1, 64, 127, 0)
IDS = range(0xC8, 0xE8)
STATE = 0xC9
RUN = range(0xE2F00, 0xE3000)
VIB_CARRY = BANK + ("--set-midi", "0xc008d9c0:0x8001f600=0xc9/0x5b", "--set-midi", "0xc008d9c0:0x8001f600=0xca/0x58",
                    "--set-midi", "0xc008d9c0:0x8001f600=0xcc/0x5a")
VIB_MIDI = (cc(51, 32), cc(15, 1), cc(12, 1), cc(14, 127))  # mode, state, pitch enable, pitch C4


def vib_words(code: str, sram: str) -> list[str]:
    """Message-script lines: the mode event's words at pass 150, the three sample vibrato events' at 200."""
    events = run(code, sram, [NOTE, WAVE0, BANK4, *VIB_MIDI], VIB_CARRY, _All())[3:]
    return [f"{150 if i == 0 else 200} {a:#x} {v:#x}" for i, ws in enumerate(events) for a, v in ws.items()]


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawTextHelpFormatter)
    ap.add_argument("code")
    ap.add_argument("sram")
    ap.add_argument("--json", type=Path)
    ap.add_argument("--state", action="store_true", help="set SmpVibState to 1 on CC 12 first")
    ap.add_argument("--vib-words", type=Path, help="write one vibrato setting's words here, nothing else")
    ns = ap.parse_args(argv)
    if ns.vib_words:
        lines = vib_words(ns.code, ns.sram)
        ns.vib_words.write_text("\n".join(lines) + "\n", newline="\n")
        print(f"{len(lines)} vibrato words")
        return 0
    if not ns.json:
        ap.error("--json or --vib-words")
    head = [NOTE, WAVE0, BANK4] + ([cc(12, 1)] if ns.state else [])

    def one(pid: int) -> list[dict[str, object]]:
        events = run(ns.code, ns.sram, head + [cc(14, v) for v in VALUES],
                     carry(STATE if ns.state else 0xA8, pid), _All())[len(head):]
        return [{"words": {f"{a:#x}": f"{v:08x}" for a, v in sorted(e.items()) if a not in RUN},
                 "run_words": sum(a in RUN for a in e)} for e in events]

    with ThreadPoolExecutor(8) as pool:
        results = list(pool.map(one, IDS))
    out = {"source": "w2_smpvib_words.py: Wave 2 OS v1.24 host firmware in w2_boot.py (unicorn)",
           "capture": "per CC 14 event (values 0, 1, 64, 127, 0), the last word the ARM writes to each core-1 "
                      "address; CC 13 = kOscBank (4), CC 12 = " + ("SmpVibState (1)" if ns.state else "kOscWave")
                      + ", CC 14 = the id; DM(0xE2F00..0xE2FFF) counted, not listed",
           "ids": {f"{pid:#x}": r for pid, r in zip(IDS, results, strict=True)}}
    ns.json.write_text(json.dumps(out, indent=1), newline="\n")
    for pid, r in zip(IDS, results, strict=True):
        print(f"{pid:#x}", [sorted(e["words"]) for e in r])
    return 0


if __name__ == "__main__":
    sys.exit(main())
