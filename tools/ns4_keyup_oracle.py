#!/usr/bin/env python3
"""Vectors of the Stage 4's PIANO key-up law, from its firmware (OS v1.66).

    uv run --with unicorn python tools/ns4_keyup_oracle.py keyup content/firmware/ns4_bank0_CODE.bin \
        content/piano tests/npno_keyup_live_cases.inc
    python tools/ns4_keyup_oracle.py meter SMP.bin SHARC-REF tests/npno_meter_cases.inc

`keyup` runs the host ARM's own lookup 0xC00A22B0 and level 0xC00A1E00 under unicorn, for held
voices that have faded (a above 5) and under DYN COMP, on the key-up tables of real `.npno` files.

`five` runs the ARM's loader of a 5.x sound: the record converter 0xC0020088 on its records, root by
root, and the copy of its per-note trims 0xC00B8D90; then, on what they give, the note-on's stroke
0xC00A2A54 and level 0xC00A1EB4, and the same key-up lookup and level, the sound's version 5 and the
layer's harpsichord byte (+0x44, class 7: 0xC00A3EE4) as the sound's:

    uv run --with unicorn python tools/ns4_keyup_oracle.py five content/firmware/ns4_bank0_CODE.bin \
        content/piano tests/npno_five_cases.inc

`damper` runs the part of the ARM's key-up that picks a held voice's damper factor on a sound of family 0
and class 1, 2, 3, 5 or 6 (0xC003EE80..0xC003EDE4), for a main voice at a position, without SOFT RELEASE
and with it. The voice's pair (+0x40, the extra first voice, whose offset is 0 on every captured note-on
of tests/npno_damper_cases.inc) is left out:

    uv run --with unicorn python tools/ns4_keyup_oracle.py damper content/firmware/ns4_bank0_CODE.bin \
        content/piano tests/npno_damper_index_cases.inc

`meter` runs the SMP image's slew loop and level meter (0x1C06B9.., 0x1C06EC..0x1C0777) on nd-matrix-1's
SHARC core: SMP.bin is its `ns4_dsp_images.py` then `ns4_dsp_raw.py --sram` on the same bank, and
SHARC-REF its `sharc-ref` binary. Each record gets a level (F15), a ramp (F-2) and a page
attenuation (F-20, from the image's own table 0x941AC); the byte is the one the ARM reads back.
"""

import csv
import math
import random
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from npno_decode import RECORD, TABLE, parse_npno  # noqa: E402

SOUNDS = ("Astoria Grand XL 6.1.npno", "Felt Upright XL 6.2.npno", "EP4 Mk5 80s Lrg 6.1.npno")


FIVE = ("Ballad EP2  Sml 5.2.npno", "French Harpsi 1A Lower8 5.0.npno", "Steinway No1 XL 5.2.npno")


def machine(image):
    import unicorn as uc
    import unicorn.arm_const as A

    code = Path(image).read_bytes()
    mu = uc.Uc(uc.UC_ARCH_ARM, uc.UC_MODE_ARM)
    mu.mem_map(0xC0000000, (len(code) + 0xFFFFF) & ~0xFFFFF)
    mu.mem_write(0xC0000000, code)
    ram = 0x10000000
    mu.mem_map(ram, 0x100000)
    stop, stack = ram + 0x41000, ram + 0x80000

    def call(entry, regs, args=(), until=stop):
        for k, v in enumerate(regs):
            mu.reg_write(getattr(A, "UC_ARM_REG_R%d" % k), v)
        for k, v in enumerate(args):
            mu.mem_write(stack + 4 * k, struct.pack("<I", v & 0xFFFFFFFF))
        mu.reg_write(A.UC_ARM_REG_SP, stack)
        mu.reg_write(A.UC_ARM_REG_LR, stop)
        mu.emu_start(entry, until, count=100000)
        return mu.reg_read(A.UC_ARM_REG_R0)

    def w32(at, v):
        mu.mem_write(at, struct.pack("<I", v & 0xFFFFFFFF))

    def r32(at):
        return struct.unpack("<i", mu.mem_read(at, 4))[0]

    return mu, A, ram, call, w32, r32


