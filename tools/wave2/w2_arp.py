"""Run the Nord Wave 2 arpeggiator / gate-pattern ARM routines and compare them with the Stage 4.

Read-only analysis for docs/research/wave2-firmware.md. Both images are bank0_CODE.bin, ARM,
linked at 0xC0000000. The routines were located by reading the listing (`tools/wave2/arm_dis.py`):

| role                     | Stage 4      | Wave 2 v1.24 |
|--------------------------|--------------|--------------|
| pattern compiler         | 0xC02424DC   | 0xC014CB84   |
| record player (listener) | 0xC023B3EC   | 0xC014BE68   |
| Glue rate update         | 0xC011A51C   | 0xC00B61E8   |
| preset table (28 x 20 B) | 0xC02BA860   | 0xC01DACF0   |
| rate table (128 ints)    | 0xC02BC3F0   | 0xC01D2DF4   |
| free-run / boot grid     | 0xC02BBF98 / 0xC02BC1A0 | 0xC01D2978 / 0xC01D2B80 |

    uv run --no-project --python 3.13 --with unicorn python -I tools/wave2/w2_arp.py \
        NS4_CODE W2_CODE {presets|compile|player|rates} [--json OUT]

`compile` runs both compilers on the 28 presets and on a seeded random sweep of words and lengths
and diffs the records; `player` replays both players over the same compiled patterns (gate flag
`[obj+0x28]` 0 and 1) and diffs the events; `rates` runs both rate updates for raw 0..127.
`--selftest` (with `compile` or `player`) perturbs the Wave 2 input on purpose and must report
differences, proving the diff can fail.
"""

from __future__ import annotations

import argparse
import json
import random
import struct
import sys
from dataclasses import dataclass
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))  # `-I` drops the script directory
from w2emu import LOAD_BASE, SCRATCH, Emu  # noqa: E402

GATE_CHARS = "EqQ."
PAN_CHARS = "CLR."


@dataclass(frozen=True)
class Fw:
    name: str
    compile: int
    player: int
    ring_table: int
    rate_update: int
    glue_layer: int
    glue_mst: int
    glue_dial: int
    arp_table: int
    clock_table: int
    clock_rate: int
    time_base: int
    presets: int
    preset_size: int  # NS4 20 bytes (name, flag, steps, a, b); W2 24 (one more word before a)
    rate_table: int
    grids: tuple[int, int]


NS4 = Fw("Stage 4", 0xC02424DC, 0xC023B3EC, 0xC05613F4, 0xC011A51C, 0x64, 0xCC, 0xC8,
         0xC054CBD0, 0xC054CC10, 0x38, 0x80001DC0, 0xC02BA860, 20, 0xC02BC3F0,
         (0xC02BBF98, 0xC02BC1A0))
W2 = Fw("Wave 2", 0xC014CB84, 0xC014BE68, 0xC03BF954, 0xC00B61E8, 0x58, 0x94, 0x90,
        0xC03C3AEC, 0xC03C3964, 0x40, 0x8000C008, 0xC01DACF0, 24, 0xC01D2DF4,
        (0xC01D2978, 0xC01D2B80))

OBJ = SCRATCH            # fake pattern object (0x100 bytes)
RECORDS = SCRATCH + 0x1000
LISTENER = SCRATCH + 0x4000
VTABLE = SCRATCH + 0x4100
STUB = SCRATCH + 0x4200
RING = SCRATCH + 0x5000
RING_BUFFER = SCRATCH + 0x6000
CTX_INDEX = 0x8000C000   # same address in both images (read by both players)
CYCLE = 1 << 21          # one pattern cycle = 4 firmware beats of 2**19


def cstring(code: bytes, address: int) -> str:
    start = address - LOAD_BASE
    return code[start: code.index(b"\0", start)].decode("latin1")


def word_from(text: str, chars: str) -> int:
    return sum(chars.index(c) << (2 * i) for i, c in enumerate(text))


def read_presets(code: bytes, fw: Fw) -> list[dict]:
    out = []
    for v in range(28):
        words = struct.unpack_from(f"<{fw.preset_size // 4}I", code,
                                   fw.presets - LOAD_BASE + fw.preset_size * v)
        name, flag, steps, *extra, a, b = words
        out.append({"name": cstring(code, name), "flag": flag & 0xFF, "steps": steps,
                    "a": cstring(code, a), "b": cstring(code, b)})
        if extra:
            out[-1]["extra"] = extra[0]
    return out


