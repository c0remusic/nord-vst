#!/usr/bin/env python3
"""How a sample slows the amp's ATTACK of soft notes in SYNTH SAMPLES on the Stage 4, from its firmware (OS v1.66).

    uv run --with unicorn --with numpy python -B tools/ns4_sample_attack_oracle.py ND_MATRIX_1_TOOLS FW SHARC-SYS \
        PNO_CORE2.bin PROGRAM.ns4p content/samples tests/golden/synth_sample_attack_oracle.h

The arguments are ns4_attack_oracle.py's, then the folder of the .nsmp4. PROGRAM's layer A is ANALOG and its only one.

1. The ARM. Its own loader (0xC01D710C) reads the file, the layer is turned to SAMPLES and its sample chosen by the edits
   the panel sends; the sample's record (0xC01C1ACC) fills the voice core's table (0xC01BBE4C): 129 words by the key,
   bits 16..23 the attack index of velocity 0, bits 8..15 an offset on the release. One thing is stubbed: the harness has
   no library index, so the lookup of the sample's number (0xC003D81C) answers the one loaded.
   Run on every file whose attack is on, on one of each other kind, and on patched copies that reach the law's ends.
2. The core, on every word the ARM sent: the amp envelope's level over the whole attack, for four samples that have one
   and one that has not, at velocities 40, 80 and 127 and on three keys; then ATTACK, OCTAVE SHIFT (a key between two of
   the table's points) and the envelope's VELOCITY moved, on the first.
"""

import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

sys.dont_write_bytecode = True

import ns4_attack_oracle as attack
import ns4_decay_oracle as base
from nsmp_decode import parse_cbin, walk_sections

SMP_ID, SMP_STATUS, MODE, OCTAVE = 0x147, 0x148, 0xFA, 0xF5
LOOKUP_DONE, LOOKUP_ANSWER = 0xC003D820, 0xB4    # after the call; where its answer is, from sp
RELEASES, ATTACKS, ON = slice(79, 82), slice(82, 85), 88    # bytes of `sty`
PATCHES = ({82: 0, 83: 127, 84: 0, 88: 1}, {82: 127, 83: 0, 84: 127, 88: 2}, {82: 20, 83: 24, 84: 17, 88: 255},
           {82: 31, 83: 25, 84: 19, 88: 0}, {79: 5, 80: 90, 81: 40})
PLAYED = ("Supreme Classic 4.2", "Silk Pad_NW2 CL 4.1", "Synth Pad 1_CL 4.1", "Marimba 1_ST 4.1")
KEYS, VELOCITIES = (36, 60, 84), (40, 80, 127)
LONGEST = 6500                      # passes, over the slowest attack played
HEAD, KEPT = 8, 24                  # the passes kept: the first, then so many in equal steps to past the attack's end


def sty(data):
    """(offset, size) of the `sty` section."""
    _, version, body = parse_cbin(data)
    return next((off, size) for tag, _, off, size in walk_sections(data, body, len(data), version < 300) if tag == "sty")


def law(lo, mid, hi, i):
    """0xC01BBE4C's two lines through the table's entries 40, 64 and 88, in 24 fractional bits as it has them."""
    lo, mid, hi = (v - 64 << 24 for v in (lo, mid, hi))
    if i <= 40 or i >= 88:
        return (lo if i <= 40 else hi) >> 24
    return int((mid - lo if i < 64 else hi - mid) / 24.0 * (i - 64)) + mid >> 24