def keyup(image, pianos, out):
    mu, A, ram, call, w32, r32 = machine(image)
    note_state, layer, sound, key_tables, rows, records = (ram + 0x1000 * k for k in (0, 1, 2, 0x10, 0x20, 0x30))
    outs = ram + 0x40000

    lines = []
    for name in SOUNDS:
        data = (Path(pianos) / name).read_bytes()
        f = parse_npno(data)
        b = f["base"]
        for r in f["strokes"]:
            at = b + TABLE + r["index"] * RECORD
            r.update(step=data[at + 0x3B], level=struct.unpack_from(">h", data, at + 0x3C)[0], threshold=data[at + 0x7C])
        for note in (36, 60, 79):
            table, sustain = (sorted((r for r in f["strokes"] if r["kind"] == kind and r["root"] == f["key_map"][note]),
                                     key=lambda r: r["vel_low"]) for kind in (2, 0))
            if not table:
                continue
            mu.mem_write(ram, bytes(0x40000))
            w32(note_state + 0x04, layer)
            w32(note_state + 0x10, note)
            w32(layer + 0x04, sound)
            w32(layer + 0x378, rows)
            w32(sound + 0x64B8, 6)
            w32(sound + 0x5894, records)
            # the three bytes of the key sum, and the trim T0
            for to, at in ((note + 0xF3, 0x10C + note), (note + 0x3F3, 0x38C + note), (0x473, 0x40C),
                           (note + 0x273, 0x28C + note)):
                mu.mem_write(key_tables + to, data[b + at:b + at + 1])
            mu.mem_write(rows, struct.pack("<H", len(table)))
            for k, r in enumerate(table):
                mu.mem_write(rows + 2 + 4 * k, struct.pack("<hH", k, r["threshold"]))
                w32(sound + 4 * (k + 0x184), k)
                mu.mem_write(records + 100 * k + 0x59, bytes([r["vel_low"], r["step"]]))
                mu.mem_write(records + 100 * k + 0x5E, struct.pack("<h", r["level"]))
            for t in (12, 70, 130):
                picked = [r for k, r in enumerate(sustain) if k == 0 or r["threshold"] <= t][-1]
                held = max(t, picked["vel_low"])
                for dyn, (c, d) in ((0, (19, 0)), (3, (76, 15))):
                    x = min(max(d + (((128 - c) * t) >> 7), 0), 249)
                    share = int((x - ((109 * t) >> 7)) / 2)
                    for a in (5, 25, 60, 150, 480):
                        w32(note_state + 0x24, a)
                        w32(note_state + 0x38, held)
                        w32(note_state + 0x3C, x - t)
                        w32(note_state + 0x40, share)
                        assert call(0xC00A22B0, (note_state, key_tables, 0, outs), (outs + 4, outs + 8)) == 1
                        left, rec = r32(outs), r32(outs + 8)
                        row = table[(rec - records) // 100]
                        call(0xC00A1E00, (note_state, key_tables, rec, 0),
                             (left, 0, outs + 12, outs + 16, outs + 20, outs + 24))
                        lines.append('    {"%s", %d, %d, %d, %d, %d, %d, 0x%06Xu},' %
                                     (name, note, t, dyn, held, a, row["index"], r32(outs + 12)))
    Path(out).write_text(
        "// Generated by tools/ns4_keyup_oracle.py keyup: the ARM's lookup 0xC00A22B0 and level\n"
        "// 0xC00A1E00 (NS4 OS v1.66) run under unicorn; see source/npno/keyup.hpp.\n"
        "// Sound, note, KB TOUCH position T, DYN COMP, held position, a -> record index, level Q23.\n"
        "const LiveCase kLive[] = {\n" + "\n".join(lines) + "\n};\n", encoding="ascii", newline="\n")
    print(len(lines), "rows")


def five(image, pianos, out):
    mu, A, ram, call, w32, r32 = machine(image)
    note_state, layer, key_tables, rows = (ram + 0x1000 * k for k in (0, 1, 0x20, 0x30))
    sound, records, raw_at, outs = ram + 0x10000, ram + 0x50000, ram + 0x3F000, ram + 0x40000
    i8 = lambda at: struct.unpack("b", mu.mem_read(at, 1))[0]
    stored, trims, ons, lives = [], [], [], []
    for name in FIVE:
        data = (Path(pianos) / name).read_bytes()
        f = parse_npno(data)
        b = f["base"]
        mu.mem_write(sound, bytes(0x7000))
        # the body as the loader reads it in (its version word at sound + 0x5899), then the copy of
        # the per-note tables; r0 is the last byte of T1, where the loader left it
        mu.mem_write(sound + 0x5883, data[b:b + 0x61C])
        mu.reg_write(A.UC_ARM_REG_R4, sound + 0x5000)
        mu.reg_write(A.UC_ARM_REG_R5, sound)
        call(0xC00B8D90, (struct.unpack_from("b", data, b + 0x61B)[0] & 0xFFFFFFFF,), until=0xC00B8890)
        tables = sound + 0x5EA0
        for to, at in ((0x473, 0x40C), (0x2, 0x18)):
            mu.mem_write(tables + to, data[b + at:b + at + 1])
        for note in range(128):
            trims.append('    {"%s", %d, %d, %d},' % (name, note, i8(tables + note + 0x273), i8(tables + min(note, 121) + 0x2F3)))
        w32(sound + 0x64B8, 5)
        w32(sound + 0x5894, records)
        for note in (36, 60, 79):
            root = f["key_map"][note]
            mu.mem_write(0xC055F4A8, b"\xff" * 12)   # the root's last bounds, per kind (0xC00B4D68)
            mine = [r for r in f["strokes"] if r["root"] == root]
            for k, r in enumerate(mine):
                at = b + TABLE + r["index"] * RECORD + 8
                raw = bytearray(data[at:at + RECORD])
                for field, size in [(0, 4), (6, 4), (0x0A, 2), (0x2C, 2), (0x34, 2), (0x6E, 2)] + [
                        (0x0C + 2 * j, 2) for j in range(8)] + [(0x1C + 4 * j, 4) for j in range(4)] + [
                        (0x2E, 4)] + [(0x36 + 4 * j, 4) for j in range(14)]:
                    raw[field:field + size] = raw[field:field + size][::-1]
                mu.mem_write(raw_at, bytes(raw))
                rec = records + 100 * k
                mu.mem_write(rec, bytes(100))
                call(0xC0020088, (rec, tables, root, raw_at))
                bound, step, threshold = mu.mem_read(rec + 0x59, 3)
                r.update(at=k, bound=bound, step=step, threshold=threshold)
                level = struct.unpack("<h", mu.mem_read(rec + 0x5E, 2))[0]
                rate = int.from_bytes(mu.mem_read(rec + 0x2F, 3), "big")
                stored.append('    {"%s", %d, %d, %d, %d, %d, 0x%06Xu},' %
                              (name, r["index"], bound, step, level, threshold, rate if r["kind"] == 2 else 0))
            table, sustain = (sorted((r for r in mine if r["kind"] == kind), key=lambda r: r["bound"]) for kind in (2, 0))
            if not table:
                continue
            mu.mem_write(note_state, bytes(0x1000))
            w32(note_state + 0x04, layer)
            w32(note_state + 0x10, note)
            w32(layer + 0x04, sound)
            w32(layer + 0x378, rows)
            mu.mem_write(layer + 0x44, bytes([data[b + 0x18] == 7]))

            def bind(strokes):
                mu.mem_write(rows, struct.pack("<H", len(strokes)))
                for k, r in enumerate(strokes):
                    mu.mem_write(rows + 2 + 4 * k, struct.pack("<hH", k, r["threshold"]))
                    w32(sound + 4 * (k + 0x184), r["at"])

            bind(sustain)
            w32(note_state + 0x4C, 1)   # the main voice
            for t in (0, 12, 45, 70, 100, 130, 200):
                w32(note_state + 0x24, t)
                w32(note_state + 0x28, (109 * t) >> 7)
                assert call(0xC00A2A54, (note_state, tables, 0, outs), (outs + 4, outs + 8)) == 1
                x, rec = r32(outs), r32(outs + 8)
                call(0xC00A1EB4, (note_state, tables, rec, root), (x, 0, outs + 12, outs + 16, outs + 20, outs + 24))
                row = next(r for r in sustain if r["at"] == (rec - records) // 100)
                ons.append('    {"%s", %d, %d, %d, 0x%06Xu},' % (name, note, t, row["index"], r32(outs + 12)))
            bind(table)
            for t in (12, 70, 130):
                picked = [r for k, r in enumerate(sustain) if k == 0 or r["threshold"] <= t][-1]
                held = max(t, picked["bound"])
                x = (109 * t) >> 7
                for a in (5, 25, 60, 150, 480):
                    w32(note_state + 0x24, a)
                    w32(note_state + 0x38, held)
                    w32(note_state + 0x3C, x - t)
                    w32(note_state + 0x40, 0)
                    assert call(0xC00A22B0, (note_state, tables, 0, outs), (outs + 4, outs + 8)) == 1
                    left, rec = r32(outs), r32(outs + 8)
                    row = next(r for r in table if r["at"] == (rec - records) // 100)
                    call(0xC00A1E00, (note_state, tables, rec, 0), (left, 0, outs + 12, outs + 16, outs + 20, outs + 24))
                    lives.append('    {"%s", %d, %d, 0, %d, %d, %d, 0x%06Xu},' %
                                 (name, note, t, held, a, row["index"], r32(outs + 12)))
    Path(out).write_text(
        "// Generated by tools/ns4_keyup_oracle.py five: the ARM's loader of a 5.x sound (NS4 OS v1.66),\n"
        "// its record converter 0xC0020088 and its trims' copy 0xC00B8D90, then the lookup 0xC00A22B0 and\n"
        "// level 0xC00A1E00 on them, and the note-on's 0xC00A2A54 and 0xC00A1EB4, under unicorn; see source/npno/npno.hpp and keyup.hpp.\n"
        "// Sound, record -> bound, step, level, threshold, and a key-up record's rate word.\n"
        "const FiveRecord kFiveRecords[] = {\n" + "\n".join(stored) + "\n};\n"
        "// Sound, note -> the trims T0 and T1.\n"
        "const FiveTrim kFiveTrims[] = {\n" + "\n".join(trims) + "\n};\n"
        "// Sound, note, KB TOUCH position T -> the note-on's record index and level Q23.\n"
        "const FiveOn kFiveOns[] = {\n" + "\n".join(ons) + "\n};\n"
        "// Sound, note, KB TOUCH position T, DYN COMP, held position, a -> record index, level Q23.\n"
        "const LiveCase kFiveLive[] = {\n" + "\n".join(lives) + "\n};\n", encoding="ascii", newline="\n")
    print(len(stored), "records,", len(trims), "trims,", len(ons), "note-ons,", len(lives), "key-ups")


DAMPED = ("Astoria Grand XL 6.1.npno", "Electric Grand 1 CP80  5.3.npno", "Queen Upright Bdorf Lrg 5.3.npno")


def damper(image, pianos, out):
    mu, A, ram, call, w32, r32 = machine(image)
    vtable, layer, voice, rows, sound, records = (ram + at for at in (0, 0x1000, 0x2000, 0x8000, 0x20000, 0x50000))
    lines = []
    for name in DAMPED:
        data = (Path(pianos) / name).read_bytes()
        f = parse_npno(data)
        b = f["base"]
        for note in range(24, 88, 12):
            mu.mem_write(ram, bytes(0x60000))
            w32(vtable + 0x18, 0xC00B2760)   # the sound's class, its own method
            w32(sound, vtable)
            w32(sound + 0x6424, data[b + 0x18])
            for to, at, size in ((0x5F13, 0x8C, 128), (0x6093, 0x20C, 128), (0x6317, 0x410, 1)):
                mu.mem_write(sound + to, data[b + at:b + at + size])
            w32(sound + 0x5894, records)
            w32(layer + 4, sound)
            w32(layer + 0x378, rows)
            root = f["key_map"][note]
            row = rows + 366 * root
            strokes = [r for r in f["strokes"] if r["root"] == root and r["kind"] == 0]
            mu.mem_write(row, struct.pack("<H", len(strokes)))
            last = None
            for k, r in enumerate(strokes):
                at = b + TABLE + r["index"] * RECORD
                threshold = data[at + 0x7C]
                if data[4] != 1:   # 5.x: the converter's (tests/npno_five_cases.inc)
                    bound = 5 * r["vel_low"]
                    threshold = 0 if last is None else bound - (bound - last) // 2
                    last = bound
                mu.mem_write(row + 2 + 4 * k, struct.pack("<hH", k, threshold))
                w32(sound + 4 * (k + 0x184), k)
                mu.mem_write(records + 100 * k + 0x60, data[at + 0x7A:at + 0x7C])
            for position in (10, 80, 150):
                for soft in (0, 1):
                    mu.mem_write(layer + 0x360, bytes([soft]))
                    for at, v in ((0x0C, note), (0x18, 2), (0x40, -1), (0x44, position), (0x48, 0)):
                        w32(voice + at, v)
                    stack = ram + 0x80000
                    w32(stack + 0x1C, 0xC02839D0)
                    for reg, v in (("R1", sound), ("R2", 0), ("R4", voice), ("R8", 0xC05757B8), ("FP", layer),
                                   ("SP", stack), ("SB", 0xC0540930)):
                        mu.reg_write(getattr(A, "UC_ARM_REG_" + reg), v)
                    mu.emu_start(0xC003EE80, 0xC003EDE4, count=2000)
                    assert mu.reg_read(A.UC_ARM_REG_PC) == 0xC003EDE4
                    lines.append('    {"%s", %d, %d, %d, 0x%06Xu},' % (name, note, position, soft, mu.reg_read(A.UC_ARM_REG_R1)))
    Path(out).write_text(
        "// Generated by tools/ns4_keyup_oracle.py damper: the damper factor the ARM (NS4 OS v1.66,\n"
        "// 0xC003EE80..0xC003EDE4) writes at a key-up, under unicorn; see source/npno/damper.hpp.\n"
        "// Sound, note, held position, SOFT RELEASE -> u, Q23.\n"
        "const DamperIndexCase kDamperIndex[] = {\n" + "\n".join(lines) + "\n};\n", encoding="ascii", newline="\n")
    print(len(lines), "rows")


def meter(smp, sharc_ref, out):
    d = Path(smp).read_bytes()
    dm = lambda at: struct.unpack_from("<I", d, 4 * at)[0]
    bits = lambda x: struct.unpack("<I", struct.pack("<f", x))[0]
    rng = random.Random(23)
    base, cases = 0x92848, []
    for k in range(114):
        level = 8388606.0 / 8388608.0 if k % 19 == 0 else 10 ** (-rng.uniform(0, 70) / 20)
        ramp = 0.0 if k == 1 else 0.25 * 10 ** (-rng.choice((0, 0, 0, 7.5)) / 20)
        cases.append((bits(level), bits(ramp), rng.choice((0, 0, 3, 12, 27, 47))))
    lines = ["meta rate 48000", "warmup 0x1c11e0 100000 flag12=1", "poke 0x5201 0x40", "fifo 0x92196", "irq 13",
             "poke 0x9268B 0", "poke 0x9268A 0"]
    one = bits(1.0)
    for k, (level, ramp, page) in enumerate(cases):
        words = {-2: ramp, -1: 0, 2: 0, 3: bits(0.5), 8: 0, 11: 0, 12: 0, 13: one, 14: one, 15: level, 16: one,
                 17: one, 18: one, 19: 0x70000000, 20: 0x70000000, -20: dm(0x941AC + page), -19: 9}
        lines += ["poke 0x%X 0x%X" % (base + 54 * k + f, w) for f, w in words.items()]
    lines += ["irq 17"] * 130 + ["capture lo 0x92772 57 part=lo", "capture hi 0x92772 57 part=hi"]
    with tempfile.TemporaryDirectory() as tmp:
        scenario = Path(tmp) / "meter.scn"
        scenario.write_text("\n".join(lines) + "\n")
        subprocess.run([sharc_ref, smp, scenario, "--out", Path(tmp) / "meter"], check=True, capture_output=True)
        rows = list(csv.DictReader(x for x in (Path(tmp) / "meter.csv").open() if not x.startswith("#")))
    text = []
    for k, case in enumerate(cases):
        # 0xC00B6B34: record 2j's byte is bits 31..24 of the word, record 2j + 1's bits 15..8
        half = int(float(rows[k // 2]["lo" if k % 2 else "hi"])) & 0xFFFF
        byte = half >> 8
        text.append("    {0x%08Xu, 0x%08Xu, %d, %d}," % (*case, byte - 256 if byte > 127 else byte))
    Path(out).write_text(
        "// Generated by tools/ns4_keyup_oracle.py meter: the level meter of the Stage 4's SMP image\n"
        "// (NS4 OS v1.66, DM 0x92772) on nd-matrix-1's SHARC core; see source/npno/keyup.hpp.\n"
        "// The record's level F15 and ramp F-2 as float words, its page's attenuation -> meter byte.\n"
        "const MeterCase kMeter[] = {\n" + "\n".join(text) + "\n};\n", encoding="ascii", newline="\n")
    print(len(text), "rows; page table off from -1 dB a step by",
          max(abs(20 * math.log10(dm(0x941AC + i) / 2 ** 31) + i) for i in range(97)), "dB at most")


if __name__ == "__main__":
    {"keyup": keyup, "five": five, "damper": damper, "meter": meter}[sys.argv[1]](*sys.argv[2:])
