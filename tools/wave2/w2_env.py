"""Capture the Wave 2 envelope goldens in the SHARC oracle (wave2-port tickets 08, 09, 12..15).

Each case replays into the voice core (`w2_oracle.py`, port 0x6200401C core 1):

- the boot's DSP words (`docs/research/data/wave2/boot-core1-words.txt`, made by `w2_ports.py`
  from a `w2_boot.py --watch 0x62004018` run of the seventh-pass recipe), before pass 0;
- the word one envelope control's MIDI CC makes the ARM write, before pass 0: time words
  `(v - 64) << 24` (amp: attack CC 82 `DM(0xC1B22)`, decay CC 83 `DM(0xC1B23)`, release CC 85
  `DM(0xC1B24)`; second envelope CC 52 / 53 / 55 at `0xC1B25..0xC1B27`; third CC 42 / 43 / 48 at
  `0xC1B28..0xC1B2A`), sustain words float `v / 127 - 0.5` (amp CC 84 `DM(0xC1CF6)`, second
  envelope CC 54 `DM(0xC1CF7)`), the fast attack word 1 (CC 81 >= 64, `DM(0xC1B31)`). Only values whose word was seen written by the ARM are used
  (docs/research/wave2-firmware.md 2.2.4, 2.2.5, 2.2.62);
- the ARM's key words for MIDI note 60 velocity 100, slot 0: on `0x0B007000` before pass 2500,
  off `0x08007000` before pass 3700. Words poked at pass 0 reach the core's smoothed copies only
  by pass ~2,376 (the boot's sustain `DM(0xC147A)`: 0.5 at pass 0, last change at pass 2376), so
  the note waits until the boot transient is over;
- in the sustain change cases, a second sustain word before pass 3000, while the key is held:
  the core's one-pole smoothing of the sustain (0x125662) shows in the level (ticket 12).

Per pass from 2496 to 4499 it records the chosen envelope's raw level word (amp `DM(0xC1790)`,
second `DM(0xC179E)`, third `DM(0xC17AE)`) and, for the amp, the gain applied, `DM(0xC1794)`
(the level clipped to 1: above 1 the level is a hold), for the other two the amount stage's output
(`DM(0xC17A2)`, `DM(0xC17B2)`; ticket 15, whose cases poke the amount words of CC 62 / CC 45, the
invert of CC 57 and the third envelope's offset depths); over all passes the envelope's stage
pointer (as its changes) and a SHA-256 of the voice's frames (words 80..87 of 0xC0000).

    py -3.13 -I tools/wave2/w2_env.py SHARC_ORG_EXE W2_VOICE_CORE_SRAM [--env amp|env2|env3] --json OUT
    py -3.13 -I tools/wave2/w2_env.py SHARC_ORG_EXE W2_VOICE_CORE_SRAM [--env ...] --check GOLDEN [--case NAME]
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
BOOT = HERE.parents[1] / "docs/research/data/wave2/boot-core1-words.txt"
ORACLE = HERE / "w2_oracle.py"
KEY, KEY_ON, KEY_OFF = 0xC222C, 0x0B007000, 0x08007000
ON_PASS, CHANGE_PASS, OFF_PASS, PASSES = 2500, 3000, 3700, 4500
FIRST = ON_PASS - 4  # levels are kept from here; before it they only show the boot transient
FRAMES = 0xC0050
TIME_VALUES = (0, 16, 32, 48, 64, 80, 96, 112, 127)  # the values the ARM was seen writing
SUSTAIN_VALUES = (0, 32, 64, 96, 127)

# Per envelope: level, applied gain (amp only), stage pointer; control words (None: the envelope
# has no such control in its default mode). The third envelope's CC 60 word DM(0xC1CF1) changes
# nothing in the default mode, so it has no sustain here (ticket 13).
ENVS = {
    "amp": {"level": 0xC1790, "gain": 0xC1794, "stage": 0xC1792, "out": None,
            "attack": 0xC1B22, "decay": 0xC1B23, "sustain": 0xC1CF6, "release": 0xC1B24,
            "start": 0xC20BA},  # the key-on start flag (ticket 67)
    "env2": {"level": 0xC179E, "gain": None, "stage": 0xC17A0, "out": 0xC17A2,
             "attack": 0xC1B25, "decay": 0xC1B26, "sustain": 0xC1CF7, "release": 0xC1B27, "start": 0xC20BB,
             "amount": 0xC1CF9, "invert": 0xC1C0B},  # CC 62, CC 57 >= 64 (ticket 15)
    "env3": {"level": 0xC17AE, "gain": None, "stage": 0xC17B0, "out": 0xC17B2,
             "attack": 0xC1B28, "decay": 0xC1B29, "sustain": None, "release": 0xC1B2A,
             "mode": 0xC1B34,  # CC 46 >= 64 writes 1 there (ticket 14)
             "amount": 0xC1CF8, "depth": (0xC1B1E, 0xC1B20)},  # CC 45; offset depths (ticket 15)
}

# The words the ARM writes for the envelope amounts (ticket 15): CC 62 is f32(v / 127) (the
# envelope 2 amount), negated by the invert of CC 57; CC 45 is k / 60, k = round((v - 64) * 60 / 63.5)
# (the envelope 3 amount). Copied from the ARM's own tables, as their float bits are not a formula.
ARM_AMOUNT2 = {0: 0x00000000, 32: 0x3E810204, 64: 0x3F010204, 96: 0x3F418306, 127: 0x3F800000}
ARM_AMOUNT3 = {0: 0xBF800000, 32: 0xBF000000, 64: 0x00000000, 96: 0x3F000000, 127: 0x3F800000}
MINUS_ONE = 0xBF800000
# The key on reads the amp's attack from the table at 0xC09AC in place of 0xC092B when
# DM(0xC1B31) > 0 (listing 0x120706..0x12072B): the fast attack (TRANSIENT, AmpEnvAtkFast 0xB0).
# CC 81 writes it through message 0x17, 1 at >= 64 and 0 below, on a crossing (2.2.62). Every
# envelope gets one case, to show which ones it reaches; the amp gets the attack sweep.
FAST = 0xC1B31
# The key-on start flags DM(0xC20BA) (amp) / DM(0xC20BB) (second envelope): the ARM writes 1 at a
# rebuild of oscillator type 0, and of type 49 unless SKIP ATK holds in bank 4 (ticket 67); the
# key on starts the envelope at 0.9 / 1 when its flag is set and the attack is 0 (2.2.9).


def time_word(v: int) -> int:
    return ((v - 64) << 24) & 0xFFFFFFFF


def f32(x: float) -> float:
    return struct.unpack("<f", struct.pack("<f", x))[0]


def sustain_word(v: int) -> int:
    # v / 127 rounded to float32, then - 0.5 in float32: equals the ARM's word at all five
    # values seen (64 gives 0x3B810200; v / 127 - 0.5 in double would give 0x3B810204)
    return struct.unpack("<I", struct.pack("<f", f32(f32(v / 127) - 0.5)))[0]


ARM_SUSTAIN = {0: 0xBF000000, 32: 0xBE7DFBF8, 64: 0x3B810200, 96: 0x3E83060C, 127: 0x3F000000}
assert all(sustain_word(v) == w for v, w in ARM_SUSTAIN.items()), "sustain words differ from the ARM's"


Case = tuple[str, dict[int, int], dict[int, int]]  # name, words at pass 0, words at CHANGE_PASS


def amount_cases(env: dict) -> list[Case]:
    amount = env.get("amount")
    if amount is None:
        return []
    if "invert" in env:
        words, invert = ARM_AMOUNT2, env["invert"]
        out = [(f"amount={v}", {amount: w}, {}) for v, w in words.items()]
        out += [(f"invert,amount={v}", {invert: 0x80000000, amount: w ^ 0x80000000}, {})
                for v, w in words.items()]
    else:
        words, (dpos, dneg) = ARM_AMOUNT3, env["depth"]
        out = [(f"amount={v}", {amount: w}, {}) for v, w in words.items()]
        # the two depth pairs the ARM writes: (0, -1) after CC 44 = 64, (-1, -1) after CC 46 >= 64
        out += [(f"depth={p},-1,amount={v}", {dpos: dp, dneg: MINUS_ONE, amount: words[v]}, {})
                for p, dp in (("0", 0), ("-1", MINUS_ONE)) for v in (0, 32, 96, 127)]
    out += [("amount=127>0", {amount: words[127]}, {amount: words[0]}),
            ("amount=0>96", {amount: words[0]}, {amount: words[96]})]
    return out


def cases(env: dict) -> list[Case]:
    attack, decay, sustain, release = env["attack"], env["decay"], env["sustain"], env["release"]
    out: list[Case] = [("default", {}, {}), ("fast=1", {FAST: 1}, {})] + amount_cases(env)
    if "start" in env:
        out += [(f"start=1,attack={v}", {env["start"]: 1, attack: time_word(v)}, {}) for v in TIME_VALUES]
    if env["gain"] is not None:
        out += [("start=1,fast=1", {env["start"]: 1, FAST: 1}, {})]
        out += [(f"fast=1,attack={v}", {FAST: 1, attack: time_word(v)}, {}) for v in TIME_VALUES]
    for name, addr in (("attack", attack), ("decay", decay), ("release", release)):
        out += [(f"{name}={v}", {addr: time_word(v)}, {}) for v in TIME_VALUES]
    if sustain is None:
        out += [(f"attack={a},decay={d}", {attack: time_word(a), decay: time_word(d)}, {})
                for a in (0, 64, 127) for d in (0, 64, 127)]
        mode = env["mode"]
        out += [("mode=1", {mode: 1}, {})]
        out += [(f"mode=1,{name}={v}", {mode: 1, addr: time_word(v)}, {})
                for name, addr in (("attack", attack), ("decay", decay)) for v in TIME_VALUES]
        return out
    out += [(f"sustain={v}", {sustain: sustain_word(v)}, {}) for v in SUSTAIN_VALUES]
    out += [(f"decay={d},sustain={s}", {decay: time_word(d), sustain: sustain_word(s)}, {})
            for d in (0, 64, 127) for s in (0, 64, 127)]
    out += [(f"sustain={a}>{b}", {sustain: sustain_word(a)}, {sustain: sustain_word(b)})
            for a, b in ((127, 0), (0, 127), (127, 64))]
    return out


def run(exe: str, sram: str, env: dict, overrides: dict[int, int], late: dict[int, int]) -> dict:
    gain_addr = env["gain"]
    with tempfile.TemporaryDirectory() as tmp:
        script = Path(tmp) / "msgs.txt"
        lines = BOOT.read_text().splitlines()
        lines += [f"0 {a:#x} {v:#x}" for a, v in overrides.items()]
        lines += [f"{CHANGE_PASS} {a:#x} {v:#x}" for a, v in late.items()]
        lines += [f"{ON_PASS} {KEY:#x} {KEY_ON:#x}", f"{OFF_PASS} {KEY:#x} {KEY_OFF:#x}"]
        script.write_text("\n".join(lines) + "\n", newline="\n")
        table = Path(tmp) / "out.csv"
        bufs = ["--buf", f"{env['level']:#x}:1", "--buf", f"{env['stage']:#x}:1", "--buf", f"{FRAMES:#x}:8"]
        # channel 3: the amp's gain, or the amount stage's output of the other two
        extra = gain_addr if gain_addr is not None else env["out"]
        bufs += ["--buf", f"{extra:#x}:1"]
        subprocess.run([sys.executable, "-I", str(ORACLE), exe, sram, "--passes", str(PASSES),
                        "--msg-base", "0", "--msg-script", str(script), *bufs, "--csv", str(table)],
                       check=True, capture_output=True)
        level = [""] * (PASSES - FIRST)
        gain = [""] * (PASSES - FIRST)
        stage: list[list] = []
        frames = hashlib.sha256()
        for r in csv.DictReader(table.open()):
            p, ch, raw = int(r["pass"]), r["channel"], r["raw"][2:]
            if ch == "0" and p >= FIRST:
                level[p - FIRST] = raw
            elif ch == "1" and (not stage or stage[-1][1] != raw):
                stage.append([p, raw])
            elif ch == "2":
                frames.update(bytes.fromhex(raw))
            elif ch == "3" and p >= FIRST:
                gain[p - FIRST] = raw
    if "" in level or "" in gain:
        raise RuntimeError(f"the oracle stopped before pass {PASSES}")
    out = {"level": "".join(level), "gain" if gain_addr is not None else "out": "".join(gain)}
    return out | {"stage": stage, "frames_sha256": frames.hexdigest()}


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawTextHelpFormatter)
    ap.add_argument("exe")
    ap.add_argument("sram")
    ap.add_argument("--env", choices=sorted(ENVS), default="amp")
    ap.add_argument("--json", type=Path, help="write the goldens here")
    ap.add_argument("--check", type=Path, help="rerun the cases of this golden file and compare")
    ap.add_argument("--case", action="append", default=[], help="only these cases (names)")
    ap.add_argument("--jobs", type=int, default=6, help="oracle runs at once")
    ns = ap.parse_args(argv)
    env = ENVS[ns.env]
    # hashed with LF line ends, so a CRLF checkout (git autocrlf) gives the same value
    boot_sha = hashlib.sha256("".join(f"{x}\n" for x in BOOT.read_text().splitlines()).encode()).hexdigest()
    selected = [c for c in cases(env) if not ns.case or c[0] in ns.case]
    with ThreadPoolExecutor(ns.jobs) as pool:
        results = list(pool.map(lambda c: run(ns.exe, ns.sram, env, c[1], c[2]), selected))
    if ns.check:
        golden = json.loads(ns.check.read_text())
        if golden["boot_words_sha256"] != boot_sha:
            print("boot words differ from the golden's")
            return 1
        bad = 0
        for (name, _, _), got in zip(selected, results, strict=True):
            want = golden["cases"][name]
            diff = [k for k in ("level", "gain", "out", "stage", "frames_sha256") if got.get(k) != want.get(k)]
            first = next((FIRST + i // 8 for i in range(0, len(got["level"]), 8)
                          if got["level"][i:i + 8] != want["level"][i:i + 8]), None)
            print(f"{name:24s} {'ok' if not diff else 'DIFFERS ' + ' '.join(diff)}"
                  + (f" (level first differs at pass {first})" if first is not None else ""))
            bad += bool(diff)
        print(f"{len(selected) - bad} of {len(selected)} cases equal")
        return 1 if bad else 0
    capture = {"level": f"DM({env['level']:#x}) raw, 8 hex digits per pass"}
    if env["gain"] is not None:
        capture["gain"] = f"DM({env['gain']:#x}) raw (the level clipped to 1, as applied), likewise"
    else:
        capture["out"] = f"DM({env['out']:#x}) raw (the level through the amount stage), likewise"
    capture |= {"stage": f"DM({env['stage']:#x}) raw, [pass, value] at each change",
                "frames_sha256": f"SHA-256 of the raw words DM({FRAMES:#x}..+8) of every pass"}
    out = {"source": "w2_env.py: Wave 2 OS v1.24 voice core (image 1 core 1) in sharc-org",
           "boot_words_sha256": boot_sha, "key": [KEY, KEY_ON, KEY_OFF], "passes": PASSES,
           "on_pass": ON_PASS, "change_pass": CHANGE_PASS, "off_pass": OFF_PASS,
           "capture": capture, "cases": {}}
    if ns.env != "amp":
        out["envelope"] = ns.env
    for (name, overrides, late), r in zip(selected, results, strict=True):
        r["overrides"] = {f"{a:#x}": f"{v:#010x}" for a, v in overrides.items()}
        r["late"] = {f"{a:#x}": f"{v:#010x}" for a, v in late.items()}
        out["cases"][name] = r
        peak = max(struct.unpack(">f", bytes.fromhex(r["level"][i:i + 8]))[0]
                   for i in range(0, len(r["level"]), 8))
        print(f"{name:24s} peak {peak:.4f}  stages {len(r['stage'])}")
    if ns.json:
        ns.json.write_text(json.dumps(out, indent=1), newline="\n")
    return 0


if __name__ == "__main__":
    sys.exit(main())