class Arm:
    def __init__(self, fw, program):
        import arm_edit_capture as ec
        import arm_keydown as kd
        import arm_sample_probe as sp
        from unicorn import UC_HOOK_CODE

        self.ec, self.kd, self.sp = ec, kd, sp
        self.session, layers, self.recalled, _, self.play = base.recall(fw, program)
        self.emu, self.layer = self.session.emu, layers[0].address
        self.start = self.session.state_bytes()

        def found(*_):
            self.emu.set_reg(0, 0)
            self.emu.write32(self.emu.reg(13) + LOOKUP_ANSWER, 1)

        self.emu.uc.hook_add(UC_HOOK_CODE, found, begin=LOOKUP_DONE, end=LOOKUP_DONE)

    def edit(self, i, v):
        # a knob's value is in 16.16, OCTAVE SHIFT's a whole number
        during, after, err = self.ec.apply_value(self.emu, self.layer, i, v if i == OCTAVE else v << 16)
        assert not err, (hex(i), v, err)
        return base.core_words(during + after) + self.play(60)

    def choose(self, data, patch):
        """The words from reset to the layer on this sample, and the state then."""
        data = bytearray(data)
        at, _ = sty(bytes(data))
        for k, v in patch.items():
            data[at + k] = v
        self.session.load_state(self.start)
        self.sp.serve_sample(self.emu, self.sp.sample_device_image(bytes(data), "x"))
        assert self.sp.load_sample(self.emu) == 0
        # the record is set at each edit; the table goes out at the sample's own
        words = self.edit(MODE, 0) + self.edit(SMP_STATUS, 0) + self.edit(SMP_ID, 1)
        last = dict(words)
        table = [last[attack.TABLE + i] for i in range(attack.ENTRIES)]
        return self.recalled + words, table, self.session.state_bytes()


def signed(word, bit):
    return ((word >> bit & 0xFF) ^ 0x80) - 0x80


