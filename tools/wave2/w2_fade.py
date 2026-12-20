"""Capture the Wave 2 voice fade goldens in the SHARC oracle (wave2-port ticket 23).

0x12553D..0x125579 runs once per pass (and three more times, for the other buses' gains) and
writes the gain DM(0xC19B8) that the bus reader 0x1278C1 scales the voices' bus by
(docs/research/wave2-firmware.md 2.2.18, 2.2.19). It runs in SIMD: the PEx lane watches the word
DM(0xC1B0A) and the PEy lane DM(0xC1B0B), channel 0's two routine words (0x8412142D and
0x84124D66 at boot: the oscillator 0x12142D and the filter 0x124D66). When a lane's word differs
from the routine it is running, its level fades out, the routine is swapped, and it fades back in;
the gain is the product of the two lanes' levels.

The cases write the routine words at a pass (the boot's words otherwise): the boot alone, a
swap of the oscillator routine (to 0x1214CF, which the oracle runs), a word put back during the
fade out, a swap during the boot's fade in, a word with the top bit clear, a PEy word alone, and
both at once. Per pass from 0 to 899 it records the state DM(0xC19B4..0xC19BF) (twelve words:
the running routine, the pending one, the gain, the level, the counter and the step, PEx then
PEy each), and the constants DM(0xC19A6..0xC19B1) at pass 0.

    py -3.13 -I tools/wave2/w2_fade.py SHARC_ORG_EXE W2_VOICE_CORE_SRAM --json OUT
    py -3.13 -I tools/wave2/w2_fade.py SHARC_ORG_EXE W2_VOICE_CORE_SRAM --check GOLDEN [--case NAME]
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

PASSES = 900
STATE, STATE_LEN = 0xC19B4, 12
CONST, CONST_LEN = 0xC19A6, 12
WORD_X, WORD_Y = 0xC1B0A, 0xC1B0B
OSC2 = 0x841214CF

Case = tuple[str, list[tuple[int, int, int]]]


def cases() -> list[Case]:
    return [("boot", []),
            ("swap", [(400, WORD_X, OSC2)]),
            ("swap,back", [(400, WORD_X, OSC2), (500, WORD_X, 0x8412142D)]),
            ("swap,during fade in", [(100, WORD_X, OSC2)]),
            ("top bit clear", [(400, WORD_X, 0x00001234)]),
            ("pey word", [(400, WORD_Y, 0x84120000)]),
            ("both", [(400, WORD_X, OSC2), (400, WORD_Y, 0x00001234)])]


def run(exe: str, sram: str, writes: list[tuple[int, int, int]]) -> dict:
    with tempfile.TemporaryDirectory() as tmp:
        script = Path(tmp) / "msgs.txt"
        lines = BOOT.read_text().splitlines() + [f"{p} {a:#x} {v:#x}" for p, a, v in writes]
        script.write_text("\n".join(lines) + "\n", newline="\n")
        csv_path = Path(tmp) / "out.csv"
        subprocess.run([sys.executable, "-I", str(ORACLE), exe, sram, "--passes", str(PASSES),
                        "--msg-base", "0", "--msg-script", str(script),
                        "--buf", f"{STATE:#x}:{STATE_LEN}", "--buf", f"{CONST:#x}:{CONST_LEN}",
                        "--csv", str(csv_path)], check=True, capture_output=True)
        state, const = [""] * PASSES, ""
        for r in csv.DictReader(csv_path.open()):
            p = int(r["pass"])
            if r["channel"] == "0":
                state[p] += r["raw"][2:]
            elif p == 0:
                const += r["raw"][2:]
    if any(len(x) != 8 * STATE_LEN for x in state):
        raise RuntimeError(f"the oracle stopped before pass {PASSES}")
    return {"state": "".join(state), "constants": const}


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
        results = list(pool.map(lambda c: run(ns.exe, ns.sram, c[1]), selected))
    if ns.check:
        golden = json.loads(ns.check.read_text())
        if golden["boot_words_sha256"] != boot_sha:
            print("boot words differ from the golden's")
            return 1
        bad = 0
        for (name, _), got in zip(selected, results, strict=True):
            same = got["state"] == golden["cases"][name]["state"]
            print(f"{name:24s} {'ok' if same else 'DIFFERS'}")
            bad += not same
        print(f"{len(selected) - bad} of {len(selected)} cases equal")
        return 1 if bad else 0
    out = {"source": "w2_fade.py: Wave 2 OS v1.24 voice core (image 1 core 1) in sharc-org",
           "boot_words_sha256": boot_sha, "passes": PASSES,
           "capture": {"state": f"DM({STATE:#x}..+{STATE_LEN}) raw at the end of the pass, "
                                f"{STATE_LEN} x 8 hex digits per pass from 0",
                       "constants": f"DM({CONST:#x}..+{CONST_LEN}) raw at pass 0",
                       "writes": "pass:address:word, written before that pass runs"},
           "constants": results[0]["constants"], "cases": {}}
    for (name, writes), r in zip(selected, results, strict=True):
        out["cases"][name] = {"writes": ",".join(f"{p}:{a:#x}:{v:#010x}" for p, a, v in writes),
                              "state": r["state"]}
        print(f"{name:24s} last gain {r['state'][-64:-56]}")
    if ns.json:
        ns.json.write_text(json.dumps(out, indent=1), newline="\n")
    return 0


if __name__ == "__main__":
    sys.exit(main())
