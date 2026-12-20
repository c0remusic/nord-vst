"""Capture the Wave 2 routine-word goldens from the booted ARM (wave2-port tickets 24 to 28).

The ARM writes the voice core's routine words, two per slot record: the oscillator word
DM(0xC1B0A + 0x3C s) and the filter word one above, s = 0..3 (docs/research/wave2-firmware.md
2.2.20, 2.2.21). This runs `w2_boot.py` (the seventh-pass recipe of 2.2.2, the sample flash
model) with a note on and MIDI events, and records, per event, every write the ARM sends to those
eight words on the voice core (port 0x6200401C, core 1), in order. Event 0 is the boot.

Cases: CC 39 and CC 58 moved by hand, CC 9 (the slot) moved between rebuilds, CC 65 (the filter
type) swept in steps of 8, CC 58 / 61 / 65 (enable, a rebuilding parameter, type) crossed, the
same CCs repeated across focus changes (each slot's first CC of a parameter rebuilds), CC 39 /
40 / 44 / 46 / 47 across every boundary of 2, 3 and 4 values (their maxima), and the
three CC sweeps of 2.2.4 (note on, then CC 0..119 at 0, 64 or 127, one every 2 M instructions).

With --panel, the panel cases instead (ticket 28): no MIDI reaches the oscillator type, so the
panel edit is carried by a CC. CC 12 (parameter 0x58) and CC 13 (0x59) scale to 128 values;
--set-midi rewrites their parameter id where the CC path calls the dispatcher 0xC00A40D4
(0xC008D9C0, id at 0x8001F600) into kOscWave (0xA8) and kOscBank (0xA7), and CC 14 (0x5A) into
kOscDualMode (0xAD): CC 13 = bank, CC 12 = wave, CC 14 = dual mode, the raw CC value each.

    uv run --no-project --python 3.13 --with unicorn --with capstone python -I tools/wave2/w2_routine.py \\
        W2_CODE W2_SRAM --json OUT [--panel] [--case NAME] [--jobs N]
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

RECIPE = ("--clock 0x8000c008 --tick 200000 --ret 0xc0048200=1 --ret 0xc01431f0=0 --mem 0x01c22050=3 "
          "--mem 0x01e00004=0 --toggle 0x01d0401c=0x4000000 --mem 0x01d05014=0x7fffffff --auto 40 "
          "--toggle 0x01d040c0=0x20 --mem 0x60000010=0x80 --mem 0x60000020=0x80 --mem 0x01c320a5=0x80 "
          "--toggle 0x01e26070=0x100 --sample-flash --chunk 8000000").split()
PORT, CORE1 = 0x6200401C, 0x50  # address >> 23 of a core-1 word
WORDS = {0xC1B0A + 0x3C * s + lane for s in range(4) for lane in range(2)}
START, STEP = 330_000_000, 2_000_000


def cases() -> list[tuple[str, list[str]]]:
    hand = ["903c64", "b02700", "b02740", "b03a00", "b03a7f", "b02700"]
    sweeps = [(f"sweep {v}", ["903c64"] + [f"b0{cc:02x}{v:02x}" for cc in range(120)]) for v in (0, 64, 127)]
    slots = ["903c64", "b00920", "b02700", "b00960", "b03a00", "b0093f", "b02740", "b0097f", "b03a7f",
             "b0091f", "b02700"]
    ftype = ["903c64"] + [f"b041{v:02x}" for v in list(range(0, 128, 8)) + [127]]
    fcross = ["903c64"] + [f"b03a{v:02x}" for v in (0, 1, 32, 64, 127)] + [f"b03d{v:02x}" for v in (0, 1, 32, 64, 127)] \
        + ["b04140", "b03a00", "b03a7f", "b03d00", "b03d7f", "b04100", "b03a00", "b03d00", "b03a7f"]
    first = ["903c64", "b03a7f", "b03a7f", "b00940", "b00900", "b03a7f", "b04100", "b00940", "b03a7f", "b04118",
             "b04118", "b02700", "b02700", "b0097f", "b04118", "b02700", "b00900", "b03a7f", "b02700"]
    bounds = (0, 31, 32, 42, 43, 63, 64, 85, 86, 95, 96, 127)
    osc = ["903c64"] + [f"b0{cc:02x}{v:02x}" for cc in (0x27, 0x28, 0x2C, 0x2E, 0x2F) for v in bounds]
    return [("cc39,cc58", hand), ("cc9", slots), ("cc65", ftype), ("cc58,61,65", fcross), ("first", first),
            ("osc", osc)] + sweeps


PANEL = ("--set-midi", "0xc008d9c0:0x8001f600=0xa7/0x59", "--set-midi", "0xc008d9c0:0x8001f600=0xa8/0x58",
         "--set-midi", "0xc008d9c0:0x8001f600=0xad/0x5a")


def panel_cases() -> list[tuple[str, list[str]]]:
    bank0 = ["903c64", "b00d00"] + [f"b00c{v:02x}" for v in range(63)]
    banks = ["903c64", "b00c00", "b00d01", "b00c01", "b00c3f", "b00c40", "b00c7f", "b00d02", "b00c00", "b00c7f",
             "b00d03", "b00c00", "b00c01", "b00c7f", "b00d04", "b00c00", "b00c01", "b00c7f", "b00d05", "b00d00"]
    dual = ["903c64", "b00c00", "b00d03", "b00e00", "b00e01", "b00e02", "b00e03", "b00d04", "b00e00", "b00e01",
            "b00d00", "b00e00", "b00e01", "b00d01", "b00e02"]
    # leaving bank 4 rebuilds the filter the first time only (ticket 29)
    leave4a = ["903c64", "b00c00", "b00d03", "b00d00", "b00d04", "b00d01", "b00d04", "b00d02", "b00d04", "b00d03",
               "b00d01"]
    leave4b = ["903c64", "b00c00", "b00d04", "b00d04", "b00c01", "b00d03", "b00d04", "b00e01", "b00d00", "b00d02",
               "b00d03"]
    # what leaving bank 4 does to a filter the CCs changed: type after, type before, filter off before
    leave4c = ["903c64", "b00c00", "b00d04", "b00d00", "b04140", "b00d04", "b00d00", "b04100", "b00d04", "b00d01"]
    leave4d = ["903c64", "b00c00", "b04140", "b00d04", "b00d00", "b00d04", "b00d02"]
    leave4e = ["903c64", "b00c00", "b03a00", "b00d04", "b00d00", "b03a7f", "b00d04", "b00d03"]
    # the panel state across focus changes (CC 9): bank, wave, dual mode, leaving bank 4
    slotbank = ["903c64", "b00c00", "b00d03", "b00940", "b00d03", "b00d01", "b00900", "b00d01", "b00c05", "b00940",
                "b00c05", "b00d00"]
    slotdual = ["903c64", "b00c00", "b00e01", "b00940", "b00e01", "b00e02", "b00900", "b00e02", "b00d01", "b00940",
                "b00e02"]
    slot4 = ["903c64", "b00c00", "b00d04", "b00940", "b00d04", "b00d00", "b00900", "b00d00", "b00d04", "b00d01"]
    return [("bank0", bank0), ("banks", banks), ("dual", dual), ("leave4a", leave4a), ("leave4b", leave4b),
            ("leave4c", leave4c), ("leave4d", leave4d), ("leave4e", leave4e), ("slotbank", slotbank),
            ("slotdual", slotdual), ("slot4", slot4)]


def run(code: str, sram: str, midi: list[str], extra: tuple[str, ...] = ()) -> list[str]:
    insns = START + STEP * (len(midi) + 2)
    args = [sys.executable, "-I", str(HERE / "w2_boot.py"), code, "--sram", sram, *RECIPE,
            "--insns", str(insns), "--watch", f"{PORT:#x}", *extra]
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
    for ev, (a, b) in enumerate(zip([0] + marks, marks + [len(lines)])):
        found, _ = pairs(lines[a:b])
        for port, address, value in found:
            dm = (address & 0x7FFFFF) // 4
            if port == PORT and address >> 23 == CORE1 and dm in WORDS:
                out.append(f"{ev}:{dm:#x}:{value:#010x}")
    return out


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawTextHelpFormatter)
    ap.add_argument("code")
    ap.add_argument("sram")
    ap.add_argument("--json", type=Path, required=True)
    ap.add_argument("--case", action="append", default=[])
    ap.add_argument("--jobs", type=int, default=4)
    ap.add_argument("--panel", action="store_true", help="the panel cases (carried edits) instead")
    ns = ap.parse_args(argv)
    selected = [c for c in (panel_cases() if ns.panel else cases()) if not ns.case or c[0] in ns.case]
    extra = PANEL if ns.panel else ()
    with ThreadPoolExecutor(ns.jobs) as pool:
        results = list(pool.map(lambda c: run(ns.code, ns.sram, c[1], extra), selected))
    out = {"source": "w2_routine.py: Wave 2 OS v1.24 host firmware in w2_boot.py (unicorn)",
           "capture": {"writes": "event:DM word:value, the ARM's writes to the eight routine words of the "
                                 "voice core (port 0x6200401C core 1), in order; event 0 is the boot, "
                                 "event k the k-th MIDI message"},
           "cases": {}}
    for (name, midi), writes in zip(selected, results, strict=True):
        out["cases"][name] = {"midi": " ".join(midi), "writes": ",".join(writes)}
        print(f"{name:12s} {len(writes)} writes")
    ns.json.write_text(json.dumps(out, indent=1), newline="\n")
    return 0


if __name__ == "__main__":
    sys.exit(main())
