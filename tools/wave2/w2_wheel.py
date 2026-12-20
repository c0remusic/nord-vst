"""Capture the Wave 2 mod wheel direction goldens on the booted ARM (wave2-port tickets 65, 66).

The three wheel directions (`FltWhlDir 0xC2`, `OscWhlDir 0xAE`, `LFOWhlDir 0x9F`) have no CC; each
is carried by a CC whose parameter id is rewritten where the CC path dispatches it
(`w2_boot.py --set-midi`, as `w2_routine.py --panel`): CC 12 (`0x58`) carries the filter's,
CC 13 (`0x59`) the oscillator's, CC 14 (`0x5A`) the LFO's, each 0 or 1 raw. The knobs are CCs:
CC 59 the cutoff base `DM(0xC1CEB)`, CC 38 the oscillator shape `DM(0xC1CF0)`, CC 78 the LFO
amount, in `DM(0xC1CED)` with CC 109 at 100. The mod wheel is CC 1.

Cases, after a note on (`90 3C 64`):

- `filter`, `osc`, `lfo`: the direction at 1, then per knob value 0, 40, 100, 127 the knob, the
  wheel at 0, 16, ..., 112, 127, and 0 again. Every write of the knob's word after a wheel
  message is recorded with the knob and wheel values then held.
- `mask`: the knobs at 100, then per mask 0..7 (filter 1, osc 2, LFO 4) the three directions, the
  wheel at 0, then 127; the words the wheel at 127 writes are the knobs it drives.

    uv run --no-project --python 3.13 --with unicorn --with capstone python -I tools/wave2/w2_wheel.py \\
        W2_CODE W2_SRAM --json OUT [--jobs N]
"""

from __future__ import annotations

import argparse
import json
import subprocess
import sys
import tempfile
from collections.abc import Iterable
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
from w2_ports import pairs  # noqa: E402
from w2_routine import PORT, CORE1, RECIPE, START, STEP  # noqa: E402

CARRY = ("--set-midi", "0xc008d9c0:0x8001f600=0xc2/0x58", "--set-midi", "0xc008d9c0:0x8001f600=0xae/0x59",
         "--set-midi", "0xc008d9c0:0x8001f600=0x9f/0x5a")
FILTER, OSC, LFO = 0xC1CEB, 0xC1CF0, 0xC1CED
WORDS = {FILTER: "filter", OSC: "osc", LFO: "lfo"}
KNOBS = (0, 40, 100, 127)
WHEEL = (0, 16, 32, 48, 64, 80, 96, 112, 127, 0)
SWEEPS = {"filter": ("b00c01", 0x3B, FILTER, ()), "osc": ("b00d01", 0x26, OSC, ()),
          "lfo": ("b00e01", 0x4E, LFO, ("b06d64",))}


def sweep(name: str) -> tuple[list[str], list[tuple[int, int, int] | None]]:
    """The MIDI of a sweep case, and per message the (knob, wheel) held after it (None: no wheel)."""
    direction, cc, _, pre = SWEEPS[name]
    midi, held = ["903c64", *pre, direction], [None] * (2 + len(pre))
    for k in KNOBS:
        midi.append(f"b0{cc:02x}{k:02x}")
        held.append(None)
        for w in WHEEL:
            midi.append(f"b001{w:02x}")
            held.append((k, w))
    return midi, held


def mask_midi() -> list[str]:
    midi = ["903c64", "b02664", "b03b64", "b04e64", "b06d64"]
    for m in range(8):
        midi += [f"b00c{m & 1:02x}", f"b00d{(m >> 1) & 1:02x}", f"b00e{(m >> 2) & 1:02x}", "b00100", "b0017f"]
    return midi


def run(code: str, sram: str, midi: list[str], carry: tuple[str, ...] = CARRY,
        words: Iterable[int] = WORDS) -> list[dict[int, int]]:
    """Per MIDI message, the core-1 words of `words` the ARM writes after it (last value)."""
    insns = START + STEP * (len(midi) + 2)
    args = [sys.executable, "-I", str(HERE / "w2_boot.py"), code, "--sram", sram, *RECIPE,
            "--insns", str(insns), "--watch", f"{PORT:#x}", *carry]
    for i, m in enumerate(midi):
        args += ["--midi", f"{START + STEP * i}:{m}"]
    with tempfile.TemporaryDirectory() as tmp:
        log = Path(tmp) / "boot.log"
        with log.open("w") as f:
            subprocess.run(args, check=True, stdout=f, stderr=subprocess.STDOUT)
        lines = log.read_text(errors="replace").splitlines()
    marks = [i for i, line in enumerate(lines) if "MIDI in" in line]
    if len(marks) != len(midi):
        raise RuntimeError(f"{len(marks)} MIDI events of {len(midi)} taken")
    out = []
    for a, b in zip(marks, marks[1:] + [len(lines)]):
        found, _ = pairs(lines[a:b])
        out.append({(addr & 0x7FFFFF) // 4: v for port, addr, v in found
                    if port == PORT and addr >> 23 == CORE1 and (addr & 0x7FFFFF) // 4 in words})
    return out


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawTextHelpFormatter)
    ap.add_argument("code")
    ap.add_argument("sram")
    ap.add_argument("--json", type=Path, required=True)
    ap.add_argument("--jobs", type=int, default=4)
    ns = ap.parse_args(argv)
    plans = {name: sweep(name) for name in SWEEPS} | {"mask": (mask_midi(), None)}
    with ThreadPoolExecutor(ns.jobs) as pool:
        results = dict(zip(plans, pool.map(lambda p: run(ns.code, ns.sram, p[0]), plans.values())))
    out = {"source": "w2_wheel.py: Wave 2 OS v1.24 host firmware in w2_boot.py (unicorn)",
           "capture": {"sweeps": "[knob, wheel, word] for each write of the knob's DM word after a wheel "
                                 "message, the direction at 1",
                       "mask": "per mask 0..7 (filter 1, osc 2, LFO 4): the knobs the wheel at 127 moves"},
           "sweeps": {}, "mask": []}
    for name, (_, held) in plans.items():
        if name == "mask":
            continue
        word = SWEEPS[name][2]
        rows = [[h[0], h[1], ev[word]] for h, ev in zip(held, results[name]) if h is not None and word in ev]
        out["sweeps"][name] = rows
        print(f"{name:7s} {len(rows)} words")
    events = results["mask"]
    for m in range(8):
        moved = events[5 + 5 * m + 4]
        out["mask"].append(sorted(WORDS[w] for w in moved))
    print("mask", out["mask"])
    ns.json.write_text(json.dumps(out, indent=1), newline="\n")
    return 0


if __name__ == "__main__":
    sys.exit(main())
