"""Capture the Wave 2 sample filter goldens in the SHARC oracle (wave2-port ticket 74).

The sample voice routine 0x1243A9 runs once per voice per pass in bank 4 and ends with the sample
filter 0x1245E4..0x12471A (wave2-firmware.md 2.2.69, 2.2.70). Voice 0 (I2 = 0xC23C2, voice
block I4 = DM(-18, I3) = 0xE2DC2) filters its eight samples DM(0xC23B3..0xC23BA) in place: four
samples, two lanes (PEx, PEy) interleaved. A gain and lane mix follows (0x12471B..0x12474B) and
the channel filter 0x124D66 rewrites the same words later in the pass, so the samples are read
with a trace on voice 0's line: the input at the filter's first instruction 0x1245E4, the output
at the instruction after it, 0x12471B (two runs of the same script: one trace range each).

Nothing on the DSP writes the routine's sample buffer DM(0xC0100 + 4 v) (ticket 73), so a message
before each pass feeds voice 0's four words; the voice's interpolator turns them into the
filter's input, which the goldens record as read.

The key-on (0x1204A9..0x1204D8) zeroes the filter's six states and writes the cutoff and the type
to the voice block; the goldens record the block DM(0xE2DA2..+22) at the end of the key on's
pass and the next, the coefficient tables DM(0xC1052..+0x82) and DM(0xC10D3..+0x82) (the index
runs -64..65 around 0xC1092 and 0xC1113) and the clip word DM(0xC2BC8..+2).

The words come from `bank4-core1-words.txt` (the ARM's sample bank, `w2_smpflt_words.py
--bank-words`) at pass 100 and the four filter words at pass 200, in the values the ARM writes
(`smpflt-words.json`).

    py -3.13 -I tools/wave2/w2_smpflt.py SHARC_ORG_EXE W2_VOICE_CORE_SRAM --json OUT
    py -3.13 -I tools/wave2/w2_smpflt.py SHARC_ORG_EXE W2_VOICE_CORE_SRAM --check GOLDEN [--case NAME]
"""

from __future__ import annotations

import argparse
import csv
import hashlib
import json
import struct
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
from w2_pitch import BOOT, ORACLE  # noqa: E402

BANK = BOOT.parent / "bank4-core1-words.txt"
WORDS_TEXT = BOOT.read_text() + BANK.read_text()  # the boot's words, then the bank's

KEY = 0xC222C
WORDS_PASS, FEED_PASS, ON_PASS, FIRST, PASSES = 200, 250, 300, 296, 500
SAMPLES, ENTRY, EXIT, VOICE0 = 0xC23B3, 0x1245E4, 0x12471B, 0xC23C2
FEED = 0xC0100
BLOCK, BLOCK_LEN = 0xE2DA2, 22
TABLE_A, TABLE_B, TABLE_LEN = 0xC1052, 0xC10D3, 0x82
CLIP = 0xC2BC8
TYPE, KBD, FREQ, VELAMT = 0xC1B35, 0xC1B36, 0xC1B37, 0xC1C27


def key_on(note: int, vel: int) -> int:
    return 0x0B000000 | (((note - 60) & 0xFF) << 16) | (vel << 8)


