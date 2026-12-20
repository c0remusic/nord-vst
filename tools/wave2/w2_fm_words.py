"""Capture the core-1 words the Wave 2 ARM writes for each FM wave (bank 1; wave2-port ticket 96).

`w2_boot.py` (recipe of `w2_routine.py`), note on, then the panel's bank on CC 13 (carried as
kOscBank, 0xA7) and its wave on CC 12 (kOscWave, 0xA8), as `w2_wheel.run` does. A CC carries 7 bits
and bank 1 has 640 waves, so the wave is set where the edit-to-module translator reads it
(0xC00B87D0: r0 the kOscWave getter's result, r5 the bank; wave2-firmware.md 2.2.25): r0 = W when
r5 = 1. `--check-raw W` also captures wave W (< 128) carried by the CC alone and compares.

The JSON holds the words every wave writes alike ("common") and, per wave, the words that differ
from them ("waves"): the routine word DM(0xC1B0A), the FM parameters DM(0xC1D35..0xC1D40), the
key-on flags, DM(0xC212A..0xC2169) and the three per-key rows DM(0xE2336..0xE24B8).

    uv run --no-project --python 3.13 --with unicorn --with capstone python -I tools/wave2/w2_fm_words.py \\
        W2_CODE W2_SRAM --json OUT [--waves 0-639] [--jobs 8] [--check-raw 63]

`--content OUT` writes what the plugin reads (content/wave2/fm_words.bin, never committed; read by
source/synth/w2_bank1.h), from this run or, with `--from JSON`, from an earlier run's JSON. All
little-endian: "W2FM", the version 1, the wave count W and the word count N as uint32; the N
addresses; then W rows of the N words, wave by wave. Every wave writes the same N addresses.

    py -3.13 -I tools/wave2/w2_fm_words.py --from fm-words.json --content content/wave2/fm_words.bin
"""

from __future__ import annotations

import argparse
import json
import struct
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
from w2_ports import pairs  # noqa: E402
from w2_routine import CORE1, PORT, RECIPE, START, STEP  # noqa: E402

CARRY = ("--set-midi", "0xc008d9c0:0x8001f600=0xa7/0x59", "--set-midi", "0xc008d9c0:0x8001f600=0xa8/0x58")
TRANSLATOR = 0xC00B87D0
WAVES = 640  # 0xC01CC200[1] = 0x27F


def capture(code: str, sram: str, wave: int, raw: bool = False) -> dict[int, int]:
    """The core-1 words of the wave edit, the last MIDI message's."""
    midi = ["903c64", "b00d01", f"b00c{wave if raw else 0:02x}"]
    args = [sys.executable, "-I", str(HERE / "w2_boot.py"), code, "--sram", sram, *RECIPE,
            "--insns", str(START + STEP * (len(midi) + 2)), "--watch", f"{PORT:#x}", *CARRY]
    if not raw:
        args += ["--set-reg-midi", f"{TRANSLATOR:#x}:0={wave}/5=1"]
    for i, m in enumerate(midi):
        args += ["--midi", f"{START + STEP * i}:{m}"]
    with tempfile.TemporaryDirectory() as tmp:
        log = Path(tmp) / "boot.log"
        with log.open("w") as f:
            subprocess.run(args, check=True, stdout=f, stderr=subprocess.STDOUT)
        lines = log.read_text(errors="replace").splitlines()
    marks = [i for i, line in enumerate(lines) if "MIDI in" in line]
    if len(marks) != len(midi):
        raise RuntimeError(f"wave {wave}: {len(marks)} MIDI events of {len(midi)} taken")
    found, bad = pairs(lines[marks[-1]:])
    if bad:
        raise RuntimeError(f"wave {wave}: {sum(bad.values())} port groups not read")
    return {(addr & 0x7FFFFF) // 4: v for port, addr, v in found if port == PORT and addr >> 23 == CORE1}


def waves_arg(text: str) -> list[int]:
    out: list[int] = []
    for part in text.split(","):
        lo, _, hi = part.partition("-")
        out += range(int(lo), int(hi or lo) + 1)
    return out


def write_content(data: dict, path: Path) -> None:
    """The run's words as the plugin reads them (the module's doc): every wave 0..WAVES-1, the same addresses."""
    waves = [data["common"] | data["waves"][str(w)] for w in range(WAVES)]
    addrs = sorted(waves[0], key=lambda a: int(a, 16))
    if any(set(w) != set(addrs) for w in waves):
        raise ValueError("the waves do not all write the same addresses")
    out = bytearray(b"W2FM") + struct.pack("<3I", 1, len(waves), len(addrs))
    out += struct.pack(f"<{len(addrs)}I", *(int(a, 16) for a in addrs))
    for w in waves:
        out += struct.pack(f"<{len(addrs)}I", *(int(w[a], 16) for a in addrs))
    path.write_bytes(out)
    print(f"{path}: {len(waves)} waves of {len(addrs)} words")


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawTextHelpFormatter)
    ap.add_argument("code", nargs="?")
    ap.add_argument("sram", nargs="?")
    ap.add_argument("--json", type=Path)
    ap.add_argument("--waves", type=waves_arg, default=list(range(WAVES)))
    ap.add_argument("--jobs", type=int, default=8)
    ap.add_argument("--check-raw", type=int)
    ap.add_argument("--from", dest="source", type=Path, help="an earlier run's JSON, in place of a run")
    ap.add_argument("--content", type=Path, help="write the plugin's file here")
    ns = ap.parse_args(argv)
    if ns.source:
        write_content(json.loads(ns.source.read_text()), ns.content)
        return 0
    if not (ns.code and ns.sram):
        ap.error("code and sram are needed without --from")
    if ns.check_raw is not None:
        a, b = capture(ns.code, ns.sram, ns.check_raw), capture(ns.code, ns.sram, ns.check_raw, raw=True)
        print(f"wave {ns.check_raw}: {len(a)} words through the translator, {len(b)} through the CC, "
              f"{'equal' if a == b else 'DIFFER'}")
        return 0 if a == b else 1
    with ThreadPoolExecutor(ns.jobs) as pool:
        got = dict(zip(ns.waves, pool.map(lambda w: capture(ns.code, ns.sram, w), ns.waves)))
    addrs = sorted({a for words in got.values() for a in words})
    common = {a: next(iter(got.values()))[a] for a in addrs
              if all(a in w and w[a] == next(iter(got.values()))[a] for w in got.values())}
    out = {"source": "w2_fm_words.py: Wave 2 OS v1.24 ARM in w2_boot.py (unicorn), bank 1 wave edits",
           "common": {f"{a:#x}": f"{v:#010x}" for a, v in common.items()},
           "waves": {str(w): {f"{a:#x}": f"{v:#010x}" for a, v in sorted(words.items()) if a not in common}
                     for w, words in got.items()}}
    print(f"{len(got)} waves, {len(addrs)} words, {len(common)} common")
    if ns.json:
        ns.json.write_text(json.dumps(out, indent=0), newline="\n")
    if ns.content:
        write_content(out, ns.content)
    return 0


if __name__ == "__main__":
    sys.exit(main())
