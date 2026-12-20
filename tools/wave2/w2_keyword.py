"""Read the Wave 2 voice key word the booted ARM writes per note event (wave2-port ticket 79).

A note on makes the host write one word per voice slot, `DM(0xC222C + slot)` on core 1 through
port 0x6200401C (`0xC0121CC4`, wave2-firmware.md 2.2.3): byte 3 is 0x0B on and 0x08 off, byte 2
the note from 60, bits 8..14 a velocity value. This tool plays note on / note off pairs and keeps
every key word written after each MIDI event, per case:

- `notes`: notes 21..108 in steps, velocity 100;
- `velocity`: note 60 at velocities 1..127;
- `octave`, `transpose`, ...: a panel parameter carried on CC 12 / CC 14 (its id rewritten where the
  CC path dispatches, as `w2_wheel.py`), then a note 60 played at each value.

    uv run --no-project --python 3.13 --with unicorn --with capstone python -I tools/wave2/w2_keyword.py \\
        W2_CODE W2_SRAM --json OUT [--jobs N]
"""

from __future__ import annotations

import argparse
import json
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
from w2_ports import pairs  # noqa: E402
from w2_routine import RECIPE, START, STEP  # noqa: E402

WATCH, KEY_PORT, KEY, SLOTS = 0x62004018, 0x6200401C, 0xC222C, 32
DISPATCH = "0xc008d9c0:0x8001f600"


def carry(on12: int, on14: int | None = None) -> tuple[str, ...]:
    out = ("--set-midi", f"{DISPATCH}={on12:#x}/0x58")
    return out + (("--set-midi", f"{DISPATCH}={on14:#x}/0x5a") if on14 is not None else ())


def play(note: int, vel: int) -> list[str]:
    return [f"90{note:02x}{vel:02x}", f"80{note:02x}00"]


def run(code: str, sram: str, midi: list[str], extra: tuple[str, ...] = ()) -> list[list[tuple[int, int, int]]]:
    """Per MIDI message, the key words written after it: (core, slot, value) in write order."""
    insns = START + STEP * (len(midi) + 2)
    args = [sys.executable, "-I", str(HERE / "w2_boot.py"), code, "--sram", sram, *RECIPE,
            "--insns", str(insns), "--watch", f"{WATCH:#x}", *extra]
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
        out.append([(addr >> 23, (addr & 0x7FFFFF) // 4 - KEY, v) for port, addr, v in found
                    if port == KEY_PORT and 0 <= (addr & 0x7FFFFF) // 4 - KEY < SLOTS])
    return out


def cases() -> dict[str, tuple[tuple[str, ...], list[str]]]:
    notes = [21, 36, 47, 48, 59, 60, 61, 72, 84, 96, 108]
    out: dict[str, tuple[tuple[str, ...], list[str]]] = {
        "notes": ((), [m for n in notes for m in play(n, 100)]),
    }
    for part, vels in enumerate((range(1, 33), range(33, 65), range(65, 97), range(97, 128))):
        out[f"velocity{part}"] = ((), [m for v in vels for m in play(60, v)])

    # Raw values above 63 probe a signed reading (127 = -1); the enables' cases end with the enable
    # at 0 and one more note, which must fall back to the unshifted key.
    octaves = (0, 1, 2, 3, 127, 126, 125, 124, 64)
    semis = (0, 1, 6, 7, 12, 127, 122, 121, 116, 64)

    def swept(on12: int, values: tuple[int, ...], on14: int | None = None, enable: bool = False) -> tuple:
        midi = ["b00c01"] if enable else []
        for v in values:
            midi += [f"b00c{v:02x}" if on14 is None else f"b00e{v:02x}", *play(60, 100)]
        if enable:
            midi += ["b00c00", *play(60, 100)]
        return carry(on12, on14), midi
    out["octave"] = swept(0x80, octaves)
    out["octglobal"] = swept(0x50, octaves, 0x4F, enable=True)
    out["transpose"] = swept(0x60, semis, 0x61, enable=True)
    out["systranspose"] = swept(0x36, semis)
    return out


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawTextHelpFormatter)
    ap.add_argument("code")
    ap.add_argument("sram")
    ap.add_argument("--json", type=Path, required=True)
    ap.add_argument("--jobs", type=int, default=4)
    ap.add_argument("--only", nargs="*")
    ns = ap.parse_args(argv)
    plans = {k: v for k, v in cases().items() if not ns.only or k in ns.only}
    with ThreadPoolExecutor(ns.jobs) as pool:
        results = dict(zip(plans, pool.map(lambda p: run(ns.code, ns.sram, p[1], p[0]), plans.values())))
    out = {"source": "w2_keyword.py: Wave 2 OS v1.24 host firmware in w2_boot.py (unicorn)",
           "capture": "per case, per MIDI message: [message, [[core, slot, key word], ...]]",
           "cases": {}}
    for name, (_, midi) in plans.items():
        out["cases"][name] = [[m, [list(w) for w in ev]] for m, ev in zip(midi, results[name])]
        for m, ev in zip(midi, results[name]):
            print(name, m, " ".join(f"{c:#x}:{s}:{v:#010x}" for c, s, v in ev))
    ns.json.write_text(json.dumps(out, indent=1), newline="\n")
    return 0


if __name__ == "__main__":
    sys.exit(main())