# ----- compiler ---------------------------------------------------------------------------------
def compile_records(emu: Emu, fw: Fw, dur: int, pan: int, acc: int, steps: int) -> list[tuple]:
    slots = 2 * steps
    emu.write32(OBJ + 0x18, dur)
    emu.write32(OBJ + 0x1C, pan)
    emu.write32(OBJ + 0x20, acc)
    emu.write32(OBJ + 0x24, slots)
    emu.write32(OBJ + 0x2C, slots)
    emu.write32(OBJ + 0xB4, 0xDEAD)
    emu.write32(OBJ + 0xB8, 0xDEAD)
    for k in range(slots + 1):
        emu.write32(OBJ + 0x30 + 4 * k, RECORDS + 16 * k)
        for j in range(4):
            emu.write32(RECORDS + 16 * k + 4 * j, 0xA5A5A5A5)
    emu.call(fw.compile, OBJ)
    recs = [tuple(emu.read32(RECORDS + 16 * k + 4 * j) for j in range(4)) for k in range(slots)]
    return recs + [("ticks", emu.read32(OBJ + 0xB4), "accents", emu.read32(OBJ + 0xB8))]


def compile_cases(presets: list[dict], sweep: int) -> list[tuple[str, int, int, int, int]]:
    """(label, dur, pan, acc, steps): the presets (as compiled by the NS4 tool: a = gate string with
    S/L/_ read as q/Q/.) plus a seeded random sweep of all four 2-bit codes in every word."""
    cases = []
    for p in presets:
        gate = p["a"].replace("S", "q").replace("L", "Q").replace("_", ".")
        cases.append((f"preset {p['name']}", word_from(gate, GATE_CHARS), 0, 0, len(gate)))
    rng = random.Random(20261202)
    for i in range(sweep):
        cases.append((f"random {i}", rng.getrandbits(32), rng.getrandbits(32), rng.getrandbits(32),
                      rng.randint(1, 16)))
    return cases


# ----- player -----------------------------------------------------------------------------------
_sinks: dict[int, list] = {}


def replay(emu: Emu, fw: Fw, grid: int, dur: int, pan: int, acc: int, steps: int,
           gate_flag: int, cycles: int = 2, resolution: int = 1 << 15) -> list[tuple]:
    """Runs the firmware player over `cycles` cycles; returns the events the listener receives:
    `(call phase, word0 kind, word1 index, word2, word3 pan, byte4 flag, word5)`."""
    compile_records(emu, fw, dur, pan, acc, steps)
    emu.write32(OBJ + 0x04, 0)
    emu.write32(OBJ + 0x10, grid)
    emu.write32(OBJ + 0x14, 0)
    emu.write8(OBJ + 0x28, gate_flag)
    emu.write8(OBJ + 0xBC, 0)
    emu.write32(OBJ + 0xC0, 1)
    emu.write32(OBJ + 0xC4, LISTENER)
    emu.write32(LISTENER, VTABLE)
    emu.write32(VTABLE, STUB)
    emu.write32(CTX_INDEX, 0)
    emu.write32(fw.ring_table, RING)
    emu.write32(RING + 0xC, 0xF)
    emu.write32(RING + 0x10, RING_BUFFER)
    events: list[tuple] = []
    now = [0]

    def on_event(e: Emu) -> int:
        ev = e.reg(1)
        events.append((now[0], e.read32(ev), e.read32(ev + 4), e.read32(ev + 8),
                       e.read32(ev + 12), e.read8(ev + 16), e.read32(ev + 20)))
        return 0

    if STUB not in emu.stubs:
        emu.add_stub(STUB, lambda e: _sinks[id(e)][-1](e))
    _sinks[id(emu)] = [on_event]
    for phase in range(0, cycles * CYCLE, resolution):
        now[0] = phase
        emu.write32(RING, 0)
        emu.write32(RING + 4, 0)
        emu.call(fw.player, OBJ, 0, phase & 0xFFFFFFFF, phase >> 32)
    return events


