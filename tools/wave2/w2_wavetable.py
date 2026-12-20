"""The Wave 2 wave tables: their records in the ARM image, and the wave table routine played in the
SHARC oracle (wave2-port tickets 81 and 83).

The WAVE TABLES category is bank 2 of the oscillator (OscPos >> 12 = 1, table 0xC01CC234). Its
tables live in the ARM image, not in the sample flash: 55 records of 7 words from 0xC01E12E4
{name, header (8 words), 8, directory (0x200 words: 128 keys x 4), 0x200, data, halfwords}, read
by the table manager 0xC0132370 (count 0x37). Selecting wave W of bank 2 makes the ARM write
record W's directory to DM(0x97310..0x9750F), its first word per key plus 0x160000 (the short
address of DM(0xB0000)), and its 16-bit data, two samples per word, to DM(0xB0000..)
(wave2-firmware.md 2.2.76).

The routine's 512-phase, 8-tap interpolation table DM(0x96310..0x9730F) is the ARM's too: the boot
scales the image's 4096 words at 0xC03AE9DC in place (0xC01328E8..0xC013292C) and uploads each
shifted left by 8 (0xC0132940..0xC0132988). `w2_ports.pairs` loses three of its words (top byte
0x28 after a filler zero, stored eight bytes after the filler) and the words after them, so the
replay puts the image's words in place of the boot capture's.

`--list` prints the records. Otherwise the tool plays each of `--waves` at each of `--notes` in the
oracle: per wave it runs the ARM (`w2_boot.py`, as `w2_smpflt_words.py`: wave on CC 12, bank on CC
13, after a note on), checks every captured data and directory word against the record and every
boot table word against the image (equal, or lost the way `pairs` loses them), puts the record's and
the image's words in place, and replays boot words, the selection's words at pass 100 and the key
word (ticket 79: note - 60 in byte 2, velocity 100) at pass 300. Per pass from 295, the golden is
voice 0's words DM(0xC2370..0xC23C8) at the routine's last instruction 0x1241F4: the eight
half-rate table samples (0xC2370..0xC2377, both oscillators and lanes, before the mix), the pitch
increment (0xC23A5), the two oscillators' increments and phases, the eight samples and the three
filter sections' state (I2 = 0xC23C2).

    uv run --no-project --python 3.13 --with unicorn --with capstone python -I \\
        tools/wave2/w2_wavetable.py W2_CODE --list
    uv run ... tools/wave2/w2_wavetable.py W2_CODE --sram W2_SRAM --oracle SHARC_ORG_EXE \\
        --voice W2_VOICE_CORE_SRAM (--json OUT | --check GOLDEN) [--waves 5,24,46] [--notes 36,60,96]
"""

from __future__ import annotations

import argparse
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
from w2_arp import LOAD_BASE, cstring  # noqa: E402
from w2_pitch import BOOT, ORACLE  # noqa: E402
from w2_smpflt import parse_trace  # noqa: E402
from w2_smpflt_words import NOTE, _All, carry, cc  # noqa: E402
from w2_wheel import run  # noqa: E402

TABLE, COUNT, STRIDE = 0xC01E12E4, 0x37, 28
DIRECTORY, DATA, SLOT0 = 0x97310, 0xB0000, 0x160000
POLY, POLY_IMAGE, POLY_WORDS = 0x96310, 0xC03AE9DC, 4096
KEY = 0xC222C
WORDS_PASS, ON_PASS, FIRST, PASSES = 100, 300, 295, 1000
VOICE0, STATE, STATE_WORDS, LAST = 0xC23C2, 0xC2370, 89, 0x1241F4
BANK = 2
M32 = 0xFFFFFFFF


def records(code: bytes) -> list[dict[str, object]]:
    out = []
    for i in range(COUNT):
        name, header, eight, directory, words, data, halfwords = struct.unpack_from(
            "<7I", code, TABLE + STRIDE * i - LOAD_BASE)
        if eight != 8 or words != 0x200:
            raise ValueError(f"record {i} at {TABLE + STRIDE * i:#x} is not a wave record")
        out.append({"name": cstring(code, name), "header": header, "directory": directory, "data": data,
                    "halfwords": halfwords})
    return out