def kbd_word(k: int) -> int:
    return (-(k << 31) // 3) & 0xFFFFFFFF


def f2w(x: float) -> int:
    return struct.unpack("<I", struct.pack("<f", x))[0]


def feed(kind: str) -> list[int]:
    """Voice 0's four buffer words per pass from FEED_PASS: a noise (an LCG), louder, or a step."""
    out, s = [], 12345
    for p in range(FEED_PASS, PASSES):
        for _ in range(4):
            s = (s * 1103515245 + 12345) & 0x7FFFFFFF
            noise = s / 0x40000000 - 1.0
            out.append(f2w({"noise": 0.9 * noise, "loud": 3.0 * noise, "step": 0.5 if p >= ON_PASS + 8 else 0.0}[kind]))
    return out


# name, note, velocity, type word, freq value, kbd value, velamt value, feed
Case = tuple[str, int, int, int, int, int, int, str]


def cases() -> list[Case]:
    return [("type=0", 60, 100, 0, 64, 0, 0, "noise"),
            ("type=1", 60, 100, 1, 64, 0, 0, "noise"),
            ("type=-1", 60, 100, -1, 64, 0, 0, "noise"),
            ("type=1,freq=0", 60, 100, 1, 0, 0, 0, "noise"),
            ("type=1,freq=32", 60, 100, 1, 32, 0, 0, "noise"),
            ("type=0,freq=96", 60, 100, 0, 96, 0, 0, "noise"),
            ("type=1,freq=127", 60, 100, 1, 127, 0, 0, "noise"),
            ("type=1,freq=40,loud", 60, 100, 1, 40, 0, 0, "loud"),
            ("type=1,freq=100,loud", 60, 100, 1, 100, 0, 0, "loud"),
            ("type=1,freq=20,step", 60, 100, 1, 20, 0, 0, "step"),
            ("kbd=3,note=36", 36, 100, 1, 64, 3, 0, "noise"),
            ("kbd=3,note=21", 21, 100, 1, 0, 3, 0, "noise"),
            ("kbd=1,note=96", 96, 100, 1, 50, 1, 0, "noise"),
            ("kbd=2,note=108,freq=127", 108, 100, 0, 127, 2, 0, "noise"),
            ("kbd=3,note=72,vel=27,velamt=127", 72, 27, 1, 64, 3, 127, "noise"),
            ("velamt=64,vel=1", 60, 1, 1, 30, 0, 64, "noise"),
            ("freq=127,velamt=127,vel=127", 60, 127, 1, 127, 0, 127, "noise"),
            ("freq=0,velamt=127,vel=127,kbd=3,note=0", 0, 127, 0, 0, 3, 127, "noise")]


def words(c: Case) -> dict[int, int]:
    _, _, _, typ, freq, kbd, velamt, _ = c
    return {TYPE: typ & 0xFFFFFFFF, FREQ: ((freq - 64) << 24) & 0xFFFFFFFF, KBD: kbd_word(kbd), VELAMT: velamt << 24}


def parse_trace(text: str) -> dict[int, dict[int, str]]:
    """Per pass, per I2 of a line, the eight sample words (sharc-org prints a pass's trace after its 'pass N:')."""
    out: dict[int, dict[int, str]] = {}
    for line in text.splitlines():
        if line.startswith("pass "):
            current = out.setdefault(int(line.split()[1][:-1]), {})
        elif line.startswith("  trace pc"):
            t = line.split()  # ... I i0 i1 i2 ... DM addr w0..w7
            current[int(t[t.index("I") + 3], 16)] = "".join(f"{int(x, 16):08x}" for x in t[t.index("DM") + 2:])
    return out


def run(exe: str, sram: str, c: Case, tables: bool) -> dict:
    name, note, vel, *_, kind = c
    with tempfile.TemporaryDirectory() as tmp:
        script = Path(tmp) / "msgs.txt"
        lines = WORDS_TEXT.splitlines()
        lines += [f"{WORDS_PASS} {a:#x} {v:#x}" for a, v in words(c).items()]
        lines += [f"{FEED_PASS + i // 4} {FEED + i % 4:#x} {w:#x}" for i, w in enumerate(feed(kind))]
        lines.append(f"{ON_PASS} {KEY:#x} {key_on(note, vel):#x}")
        script.write_text("\n".join(lines) + "\n", newline="\n")
        csv_path = Path(tmp) / "out.csv"
        bufs = ["--buf", f"{BLOCK:#x}:{BLOCK_LEN}"]
        if tables:
            bufs += ["--buf", f"{TABLE_A:#x}:{TABLE_LEN:#x}", "--buf", f"{TABLE_B:#x}:{TABLE_LEN:#x}",
                     "--buf", f"{CLIP:#x}:2"]
        trace = {}
        for pc, extra in ((ENTRY, [*bufs, "--csv", str(csv_path)]), (EXIT, [])):
            r = subprocess.run([sys.executable, "-I", str(ORACLE), exe, sram, "--passes", str(PASSES),
                                "--msg-base", "0", "--msg-script", str(script), *extra,
                                "--trace", f"{pc:#x}:{pc:#x}:{16 * PASSES + 16}", "--trace-dm", f"{SAMPLES:#x}:8"],
                               check=True, capture_output=True, text=True)
            trace[pc] = parse_trace(r.stdout)
        block = {ON_PASS: [""] * BLOCK_LEN, ON_PASS + 1: [""] * BLOCK_LEN}
        tab = {"1": [""] * TABLE_LEN, "2": [""] * TABLE_LEN, "3": ["", ""]}
        for row in csv.DictReader(csv_path.open()):
            p, ch, raw = int(row["pass"]), row["channel"], row["raw"][2:]
            if ch == "0" and p in block:
                block[p][int(row["index"])] = raw
            elif ch in tab and p == ON_PASS:
                tab[ch][int(row["index"])] = raw
    ins, outs = ([trace[pc].get(p, {}).get(VOICE0, "-" * 64) for p in range(FIRST, PASSES)] for pc in (ENTRY, EXIT))
    missing = [p for p in range(FIRST, PASSES) if p != ON_PASS and any(VOICE0 not in trace[pc].get(p, {}) for pc in trace)]
    if missing:  # the voice routine skips only the key on's pass (run)
        raise RuntimeError(f"{name}: no voice 0 line at passes {missing[:4]}...")
    if "" in block[ON_PASS] + block[ON_PASS + 1] or (tables and "" in sum(tab.values(), [])):
        raise RuntimeError(f"{name}: the oracle stopped before pass {PASSES}")
    out = {"in": "".join(ins), "out": "".join(outs), "block_on": "".join(block[ON_PASS]),
           "block_next": "".join(block[ON_PASS + 1])}
    if tables:
        out["table_a"], out["table_b"], out["clip"] = ("".join(tab[k]) for k in ("1", "2", "3"))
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
    sha = hashlib.sha256(WORDS_TEXT.encode()).hexdigest()
    selected = [c for c in cases() if not ns.case or c[0] in ns.case]
    with ThreadPoolExecutor(ns.jobs) as pool:
        results = list(pool.map(lambda ic: run(ns.exe, ns.sram, ic[1], ic[0] == 0), enumerate(selected)))
    if ns.check:
        golden = json.loads(ns.check.read_text())
        if golden["words_sha256"] != sha:
            print("boot or bank words differ from the golden's")
            return 1
        bad = 0
        for c, got in zip(selected, results, strict=True):
            want = golden["cases"][c[0]]
            diff = [k for k in ("in", "out", "block_on", "block_next") if got[k] != want[k]]
            diff += [k for k in ("table_a", "table_b", "clip") if k in got and got[k] != golden[k]]
            print(f"{c[0]:40s} {'ok' if not diff else 'DIFFERS ' + ' '.join(diff)}")
            bad += bool(diff)
        print(f"{len(selected) - bad} of {len(selected)} cases equal")
        return 1 if bad else 0
    out = {"source": "w2_smpflt.py: Wave 2 OS v1.24 voice core (image 1 core 1) in sharc-org, bank 4",
           "words_sha256": sha, "key": KEY, "passes": PASSES, "words_pass": WORDS_PASS, "feed_pass": FEED_PASS,
           "on_pass": ON_PASS, "first": FIRST,
           "capture": {"in": f"DM({SAMPLES:#x}..+8) at pc {ENTRY:#x} for I2 = {VOICE0:#x}, 8 x 8 hex digits per "
                             f"pass from {FIRST} ('-': not run)",
                       "out": f"the same words at pc {EXIT:#x}",
                       "block_on": f"DM({BLOCK:#x}..+{BLOCK_LEN}) at the end of pass {ON_PASS}",
                       "block_next": f"the same at the end of pass {ON_PASS + 1}",
                       "table_a": f"DM({TABLE_A:#x}..+{TABLE_LEN:#x}) at pass {ON_PASS}",
                       "table_b": f"DM({TABLE_B:#x}..+{TABLE_LEN:#x}) at pass {ON_PASS}",
                       "clip": f"DM({CLIP:#x}..+2) at pass {ON_PASS}"},
           "cases": {}}
    for k in ("table_a", "table_b", "clip"):
        out[k] = results[0].pop(k)
    for c, r in zip(selected, results, strict=True):
        name, note, vel, typ, freq, kbd, velamt, kind = c
        r.update(note=note, vel=vel, type=typ, freq=freq, kbd=kbd, velamt=velamt, feed=kind)
        out["cases"][name] = r
        print(f"{name:40s} block {r['block_next'][:32]} out {r['out'][-64:-48]}")
    if ns.json:
        ns.json.write_text(json.dumps(out, indent=1), newline="\n")
    return 0


if __name__ == "__main__":
    sys.exit(main())
