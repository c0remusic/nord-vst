"""Capture the Wave 2 pitch goldens in the SHARC oracle (wave2-port ticket 17).

The voice core's pitch block (0x1257A6..0x1257FC, channel 0) sums fixed-point pitch terms (the key,
the tune word, the third envelope through its pitch depth...), clips the sum and reads it through
an interpolated table: DM(0xC23A3) is the clipped sum, DM(0xC23A5) the oscillator's increment,
read by the oscillator routine 0x12142D (docs/research/wave2-firmware.md 2.2.12, 2.2.13).

Each case replays into the voice core (`w2_oracle.py`, port 0x6200401C core 1) the boot's DSP
words, the case's words before pass 0 (and some before pass 3000), the ARM's key on for one note
before pass 2500 and its key off before pass 3700 (as `w2_env.py`). The words are ones the ARM was
seen writing: the third envelope's pitch target (CC 44 = 96: DM(0xC1CEE) = 0x30000000), its
amount (CC 45, DM(0xC1CF8)), its hold mode (CC 46, DM(0xC1B34)) and times (CC 42 / 43,
DM(0xC1B28) / DM(0xC1B29)), the tune word DM(0xC1CEA) (CC 36 = 0 writes 0xFF800000, CC 37 = 0
writes 0xE7800000), and key words of other notes (byte 2: semitones from MIDI 60).

Per pass from 2496 to 4499 it records DM(0xC23A3) and DM(0xC23A5); over all passes a SHA-256 of
the voice's frames (words 80..87 of 0xC0000). It also records the pitch table the block reads,
DM(0xC0709..0xC086A) (index -176..177 around DM(0xC19EA) = 0xC07B9), as the image leaves it.

    py -3.13 -I tools/wave2/w2_pitch.py SHARC_ORG_EXE W2_VOICE_CORE_SRAM --json OUT
    py -3.13 -I tools/wave2/w2_pitch.py SHARC_ORG_EXE W2_VOICE_CORE_SRAM --check GOLDEN [--case NAME]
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
BOOT = HERE.parents[1] / "docs/research/data/wave2/boot-core1-words.txt"
ORACLE = HERE / "w2_oracle.py"
KEY, KEY_OFF = 0xC222C, 0x08007000
ON_PASS, CHANGE_PASS, OFF_PASS, PASSES = 2500, 3000, 3700, 4500
FIRST = ON_PASS - 4
FRAMES = 0xC0050
SUM, PITCH = 0xC23A3, 0xC23A5
TABLE, TABLE_LEN = 0xC0709, 0x162

ROUTE, AMOUNT, HOLD, ATTACK, DECAY, TUNE = 0xC1CEE, 0xC1CF8, 0xC1B34, 0xC1B28, 0xC1B29, 0xC1CEA
PITCH_DEPTH = 0x30000000  # CC 44 = 96
# CC 45's words (ticket 15), CC 42 / 43 time words (v - 64) << 24
AMOUNT_WORDS = {0: 0xBF800000, 32: 0xBF000000, 64: 0x00000000, 96: 0x3F000000, 127: 0x3F800000}


def key_on(note: int) -> int:
    return 0x0B007000 | (((note - 60) & 0xFF) << 16)


def time_word(v: int) -> int:
    return ((v - 64) << 24) & 0xFFFFFFFF


Case = tuple[str, int, dict[int, int], dict[int, int]]  # name, note, words at pass 0, at CHANGE_PASS


def cases() -> list[Case]:
    route = {ROUTE: PITCH_DEPTH}
    out: list[Case] = [("default", 60, {}, {})]
    out += [(f"note={n}", n, {}, {}) for n in (36, 48, 72, 84)]
    out += [(f"pitch,amount={v}", 60, route | {AMOUNT: w}, {}) for v, w in AMOUNT_WORDS.items()]
    out += [(f"pitch,hold,amount={v}", 60, route | {HOLD: 1, AMOUNT: w}, {}) for v, w in AMOUNT_WORDS.items()]
    out += [(f"pitch,hold,attack={a},decay={d}", 60,
             route | {HOLD: 1, AMOUNT: AMOUNT_WORDS[127], ATTACK: time_word(a), DECAY: time_word(d)}, {})
            for a in (32, 64, 96) for d in (0, 64, 127)]
    # the clip: 0x58000000 is 88 semitones
    out += [(f"pitch,hold,amount={v},note={n}", n, route | {HOLD: 1, AMOUNT: AMOUNT_WORDS[v]}, {})
            for v, n in ((127, 108), (127, 96), (0, 12), (0, 24))]
    out += [(f"tune={w:#x}", 60, {TUNE: w}, {}) for w in (0xFF800000, 0xE7800000)]
    out += [("pitch,hold,amount=127,tune=0xe7800000", 60, route | {HOLD: 1, AMOUNT: AMOUNT_WORDS[127], TUNE: 0xE7800000}, {})]
    # changes with the key held: the depth's and the tune's smoothing, the amount's
    out += [("hold,amount=127,route>pitch", 60, {HOLD: 1, AMOUNT: AMOUNT_WORDS[127]}, route),
            ("pitch,hold,amount=127>0", 60, route | {HOLD: 1, AMOUNT: AMOUNT_WORDS[127]}, {AMOUNT: AMOUNT_WORDS[0]}),
            ("tune>0xe7800000", 60, {}, {TUNE: 0xE7800000})]
    return out


def run(exe: str, sram: str, note: int, overrides: dict[int, int], late: dict[int, int], table: bool) -> dict:
    with tempfile.TemporaryDirectory() as tmp:
        script = Path(tmp) / "msgs.txt"
        lines = BOOT.read_text().splitlines()
        lines += [f"0 {a:#x} {v:#x}" for a, v in overrides.items()]
        lines += [f"{CHANGE_PASS} {a:#x} {v:#x}" for a, v in late.items()]
        lines += [f"{ON_PASS} {KEY:#x} {key_on(note):#x}", f"{OFF_PASS} {KEY:#x} {KEY_OFF:#x}"]
        script.write_text("\n".join(lines) + "\n", newline="\n")
        csv_path = Path(tmp) / "out.csv"
        bufs = ["--buf", f"{SUM:#x}:1", "--buf", f"{PITCH:#x}:1", "--buf", f"{FRAMES:#x}:8"]
        if table:
            bufs += ["--buf", f"{TABLE:#x}:{TABLE_LEN:#x}"]
        subprocess.run([sys.executable, "-I", str(ORACLE), exe, sram, "--passes", str(PASSES),
                        "--msg-base", "0", "--msg-script", str(script), *bufs, "--csv", str(csv_path)],
                       check=True, capture_output=True)
        words = {"0": [""] * (PASSES - FIRST), "1": [""] * (PASSES - FIRST)}
        tab = [""] * TABLE_LEN
        frames = hashlib.sha256()
        for r in csv.DictReader(csv_path.open()):
            p, ch, raw = int(r["pass"]), r["channel"], r["raw"][2:]
            if ch in words and p >= FIRST:
                words[ch][p - FIRST] = raw
            elif ch == "2":
                frames.update(bytes.fromhex(raw))
            elif ch == "3" and p == ON_PASS:
                tab[int(r["index"])] = raw
    if "" in words["0"] or "" in words["1"] or (table and "" in tab):
        raise RuntimeError(f"the oracle stopped before pass {PASSES}")
    out = {"sum": "".join(words["0"]), "pitch": "".join(words["1"]), "frames_sha256": frames.hexdigest()}
    if table:
        out["table"] = "".join(tab)
    return out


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
            want = golden["cases"][name]
            diff = [k for k in ("sum", "pitch", "frames_sha256") if got[k] != want[k]]
            print(f"{name:40s} {'ok' if not diff else 'DIFFERS ' + ' '.join(diff)}")
            bad += bool(diff)
        print(f"{len(selected) - bad} of {len(selected)} cases equal")
        return 1 if bad else 0
    out = {"source": "w2_pitch.py: Wave 2 OS v1.24 voice core (image 1 core 1) in sharc-org",
           "boot_words_sha256": boot_sha, "key": [KEY, KEY_OFF], "passes": PASSES,
           "on_pass": ON_PASS, "change_pass": CHANGE_PASS, "off_pass": OFF_PASS,
           "capture": {"sum": f"DM({SUM:#x}) raw, 8 hex digits per pass from {FIRST}",
                       "pitch": f"DM({PITCH:#x}) raw, likewise",
                       "frames_sha256": f"SHA-256 of the raw words DM({FRAMES:#x}..+8) of every pass",
                       "table": f"DM({TABLE:#x}..+{TABLE_LEN:#x}) raw at pass {ON_PASS}"},
           "table": results[0].pop("table"), "cases": {}}
    for (name, note, overrides, late), r in zip(selected, results, strict=True):
        r.pop("table", None)
        r["note"] = note
        r["overrides"] = {f"{a:#x}": f"{v:#010x}" for a, v in overrides.items()}
        r["late"] = {f"{a:#x}": f"{v:#010x}" for a, v in late.items()}
        out["cases"][name] = r
        print(f"{name:40s} last pitch {r['pitch'][-8:]}")
    if ns.json:
        ns.json.write_text(json.dumps(out, indent=1), newline="\n")
    return 0


if __name__ == "__main__":
    sys.exit(main())