# ----- rates ------------------------------------------------------------------------------------
def rate(emu: Emu, fw: Fw, raw: int) -> float:
    glue, arp, clock = OBJ, OBJ + 0x400, OBJ + 0x800
    emu.write32(fw.time_base, 100000)
    emu.write32(fw.time_base + 4, 0)
    emu.write32(glue + fw.glue_layer, 0)
    emu.write32(glue + fw.glue_mst, 0)
    emu.write32(glue + fw.glue_dial, raw << 16)
    emu.write32(fw.arp_table + 4, arp)
    emu.write32(fw.clock_table + 4, clock)
    emu.write32(arp + 0xC, 0)
    emu.call(fw.rate_update, glue)
    return emu.read_double(clock + fw.clock_rate)


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawTextHelpFormatter)
    ap.add_argument("ns4", type=Path)
    ap.add_argument("w2", type=Path)
    ap.add_argument("cmd", choices=["presets", "compile", "player", "rates"])
    ap.add_argument("--sweep", type=int, default=500)
    ap.add_argument("--selftest", action="store_true")
    ap.add_argument("--resolution", type=lambda s: int(s, 0), default=1 << 15,
                    help="player call spacing in phase units (NS4 drops a point after 0x10000)")
    ap.add_argument("--json", type=Path)
    ns = ap.parse_args(argv)
    code = {NS4: ns.ns4.read_bytes(), W2: ns.w2.read_bytes()}
    out: dict = {}
    problems: list[str] = []

    pn, pw = read_presets(code[NS4], NS4), read_presets(code[W2], W2)
    if ns.cmd == "presets":
        for a, b in zip(pn, pw, strict=True):
            b = dict(b)
            extra = b.pop("extra")
            if extra:
                print(f"  W2 extra word of {b['name']}: {extra:#x}")
            if a != b:
                problems.append(f"preset differs: NS4 {a} W2 {b}")
        out["presets_w2"] = pw
        print(f"28 presets compared, {len(problems)} differ")
    elif ns.cmd in ("compile", "player"):
        en, ew = Emu(code[NS4]), Emu(code[W2])
        cases = compile_cases(pw, ns.sweep if ns.cmd == "compile" else 0)
        if ns.cmd == "player":
            cases += [("custom EqQ.", word_from("EqQ.", GATE_CHARS), word_from("CLR.", PAN_CHARS), 0b01000100, 4),
                      ("custom QQE.q acc", word_from("QQE.q", GATE_CHARS), word_from("RLCRC", PAN_CHARS), 0b0101010101, 5)]
        golden = []
        for label, dur, pan, acc, steps in cases:
            w_steps = steps + 1 if ns.selftest else steps  # known-bad: a different length on W2
            if ns.cmd == "compile":
                a = compile_records(en, NS4, dur, pan, acc, steps)
                b = compile_records(ew, W2, dur, pan, acc, w_steps)
                if a != b:
                    problems.append(f"{label}: records differ")
                golden.append({"case": label, "dur": dur, "pan": pan, "acc": acc, "steps": steps,
                               "records_w2": b})
            else:
                for gi in range(2):
                    for flag in (0, 1):
                        a = replay(en, NS4, NS4.grids[gi], dur, pan, acc, steps, flag,
                                   resolution=ns.resolution)
                        b = replay(ew, W2, W2.grids[gi], dur, pan, acc, w_steps, flag,
                                   resolution=ns.resolution)
                        # compare what both firmwares hand the listener: phase, kind, index
                        ka = [(p, k, i) for p, k, i, *_ in a]
                        kb = [(p, k, i) for p, k, i, *_ in b]
                        if ka != kb:
                            problems.append(f"{label} grid {gi} gate flag {flag}: events differ "
                                            f"({len(a)} NS4, {len(b)} W2)")
                        golden.append({"case": label, "grid": gi, "gate_flag": flag, "steps": steps,
                                       "events_ns4": a, "events_w2": b})
        out[ns.cmd] = golden
        print(f"{len(cases)} cases, {len(problems)} differ")
    else:
        en, ew = Emu(code[NS4]), Emu(code[W2])
        tn = struct.unpack_from("<128i", code[NS4], NS4.rate_table - LOAD_BASE)
        tw = struct.unpack_from("<128i", code[W2], W2.rate_table - LOAD_BASE)
        if tn != tw:
            problems.append("rate tables differ")
        rows = []
        for raw in range(128):
            a, b = rate(en, NS4, raw), rate(ew, W2, raw)
            if a != b:
                problems.append(f"raw {raw}: NS4 {a!r} W2 {b!r}")
            rows.append({"raw": raw, "table_bpm": tw[raw], "phase_per_unit_w2": b})
        out["rates"] = rows
        print(f"rate table equal: {tn == tw}; 128 rates, {len(problems)} differ; "
              f"raw 0 {rows[0]['phase_per_unit_w2']!r} raw 127 {rows[127]['phase_per_unit_w2']!r}")
    for p in problems[:20]:
        print("  " + p)
    if ns.json:
        ns.json.write_text(json.dumps(out, indent=1))
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