def record_words(code: bytes, rec: dict[str, object]) -> dict[int, int]:
    """The DM words the ARM writes for a record: directory (first word per key + SLOT0), then data."""
    d = struct.unpack_from("<512I", code, int(rec["directory"]) - LOAD_BASE)
    words = {DIRECTORY + k: (w + SLOT0 if k % 4 == 0 else w) for k, w in enumerate(d)}
    n = (int(rec["halfwords"]) + 1) // 2
    words |= {DATA + k: w for k, w in enumerate(struct.unpack_from(f"<{n}I", code, int(rec["data"]) - LOAD_BASE))}
    return words


def _asr(x: int, n: int) -> int:
    return ((x & M32 ^ 0x80000000) - 0x80000000) >> n & M32


def poly_scale(w: int) -> int:
    """The ARM's in-place scaling of one table word, 0xC01328EC..0xC0132920, instruction by instruction."""
    r3 = _asr(w, 16)
    r3 = r3 + (r3 << 1) & M32
    r2 = w & 0xFFFF
    r3 = r3 + (r3 << 4) & M32
    r2 = r2 + (r2 << 1) & M32
    r2 = r2 + (r2 << 4) & M32
    lr = (r3 + (r3 << 8) & M32) << 1 & M32
    r4 = r2 + (r2 << 8) & M32
    r2 = lr + (r2 << 1) & M32
    r2 = r2 + ((r4 << 1 & M32) >> 16) & M32
    return (r3 << 10 & M32) + _asr(r2, 7) & M32


def poly_words(code: bytes) -> dict[int, int]:
    """DM(0x96310..) as the boot uploads it: each scaled image word shifted left by 8."""
    raw = struct.unpack_from(f"<{POLY_WORDS}I", code, POLY_IMAGE - LOAD_BASE)
    return {POLY + i: poly_scale(w) << 8 & M32 for i, w in enumerate(raw)}


def check_capture(captured: dict[int, int], want: dict[int, int]) -> tuple[int, int]:
    """Every word must be captured as written, or lost the way `pairs` loses it: a word whose top
    byte is 0x28 read as 0, and the word after it missing. Returns (equal, lost)."""
    equal = lost = 0
    for a, w in want.items():
        got = captured.get(a)
        if got == w:
            equal += 1
        elif (got == 0 and w >> 24 == 0x28) or (got is None and want.get(a - 1, 0) >> 24 == 0x28):
            lost += 1
        else:
            raise RuntimeError(f"DM({a:#x}): captured {got}, want {w:#010x}")
    return equal, lost


def boot_words() -> dict[int, int]:
    return {int(a, 16): int(v, 16) for _, a, v in (line.split() for line in BOOT.read_text().splitlines())}


def key_word(note: int) -> int:
    return 0x0B006400 | ((note - 60) & 0xFF) << 16


def play(exe: str, voice: str, words: dict[int, int], note: int) -> list[str]:
    lines = BOOT.read_text().splitlines()
    lines += [f"{WORDS_PASS} {a:#x} {v:#x}" for a, v in words.items()]
    lines.append(f"{ON_PASS} {KEY:#x} {key_word(note):#x}")
    with tempfile.TemporaryDirectory() as tmp:
        script = Path(tmp) / "msgs.txt"
        script.write_text("\n".join(lines) + "\n", newline="\n")
        r = subprocess.run([sys.executable, "-I", str(ORACLE), exe, voice, "--passes", str(PASSES),
                            "--msg-base", "0", "--msg-script", str(script),
                            "--trace", f"{LAST:#x}:{LAST:#x}:{8 * PASSES}",
                            "--trace-dm", f"{STATE:#x}:{STATE_WORDS}"],
                           check=True, capture_output=True, text=True)
    per_pass = {p: lanes[VOICE0] for p, lanes in parse_trace(r.stdout).items() if VOICE0 in lanes}
    missing = [p for p in range(FIRST, PASSES) if p not in per_pass and p != ON_PASS]
    if missing:  # the oscillator routines skip only the key on's pass (run)
        raise RuntimeError(f"no voice 0 line at passes {missing[:4]}...")
    return [per_pass.get(p, "-" * 8 * STATE_WORDS) for p in range(FIRST, PASSES)]


