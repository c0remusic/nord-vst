"""Capture the Wave 2 filter goldens in the SHARC oracle (wave2-port tickets 19, 20).

The channel's filter 0x124D66 (channel 0: I3 = 0xC2C46, I4 = 0xC23C2) runs after the oscillator
routine on the same pass and rewrites its eight output words DM(0xC23B3..0xC23BA) in place: two
cascaded two-pole stages per lane, clipped, with coefficients from two interpolated tables and a
reciprocal square root (docs/research/wave2-firmware.md 2.2.15). Nothing else writes those words
before the pass ends, so the output is read with --buf at the end of the pass.

It reads four words written earlier in the same pass: DM(0xC2C28 + lane), the cutoff
coefficient (the pitch block's PEy half, 0x1257F3), and DM(0xC2C2A + lane), the table position
(the control block, 0x125E5E). The goldens record them, read at the end of the pass (equal to
what the filter reads: run), to hold their producers' ports (ticket 20, 2.2.16) to them too.

The cases are some of `w2_pitch.py`'s (the oscillator's input path) and cases that move the
filter's words: the CC 60 word DM(0xC1CF1) (`v / 127 - 0.5`, the values the ARM was seen
writing), the cutoff base word DM(0xC1CEB) (chosen words; the boot leaves 0x52000000), the
second envelope's amount DM(0xC1CF9) (CC 62 = 127, which reaches the cutoff: ticket 16), two
changes with the key held, and a base below the cutoff's clip. Per pass from 2496 to 4499 it records the eight output words (in
address order: sample 0 lanes 0, 1, sample 1...), and per pass from 0 the four input words (the
filter runs from pass 17, and its states keep the history: run). It also records the three
tables, as the image leaves them: the filter's gain and damping tables and the cutoff table.

    py -3.13 -I tools/wave2/w2_filter.py SHARC_ORG_EXE W2_VOICE_CORE_SRAM --json OUT
    py -3.13 -I tools/wave2/w2_filter.py SHARC_ORG_EXE W2_VOICE_CORE_SRAM --check GOLDEN [--case NAME]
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
from w2_pitch import BOOT, CHANGE_PASS, FIRST, KEY, KEY_OFF, OFF_PASS, ON_PASS, ORACLE, PASSES, cases as pitch_cases, key_on  # noqa: E402

OUT, WORDS = 0xC23B3, 0xC2C28
GAIN_TABLE, DAMP_TABLE, TABLE_LEN = 0xC0CCB, 0xC0FD1, 0x101  # I6, I7 of the routine; index 0..255 and the next
CUTOFF_TABLE, CUTOFF_LEN = 0xC0B81, 0xA6  # the pitch block's I7 from pass 1, 0xC0BD3; index -82..83
RES, CUTOFF, AMOUNT2 = 0xC1CF1, 0xC1CEB, 0xC1CF9
RES_WORDS = {0: 0xBF000000, 32: 0xBE7DFBF8, 64: 0x3B810200, 96: 0x3E83060C, 127: 0x3F000000}
PITCH_CASES = ("default", "note=36", "note=84", "pitch,hold,amount=127", "pitch,hold,amount=127,note=108")

Case = tuple[str, int, dict[int, int], dict[int, int]]


def cases() -> list[Case]:
    out: list[Case] = [c for c in pitch_cases() if c[0] in PITCH_CASES]
    out += [(f"res={v}", 60, {RES: w}, {}) for v, w in RES_WORDS.items()]
    out += [(f"cutoff={w:#x}", 60, {CUTOFF: w}, {}) for w in (0x20000000, 0x30000000, 0x40000000)]
    low = {CUTOFF: 0x20000000}
    out += [("cutoff=0x20000000,res=127", 60, low | {RES: RES_WORDS[127]}, {}),
            ("cutoff=0x20000000,env2=127", 60, low | {AMOUNT2: 0x3F800000}, {}),
            ("cutoff=0x20000000,env2=127,res=96", 72, low | {AMOUNT2: 0x3F800000, RES: RES_WORDS[96]}, {}),
            ("res>127", 60, {}, {RES: RES_WORDS[127]}),
            ("cutoff>0x20000000", 60, {}, low),
            ("cutoff=0xb0000000", 60, {CUTOFF: 0xB0000000}, {})]  # below the clip: the table's negative end
    return out


def run(exe: str, sram: str, note: int, overrides: dict[int, int], late: dict[int, int], tables: bool) -> dict:
    with tempfile.TemporaryDirectory() as tmp:
        script = Path(tmp) / "msgs.txt"
        lines = BOOT.read_text().splitlines()
        lines += [f"0 {a:#x} {v:#x}" for a, v in overrides.items()]
        lines += [f"{CHANGE_PASS} {a:#x} {v:#x}" for a, v in late.items()]
        lines += [f"{ON_PASS} {KEY:#x} {key_on(note):#x}", f"{OFF_PASS} {KEY:#x} {KEY_OFF:#x}"]
        script.write_text("\n".join(lines) + "\n", newline="\n")
        csv_path = Path(tmp) / "out.csv"
        bufs = ["--buf", f"{OUT:#x}:8", "--buf", f"{WORDS:#x}:4"]
        if tables:
            bufs += ["--buf", f"{GAIN_TABLE:#x}:{TABLE_LEN:#x}", "--buf", f"{DAMP_TABLE:#x}:{TABLE_LEN:#x}",
                     "--buf", f"{CUTOFF_TABLE:#x}:{CUTOFF_LEN:#x}"]
        subprocess.run([sys.executable, "-I", str(ORACLE), exe, sram, "--passes", str(PASSES),
                        "--msg-base", "0", "--msg-script", str(script), *bufs, "--csv", str(csv_path)],
                       check=True, capture_output=True)
        out, words = [""] * (PASSES - FIRST), [""] * PASSES
        tab = {"2": [""] * TABLE_LEN, "3": [""] * TABLE_LEN, "4": [""] * CUTOFF_LEN}
        for r in csv.DictReader(csv_path.open()):
            p, ch = int(r["pass"]), r["channel"]
            if ch in tab and p == ON_PASS:
                tab[ch][int(r["index"])] = r["raw"][2:]
            elif ch == "0" and p >= FIRST:
                out[p - FIRST] += r["raw"][2:]
            elif ch == "1":
                words[p] += r["raw"][2:]
    if any(len(x) != 64 for x in out) or any(len(x) != 32 for x in words):
        raise RuntimeError(f"the oracle stopped before pass {PASSES}")
    # The key on's pass runs neither the oscillator nor the filter on the channel (run): "-" x 64.
    out[ON_PASS - FIRST] = "-" * 64
    r = {"out": "".join(out), "words": "".join(words)}
    if tables:
        r["gain_table"], r["damp_table"], r["cutoff_table"] = "".join(tab["2"]), "".join(tab["3"]), "".join(tab["4"])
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
            want = golden["cases"][name]
            diff = [k for k in ("out", "words") if got[k] != want[k]]
            print(f"{name:40s} {'ok' if not diff else 'DIFFERS ' + ' '.join(diff)}")
            bad += bool(diff)
        print(f"{len(selected) - bad} of {len(selected)} cases equal")
        return 1 if bad else 0
    out = {"source": "w2_filter.py: Wave 2 OS v1.24 voice core (image 1 core 1) in sharc-org",
           "boot_words_sha256": boot_sha, "key": [KEY, KEY_OFF], "passes": PASSES,
           "on_pass": ON_PASS, "change_pass": CHANGE_PASS, "off_pass": OFF_PASS,
           "capture": {"out": f"DM({OUT:#x}..+8) raw at the end of the pass, 8 x 8 hex digits per pass from {FIRST}",
                       "words": f"DM({WORDS:#x}..+4) raw at the end of the pass, 4 x 8 hex digits per pass from 0",
                       "gain_table": f"DM({GAIN_TABLE:#x}..+{TABLE_LEN:#x}) raw at pass {ON_PASS}",
                       "damp_table": f"DM({DAMP_TABLE:#x}..+{TABLE_LEN:#x}) raw at pass {ON_PASS}",
                       "cutoff_table": f"DM({CUTOFF_TABLE:#x}..+{CUTOFF_LEN:#x}) raw at pass {ON_PASS}"},
           "gain_table": results[0].pop("gain_table"), "damp_table": results[0].pop("damp_table"),
           "cutoff_table": results[0].pop("cutoff_table"),
           "cases": {}}
    for (name, note, overrides, late), r in zip(selected, results, strict=True):
        r["note"] = note
        r["overrides"] = {f"{a:#x}": f"{v:#010x}" for a, v in overrides.items()}
        r["late"] = {f"{a:#x}": f"{v:#010x}" for a, v in late.items()}
        out["cases"][name] = r
        print(f"{name:40s} last out {r['out'][-64:-56]} words {r['words'][-32:]}")
    if ns.json:
        ns.json.write_text(json.dumps(out, indent=1), newline="\n")
    return 0


if __name__ == "__main__":
    sys.exit(main())
