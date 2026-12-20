"""The Wave 2 table ensemble routine 0x1241F5 (bank 0 waves 41, 42, 44: catalog types 20, 21, 22),
played in the SHARC oracle (wave2-port ticket 94).

Selecting bank 0 wave 41, 42 or 44 makes the ARM write the routine word DM(0xC1B0A) = 0x861241F5,
a wave table record into the voice's directory and data (as a bank 2 selection does, w2_wavetable.py:
wave 41 FullOrganPlus, 42 SawBright, 44 SqrBright, found by matching every word), and channel 0..2's
record: eight ratio pairs, every mix weight 0.70711 and the output gain 0.125 (run). Wave 43 is
another routine, 0x121C68 (w2_osc.py). This tool runs the ARM (`w2_boot.py`, carriers of
w2_smpflt_words.py: CC 13 = bank 0, CC 12 = wave, after a note on), checks every captured record word
against the image (equal, or lost the way `w2_ports.pairs` loses it), puts the record's and the
interpolation table's words in place, and replays boot words, the selection's words at pass 100 and
the key word at pass 300, with the control base DM(0xC1CF0) (OSC CTRL, CC 38) at pass 0 and moved at
pass 600 where a case says so.

Per pass from 295 the golden holds voice 0's words DM(0xC2370..0xC23C8) at the routine's last
instruction 0x1243A8 (I2 = 0xC23C2): the table entry, the four oscillators' increments and half-rate
samples (DM(0xC238A + 6o + l), + 2, + 4), the pitch increment, the shape word DM(0xC23BB), the eight
samples and the three filter sections' state; and the four oscillators' phases DM(0xC26E2..0xC26E9)
(the stacked routines' table, DM(DM(-22, I3) - 32)) at the end of the pass.

    uv run --no-project --python 3.13 --with unicorn --with capstone python -I tools/wave2/w2_ensemble.py \\
        W2_CODE --sram W2_SRAM --oracle SHARC_ORG_EXE --voice W2_VOICE_CORE_SRAM (--json OUT | --check GOLDEN)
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
from w2_pitch import BOOT, ORACLE  # noqa: E402
from w2_smpflt import parse_trace  # noqa: E402
from w2_smpflt_words import NOTE, _All, carry, cc  # noqa: E402
from w2_wavetable import (FIRST, KEY, ON_PASS, PASSES, STATE, STATE_WORDS, VOICE0, WORDS_PASS,  # noqa: E402
                          check_capture, key_word, poly_words, record_words, records)
from w2_wheel import run  # noqa: E402

LAST = 0x1243A8
STACK, STACK_WORDS = 0xC26E2, 8
BASE, LATE_PASS = 0xC1CF0, 600
# name, wave, note, base at pass 0, base at LATE_PASS (None: unchanged)
CASES = [(f"wave{w},note={n}", w, n, None, None) for w in (41, 42, 44) for n in (36, 60, 96)] + [
    ("wave42,base=0.8", 42, 60, 0x3F4CCCCD, None),     # shape word 1: the widest spread
    ("wave42,base=-0.3", 42, 60, 0xBE99999A, None),
    ("wave44,base>0.4", 44, 60, None, 0x3ECCCCCD),     # the shape moving while the note plays
]


def select(code_path: str, sram: str, code: bytes, wave: int) -> tuple[dict[int, int], int, str]:
    """The ARM's words for bank 0 `wave`, the record's in place of the capture's; and the record."""
    events = run(code_path, sram, [NOTE, cc(13, 0), cc(12, wave)], carry(0xA8, 0x5A), _All())
    captured = {a: v for e in events[1:] for a, v in e.items()}
    recs = records(code)
    found = [i for i, r in enumerate(recs)
             if all(captured.get(a) == v for a, v in record_words(code, r).items())]
    if len(found) != 1:
        raise RuntimeError(f"wave {wave}: {len(found)} records match the captured upload")
    want = record_words(code, recs[found[0]])
    equal, lost = check_capture(captured, want)
    return captured | want, found[0], (f"record {found[0]} {recs[found[0]]['name']}: {equal} words captured as "
                                       f"written, {lost} lost and restored; routine word "
                                       f"{captured.get(0xC1B0A, 0):#010x}")