def select(code_path: str, sram: str, code: bytes, wave: int) -> tuple[dict[int, int], str]:
    """The ARM's words for bank 2 wave `wave`, the record's in place of the capture's."""
    events = run(code_path, sram, [NOTE, cc(12, wave), cc(13, BANK)], carry(0xA8, 0x5A), _All())
    captured = {a: v for e in events[1:] for a, v in e.items()}
    want = record_words(code, records(code)[wave])
    equal, lost = check_capture(captured, want)
    return captured | want, (f"{equal} record words captured as written, {lost} lost by the capture and "
                             f"restored; routine word {captured.get(0xC1B0A, 0):#010x}")


def ints(s: str) -> list[int]:
    return [int(x) for x in s.split(",")]


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawTextHelpFormatter)
    ap.add_argument("code")
    ap.add_argument("--list", action="store_true")
    ap.add_argument("--sram")
    ap.add_argument("--oracle")
    ap.add_argument("--voice")
    ap.add_argument("--waves", type=ints, default=[5, 24, 46])
    ap.add_argument("--notes", type=ints, default=[36, 60, 96])
    ap.add_argument("--jobs", type=int, default=3)
    ap.add_argument("--json", type=Path)
    ap.add_argument("--check", type=Path)
    ns = ap.parse_args(argv)
    code = Path(ns.code).read_bytes()
    recs = records(code)
    if ns.list:
        for i, r in enumerate(recs):
            print(f"{i:2d} {r['name']:14s} header {r['header']:#x} directory {r['directory']:#x} "
                  f"data {r['data']:#x} halfwords {r['halfwords']}")
        return 0
    if not (ns.sram and ns.oracle and ns.voice and (ns.json or ns.check)):
        ap.error("playing a wave needs --sram, --oracle, --voice and --json or --check")
    bad = [w for w in ns.waves if not 1 <= w < COUNT]
    if bad:
        ap.error(f"--waves must be 1..{COUNT - 1} ({bad}): wave 0 is loaded by the boot, not the selection, "
                 f"and waves from {COUNT} have no record")
    if any(not 21 <= n <= 108 for n in ns.notes):
        ap.error("--notes must be 21..108 (the key word's note byte, ticket 79)")
    poly = poly_words(code)
    boot = boot_words()
    equal, lost = check_capture({a: v for a, v in boot.items() if a in poly}, poly)
    print(f"interpolation table: {equal} boot words as the image's, {lost} lost by the capture and restored")
    with ThreadPoolExecutor(ns.jobs) as ex:
        selections = dict(zip(ns.waves, ex.map(lambda w: select(ns.code, ns.sram, code, w), ns.waves)))
        for w, (_, note) in selections.items():
            print(f"wave {w} ({recs[w]['name']}): {note}")
        pairs = [(w, n) for w in ns.waves for n in ns.notes]
        outs = list(ex.map(lambda wn: play(ns.oracle, ns.voice, poly | selections[wn[0]][0], wn[1]), pairs))
    cases = []
    for (w, n), out in zip(pairs, outs):
        words = poly | selections[w][0]
        sha = hashlib.sha256(json.dumps(sorted(words.items())).encode() + BOOT.read_bytes()
                             + f"{key_word(n):#x}".encode()).hexdigest()
        cases.append({"wave": w, "name": recs[w]["name"], "note": n, "key_word": f"{key_word(n):#010x}",
                      "words_sha256": sha, "out": out})
    if ns.check:
        golden = json.loads(ns.check.read_text())
        want = {(c["wave"], c["note"]): c for c in golden["cases"]}
        differ = [f"{c['wave']}/{c['note']}" for c in cases if want.get((c["wave"], c["note"])) != c]
        print(f"DIFFERS from the golden: {differ}" if differ else f"{len(cases)} cases equal to the golden")
        return 1 if differ else 0
    ns.json.write_text(json.dumps({
        "source": "w2_wavetable.py: Wave 2 OS v1.24 ARM (unicorn) selects bank 2 wave W; voice core "
                  "(image 1 core 1) in sharc-org; the interpolation table and the records from the ARM image",
        "words_pass": WORDS_PASS, "on_pass": ON_PASS, "first": FIRST,
        "capture": f"DM({STATE:#x}..+{STATE_WORDS}) at pc {LAST:#x} for I2 = {VOICE0:#x}, {STATE_WORDS} x 8 hex "
                   f"digits per pass from {FIRST} ('-': not run, the key on's pass)",
        "cases": cases}, indent=1), newline="\n")
    return 0


if __name__ == "__main__":
    sys.exit(main())