def main(tools, fw, exe, image, program, samples, out):
    sys.path.insert(0, tools)
    arm = Arm(Path(fw), Path(program))
    files = {p.stem: p for p in sorted(Path(samples).rglob("*.nsmp4"))}
    head = {}
    for n, p in files.items():
        data = p.read_bytes()
        at, size = sty(data)
        head[n] = data[at:at + size]
    on = [n for n in files if head[n][ON]]
    seen = {bytes(head[n][79:89]) for n in on}
    off = {}
    for n in files:
        if not head[n][ON] and len({*head[n][RELEASES]}) > 1:
            off.setdefault(bytes(head[n][RELEASES]), n)
    plain = next(n for n in files if not head[n][ON])
    print(f"{len(files)} .nsmp4, {len(on)} with their attack on ({len(seen)} kinds), {len(off)} kinds of the others with "
          f"releases that differ; attack bytes of the others: {({bytes(head[n][ATTACKS]).hex() for n in files if not head[n][ON]})}")

    rows, states = {}, {}
    jobs = [(n, {}) for n in (*on, plain, *list(off.values())[:6])] + [(PLAYED[0], p) for p in PATCHES]
    for n, patch in jobs:
        s = bytearray(head[n])
        for k, v in patch.items():
            s[k] = v
        words, table, state = arm.choose(files[n].read_bytes(), patch)
        want = [law(*s[ATTACKS], i) if s[ON] else -64 for i in range(attack.ENTRIES)]
        got = [signed(w, 16) for w in table]
        assert got == want, (n, patch, [(i, a, b) for i, (a, b) in enumerate(zip(got, want)) if a != b])
        top = max(s[RELEASES])
        rel = [law(*(r - top + 64 for r in s[RELEASES]), i) for i in range(attack.ENTRIES)]
        assert [signed(w, 8) for w in table] == rel, (n, patch)
        rows[(*s[ATTACKS], s[ON])] = got
        if not patch and n in (*PLAYED, plain):
            states[n] = words, state
        print(f"{n} {patch or ''}: sty 79..88 {s[79:89].hex(' ')}, attack {got[0]} {got[64]} {got[128]} as the law", flush=True)

    plays = {}
    for n in (*PLAYED, plain):
        words, state = states[n]
        moves = [((), k, v) for k in KEYS for v in VELOCITIES]
        if n == PLAYED[0]:
            moves += [(((attack.ATTACK_ID, 30),), 60, 40), (((OCTAVE, 1),), 60, 40), (((attack.VELOCITY_ID, 3),), 60, 40)]
        for edits, key, v in moves:
            arm.session.load_state(state)
            more = [w for i, x in edits for w in arm.edit(i, x)]
            on_words = arm.play(60, arm.kd.note_on(key, v))
            down = [w for a, w in on_words if a == 0xC1DCC][-1]     # the key's word of slot 0
            assert signed(down, 16) == key - 60 + 12 * dict(edits).get(OCTAVE, 0)
            plays[n, edits, key, v] = words + more, on_words, signed(down, 16), down >> 8 & 0x7F
    with ThreadPoolExecutor(2) as pool:
        levels = list(pool.map(lambda p: base.core(exe, image, p[0], (p[1], []), passes=base.FIRST + LONGEST)[base.FIRST:, 0], plays.values()))

    lines = []
    for ((n, edits, key, v), (words, _, note, g)), t in zip(plays.items(), levels):
        y = [base.f32(int(u)) for u in t]
        assert y[0] > 0
        end = y.index(max(y))
        assert HEAD + end + 50 < len(y)
        kept = [*range(HEAD), *(HEAD + (end + 50) * i // KEPT for i in range(1, KEPT + 1))]
        s = head[n]
        knob = dict(edits).get(attack.ATTACK_ID, 0)
        decay = ((dict(words)[base.RATE[0] + 1] + 0x40000000) & 0xFFFFFFFF) >> 24
        print(f"{n} {edits or ''} key {key} velocity {v}: key word note {note:+d}, G {g}; first level {y[0]:.6g}, "
              f"top {max(y):.6g} after {end + 1} passes")
        what = {attack.ATTACK_ID: "ATTACK", OCTAVE: "OCTAVE SHIFT", attack.VELOCITY_ID: "VELOCITY"}
        lines.append((", ".join([n, *(f"{what[i]} {x}" for i, x in edits)]), *s[ATTACKS], s[ON], knob, decay, v, g, note, end, kept, [int(t[p]) for p in kept]))

    with open(out, "w", encoding="utf-8", newline="\n") as f:
        f.write("// Generated by tools/ns4_sample_attack_oracle.py from the Nord Stage 4 OS v1.66: its ARM's table of a sample's\n"
                "// attack at velocity 0, by the key, and PNO core 2's amp envelope levels on the ARM's words. Do not edit.\n"
                "#pragma once\n\n#include <cstdint>\n\nnamespace golden::sample_attack {\n\n"
                f"inline constexpr int kEntries = {attack.ENTRIES}, kTables = {len(rows)}, kNotes = {len(lines)}, kKept = {HEAD + KEPT};\n"
                "// The sample's `sty` bytes 82, 83, 84 and 88, and the table the ARM fills from them: entry 64 is key 60.\n"
                "struct Table { unsigned char low, mid, high, on; signed char index[kEntries]; };\n"
                "inline constexpr Table kTable[kTables] = {\n")
        for k, row in rows.items():
            f.write("    {" + ", ".join(map(str, k)) + ", {\n" + base.rows(row, "%d", 26) + "    }},\n")
        f.write("};\n\n// A note: the sample's bytes, ATTACK, DECAY, the MIDI velocity, the key byte and the key less 60 of the ARM's\n"
                "// key word (OCTAVE SHIFT in it), the pass the attack ends on, then passes from the first and their level's word.\n"
                "struct Note { unsigned char low, mid, high, on; int attack, decay, velocity, keyByte, key, end; int pass[kKept]; std::uint32_t level[kKept]; };\n"
                "inline constexpr Note kNote[kNotes] = {\n")
        for name, *fixed, kept, level in lines:
            f.write(f"    // {name}\n    {{" + ", ".join(map(str, fixed)) + ",\n     {" + ", ".join(map(str, kept)) + "},\n     {\n"
                    + base.rows(level, "0x%08X", 10) + "     }},\n")
        f.write("};\n\n}  // namespace golden::sample_attack\n")


if __name__ == "__main__":
    main(*sys.argv[1:])
