"""Capture the Wave 2 voice output goldens in the SHARC oracle (wave2-port tickets 21, 22).

After the channels' routines, the voice core runs one block per channel (channel 0:
0x126EBB..0x126F51) that scales the channel's four sample pairs DM(0xC23B3..0xC23BA) by the amp
envelope, shapes them through a table and adds them, scaled again, to a bus DM(0xC11D4..0xC11DB)
that 0x125530 zeroes earlier in the pass; the sixteen channels' blocks add in turn and
0x1278C1 reads the sum (docs/research/wave2-firmware.md 2.2.17): it scales the bus by DM(0xC19B8)
into the voice core's frame words DM(0xC0050..0xC0057) (and three more buses into the next 24,
silent here; 2.2.18). Only channel 0 plays in these cases and the others add zeros, so the bus at
the end of the pass is channel 0's block output.

The cases are `w2_filter.py`'s and two that move the amp envelope (attack and release words,
DM(0xC1B22) / DM(0xC1B24), at CC 64; the boot leaves CC 0). Per pass from 2496 to 4499 it records
the bus's eight words (in address order: sample 0 lanes 0, 1, sample 1...) and the eight frame
words, and the shaper table DM(0xB7A02..0xB7A04) and the output gain at the key on's pass.

    py -3.13 -I tools/wave2/w2_out.py SHARC_ORG_EXE W2_VOICE_CORE_SRAM --json OUT
    py -3.13 -I tools/wave2/w2_out.py SHARC_ORG_EXE W2_VOICE_CORE_SRAM --check GOLDEN [--case NAME]
"""

from __future__ import annotations

import argparse
import csv
import hashlib
import json
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
from w2_filter import cases as filter_cases  # noqa: E402
from w2_pitch import BOOT, CHANGE_PASS, FIRST, KEY, KEY_OFF, OFF_PASS, ON_PASS, ORACLE, PASSES, key_on, time_word  # noqa: E402

BUS, FRAMES, SHAPER, SHAPER_LEN, GAIN = 0xC11D4, 0xC0050, 0xB7A02, 3, 0xC19B8
AMP_ATTACK, AMP_RELEASE = 0xC1B22, 0xC1B24

Case = tuple[str, int, dict[int, int], dict[int, int]]


def cases() -> list[Case]:
    return filter_cases() + [("amp,attack=64", 60, {AMP_ATTACK: time_word(64)}, {}),
                             ("amp,release=64", 60, {AMP_RELEASE: time_word(64)}, {})]


def run(exe: str, sram: str, note: int, overrides: dict[int, int], late: dict[int, int], table: bool) -> dict:
    with tempfile.TemporaryDirectory() as tmp:
        script = Path(tmp) / "msgs.txt"
        lines = BOOT.read_text().splitlines()
        lines += [f"0 {a:#x} {v:#x}" for a, v in overrides.items()]
        lines += [f"{CHANGE_PASS} {a:#x} {v:#x}" for a, v in late.items()]
        lines += [f"{ON_PASS} {KEY:#x} {key_on(note):#x}", f"{OFF_PASS} {KEY:#x} {KEY_OFF:#x}"]
        script.write_text("\n".join(lines) + "\n", newline="\n")
        csv_path = Path(tmp) / "out.csv"
        bufs = ["--buf", f"{BUS:#x}:8", "--buf", f"{FRAMES:#x}:8"]
        bufs += ["--buf", f"{SHAPER:#x}:{SHAPER_LEN}", "--buf", f"{GAIN:#x}:1"] if table else []
        subprocess.run([sys.executable, "-I", str(ORACLE), exe, sram, "--passes", str(PASSES),
                        "--msg-base", "0", "--msg-script", str(script), *bufs, "--csv", str(csv_path)],
                       check=True, capture_output=True)
        out, frames, tab, gain = [""] * (PASSES - FIRST), [""] * (PASSES - FIRST), [""] * SHAPER_LEN, ""
        for r in csv.DictReader(csv_path.open()):
            p, ch = int(r["pass"]), r["channel"]
            if ch in "01" and p >= FIRST:
                (out if ch == "0" else frames)[p - FIRST] += r["raw"][2:]
            elif ch == "2" and p == ON_PASS:
                tab[int(r["index"])] = r["raw"][2:]
            elif ch == "3" and p == ON_PASS:
                gain = r["raw"][2:]
    if any(len(x) != 64 for x in out + frames):
        raise RuntimeError(f"the oracle stopped before pass {PASSES}")
    r = {"out": "".join(out), "frames": "".join(frames)}
    if table:
        r["shaper"], r["gain"] = "".join(tab), gain
    return r


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawTextHelpFormatter)
    ap.add_argument("exe")
    ap.add_argument("sram")
    ap.add_argument("--json", type=Path, help="write the goldens here")
    ap.add_argument("--check", type=Path, help="rerun the cases of this golden file and compare")
    ap.add_argument("--case", action="append", default=[], help="only these cases (names)")
    ap.add_argument("--jobs", type=int, default=6, help="oracle runs at once")
    ns = ap.parse_args(argv)
    boot_sha = hashlib.sha256("".join(f"{x}\n" for x in BOOT.read_text().splitlines()).encode()).hexdigest()
    selected = [c for c in cases() if not ns.case or c[0] in ns.case]
    with ThreadPoolExecutor(ns.jobs) as pool:
        results = list(pool.map(lambda ic: run(ns.exe, ns.sram, ic[1][1], ic[1][2], ic[1][3], ic[0] == 0),
                                enumerate(selected)))
    if ns.check:
        golden = json.loads(ns.check.read_text())
        if golden["boot_words_sha256"] != boot_sha:
            print("boot words differ from the golden's")
            return 1
        bad = 0
        for (name, *_), got in zip(selected, results, strict=True):
            same = all(got[k] == golden["cases"][name][k] for k in ("out", "frames"))
            print(f"{name:40s} {'ok' if same else 'DIFFERS'}")
            bad += not same
        print(f"{len(selected) - bad} of {len(selected)} cases equal")
        return 1 if bad else 0
    out = {"source": "w2_out.py: Wave 2 OS v1.24 voice core (image 1 core 1) in sharc-org",
           "boot_words_sha256": boot_sha, "key": [KEY, KEY_OFF], "passes": PASSES,
           "on_pass": ON_PASS, "change_pass": CHANGE_PASS, "off_pass": OFF_PASS,
           "capture": {"out": f"DM({BUS:#x}..+8) raw at the end of the pass, 8 x 8 hex digits per pass from {FIRST}",
                       "frames": f"DM({FRAMES:#x}..+8) raw at the end of the pass, likewise",
                       "shaper": f"DM({SHAPER:#x}..+{SHAPER_LEN}) raw at pass {ON_PASS}",
                       "gain": f"DM({GAIN:#x}) raw at pass {ON_PASS}"},
           "shaper": results[0].pop("shaper"), "gain": results[0].pop("gain"), "cases": {}}
    for (name, note, overrides, late), r in zip(selected, results, strict=True):
        r["note"] = note
        r["overrides"] = {f"{a:#x}": f"{v:#010x}" for a, v in overrides.items()}
        r["late"] = {f"{a:#x}": f"{v:#010x}" for a, v in late.items()}
        out["cases"][name] = r
        print(f"{name:40s} last out {r['out'][-64:-56]}")
    if ns.json:
        ns.json.write_text(json.dumps(out, indent=1), newline="\n")
    return 0


if __name__ == "__main__":
    sys.exit(main())