def play(exe: str, voice: str, words: dict[int, int], note: int, base: int | None, late: int | None) -> dict:
    lines = BOOT.read_text().splitlines()
    if base is not None:
        lines.append(f"0 {BASE:#x} {base:#x}")
    lines += [f"{WORDS_PASS} {a:#x} {v:#x}" for a, v in words.items()]
    lines.append(f"{ON_PASS} {KEY:#x} {key_word(note):#x}")
    if late is not None:
        lines.append(f"{LATE_PASS} {BASE:#x} {late:#x}")
    with tempfile.TemporaryDirectory() as tmp:
        script = Path(tmp) / "msgs.txt"
        script.write_text("\n".join(lines) + "\n", newline="\n")
        csv_path = Path(tmp) / "stack.csv"
        r = subprocess.run([sys.executable, "-I", str(ORACLE), exe, voice, "--passes", str(PASSES),
                            "--msg-base", "0", "--msg-script", str(script), "--buf", f"{STACK:#x}:{STACK_WORDS}",
                            "--csv", str(csv_path), "--trace", f"{LAST:#x}:{LAST:#x}:{8 * PASSES}",
                            "--trace-dm", f"{STATE:#x}:{STATE_WORDS}"],
                           check=True, capture_output=True, text=True)
        stack: dict[int, list[str]] = {}
        for row in csv.DictReader(csv_path.open()):
            stack.setdefault(int(row["pass"]), []).append(row["raw"][2:])
    per_pass = {p: lanes[VOICE0] for p, lanes in parse_trace(r.stdout).items() if VOICE0 in lanes}
    missing = [p for p in range(FIRST, PASSES) if p not in per_pass and p != ON_PASS]
    if missing:  # the oscillator routines skip only the key on's pass (run)
        raise RuntimeError(f"no voice 0 line at passes {missing[:4]}...")
    if any(len(stack.get(p, [])) != STACK_WORDS for p in range(FIRST, PASSES)):
        raise RuntimeError("the stack buffer is short")
    return {"out": [per_pass.get(p, "-" * 8 * STATE_WORDS) for p in range(FIRST, PASSES)],
            "stack": ["".join(stack[p]) for p in range(FIRST, PASSES)]}


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawTextHelpFormatter)
    ap.add_argument("code")
    ap.add_argument("--sram", required=True)
    ap.add_argument("--oracle", required=True)
    ap.add_argument("--voice", required=True)
    ap.add_argument("--jobs", type=int, default=4)
    ap.add_argument("--json", type=Path)
    ap.add_argument("--check", type=Path)
    ns = ap.parse_args(argv)
    if not (ns.json or ns.check):
        ap.error("--json or --check")
    code = Path(ns.code).read_bytes()
    poly = poly_words(code)
    waves = sorted({c[1] for c in CASES})
    with ThreadPoolExecutor(ns.jobs) as ex:
        selections = dict(zip(waves, ex.map(lambda w: select(ns.code, ns.sram, code, w), waves)))
        for w, (_, _, note) in selections.items():
            print(f"wave {w}: {note}")
        outs = list(ex.map(lambda c: play(ns.oracle, ns.voice, poly | selections[c[1]][0], c[2], c[3], c[4]), CASES))
    cases = []
    for (name, w, n, base, late), out in zip(CASES, outs):
        words = poly | selections[w][0]
        sha = hashlib.sha256(json.dumps(sorted(words.items())).encode() + BOOT.read_bytes()
                             + f"{key_word(n):#x} {base} {late}".encode()).hexdigest()
        cases.append({"name": name, "wave": w, "record": selections[w][1], "note": n,
                      "base": None if base is None else f"{base:#010x}",
                      "late": None if late is None else f"{late:#010x}",
                      "key_word": f"{key_word(n):#010x}", "words_sha256": sha} | out)
    if ns.check:
        golden = json.loads(ns.check.read_text())
        want = {c["name"]: c for c in golden["cases"]}
        differ = [c["name"] for c in cases if want.get(c["name"]) != c]
        print(f"DIFFERS from the golden: {differ}" if differ else f"{len(cases)} cases equal to the golden")
        return 1 if differ else 0
    ns.json.write_text(json.dumps({
        "source": "w2_ensemble.py: Wave 2 OS v1.24 ARM (unicorn) selects bank 0 wave W; voice core "
                  "(image 1 core 1) in sharc-org; the interpolation table and the records from the ARM image",
        "words_pass": WORDS_PASS, "on_pass": ON_PASS, "first": FIRST, "late_pass": LATE_PASS,
        "capture": {"out": f"DM({STATE:#x}..+{STATE_WORDS}) at pc {LAST:#x} for I2 = {VOICE0:#x}, "
                           f"{STATE_WORDS} x 8 hex digits per pass from {FIRST} ('-': not run, the key on's pass)",
                    "stack": f"DM({STACK:#x}..+{STACK_WORDS}) at the end of each pass from {FIRST}"},
        "cases": cases}, indent=1), newline="\n")
    return 0


if __name__ == "__main__":
    sys.exit(main())
