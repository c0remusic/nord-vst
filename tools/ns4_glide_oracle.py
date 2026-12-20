#!/usr/bin/env python3
"""GLIDE on the Stage 4's synth DSP, from its firmware (OS v1.66).

    python tools/ns4_glide_oracle.py ND_MATRIX_1_TOOLS SHARC-ORG ORG_CORE2.bin \\
        source/synth/glide_words.h tests/golden/synth_glide_oracle.h

Runs whole passes of the ORG core 2 image on nd-matrix-1's SHARC core, as tools/ns4_steal_oracle.py
does (its docstring says where the binaries come from; nd-matrix-1 is only read).

The glide is pc 0x1209DE..0x120A23, once a pass a voice, on its pitch word y (DM 0xC2716; an octave is
24 steps of 2^23), toward the key's t:

    on a new t:  span = w52 (t - y) + sign(t - y) (0.5 - w52) / 128
    each pass:   y += clip(T[index] span, +-|t - y|)          T = DM 0xB1259, Q31

w52 is strip word 52, 0.03 in the image; nothing on DM 0xE0034 among the ARM's messages over a reset, the
voice modes, GLIDE and keys (a run of 2026-12-17 that no tool here repeats). `index` is the top byte of
strip word 55, where the ARM writes GLIDE's knob - 64, plus a word of the voice's (DM(-9, I0)), 0 in these
runs: what writes it is not traced. So the rate holds all along a glide, and a longer one is faster.

The slot plays the key words the ARM sends in MONO and LEGATO (DM 0xC1DCD, low byte 0x80, with 0x21 on DM 0xC1DCC, for the first
key after a MODE change, 0x40 for every other). Written: T for the 128 bytes of the knob, w52, the pitch
word along glides of several lengths and knobs, and which keys glide.
"""

import struct
import sys

sys.dont_write_bytecode = True
TABLE = 0xB1259
WORD52 = 0xE0034
OCTAVE = 24 << 23
PITCH = 0xC2716
MONO, LEGATO = 1, 2
SETTLE = 8   # passes before the second key
# knob, the keys, then an event in the middle of the glide: a key, a turn of the knob or the key up, so many passes in
GLIDES = [(1, 60, 72), (20, 60, 72), (30, 60, 61), (30, 60, 64), (30, 72, 60), (30, 48, 84), (40, 60, 72), (64, 60, 67),
          (100, 72, 48), (127, 60, 72), (30, 60, 72, "key", 48, 40), (30, 60, 72, "knob", 60, 40), (30, 60, 72, "knob", 0, 40),
          (30, 60, 72, "off", 72, 40)]
PASSES = 440


def main(tools, exe, image, words_out, out):
    sys.path.insert(0, tools)
    import synth_adr_oracle as adr

    raw = open(image, "rb").read()
    table = struct.unpack_from("<128I", raw, 4 * (TABLE - 64))
    signed = lambda w: w - (1 << 32) if w >> 31 else w
    index = lambda knob: ((knob - 64) & 0xFF) << 24
    key = lambda note, low, on=True: (0x0B if on else 0x08) << 24 | ((note - 60) & 0xFF) << 16 | 0xE200 | low
    pitch = lambda note: (note - 60) * OCTAVE // 12

    def run(mode, knob, keys, passes, knobs=()):
        """The pitch word after each pass; `keys` are (pass, word)."""
        msgs = [(0, 3, 0x1C000000), (0, 0x2E9, 0x1C000000), (0, 38, 0x80000000), (0, 36, int(mode == LEGATO)), (0, 57, 0), (0, 58, 0)]
        msgs += [(p, 55, index(k)) for p, k in [(0, knob), *knobs]]
        rows = adr.run_script(exe, image, passes, pre={adr.CONTROLLER + 1: keys[0][1], adr.CONTROLLER: keys[0][1] ^ 0x80 ^ 0x21},
                              pokes=[(p, adr.CONTROLLER + 1, w) for p, w in keys[1:]]
                              + [(p, adr.CONTROLLER, w ^ 0x80 ^ 0x21) for p, w in keys[1:] if w & 0xFF == 0x80], msgs=msgs,
                              bufs=[f"{PITCH:#x}:1:f32", f"{WORD52:#x}:1:f32"])
        assert rows[passes - 1, 1][0] == share
        return [signed(rows[p, 0][0]) for p in range(passes)]

    share = adr.run_script(exe, image, 2, bufs=[f"{WORD52:#x}:1:f32"])[1, 0][0]
    lines = []

    def glide(knob, span, y, start, target):
        """Passes of one glide, all of one step but the last where it arrives: a line of the golden."""
        step = y[0] - start
        arrived = y[-1] == target
        assert step != 0 and all(w == start + step * (i + 1) for i, w in enumerate(y[:-1] if arrived else y))
        lines.append((knob, *span, start, step, len(y), y[-1]))
        print(f"GLIDE {knob:3}, {span[0] / OCTAVE:+.4f} to {span[1] / OCTAVE:+.4f} octaves, from {start / OCTAVE:+.4f}: {step / OCTAVE:+.4e} "
              f"octaves a pass, {len(y)} passes, {'there' if arrived else 'on its way'}")

    for knob, a, b, *then in GLIDES:
        at = SETTLE + then[2] if then else 0
        keys = [(0, key(a, 0x80)), (SETTLE, key(b, 0x40))] + ([(at, key(then[1], 0x40, then[0] == "key"))] if then and then[0] != "knob" else [])
        y = run(MONO, knob, keys, PASSES, [(at, then[1])] if then and then[0] == "knob" else [])
        first = next(p for p in range(SETTLE, PASSES) if y[p] != y[p - 1])   # the first pass on its way
        span = (pitch(a), pitch(b))
        if then and then[0] != "off":   # a key up changes nothing: one step all along (glide)
            step = y[first] - y[first - 1]
            change = next(p for p in range(at, PASSES) if y[p] != y[p - 1] + step)   # the first pass after the event
            glide(knob, span, y[first:change], y[first - 1], span[1])
            first = next(p for p in range(change, PASSES) if y[p] != y[p - 1])   # a new key first holds a pass
            if then[0] == "key":
                span = (y[first - 1], pitch(then[1]))
            else:
                knob = then[1]
        arrived = next((p for p in range(first, PASSES) if y[p] == span[1]), PASSES - 1)
        glide(knob, span, y[first:arrived + 1], y[first - 1], span[1])

    who = []
    for mode in (MONO, LEGATO):
        for knob, first, detached in ((64, 0, 0), (64, 0, 1), (0, 0, 0), (0, 0, 1), (64, 1, 0), (64, 1, 1)):
            keys = [(0, key(60, 0x80))] + [(SETTLE, key(60, 0x40, False))] * detached + [(SETTLE + 4, key(72, 0x80 if first else 0x40))]
            y = run(mode, knob, keys, 40)
            assert y[-1] != 0
            who.append((mode, knob, detached, first, int(any(0 < w < pitch(72) for w in y))))
            print(f"{('MONO', 'LEGATO')[mode - 1]}, GLIDE {knob}, {'detached' if detached else 'overlapping'}{', first' * first}: "
                  f"{'glides' if who[-1][4] else 'jumps'}")

    head = ("// Generated by tools/ns4_glide_oracle.py from the Nord Stage 4 OS v1.66 ORG core 2 image.\n"
            "// Do not edit. The firmware itself is not here: only {}.\n#pragma once\n\n#include <cstdint>\n")
    with open(words_out, "w", encoding="utf-8", newline="\n") as f:
        f.write(head.format("the words its glide reads"))
        f.write("\nnamespace nordvst::synth::glide_words {\n\n// T (DM 0xB1259 + the knob's byte - 64), Q31.\n"
                "inline constexpr std::int32_t kRate[128] = {\n")
        for i in range(0, 128, 8):
            f.write("    " + " ".join(f"0x{w:08X}," for w in table[i:i + 8]) + "\n")
        f.write("};\n// Strip word 52, Q31.\ninline constexpr std::int32_t kShare = 0x%08X;\n\n}  // namespace nordvst::synth::glide_words\n" % share)
    with open(out, "w", encoding="utf-8", newline="\n") as f:
        f.write(head.format("the words its glide computes"))
        f.write("\nnamespace golden::glide {\n\n// A glide at knob byte `knob` toward `to`, its span taken at `from`: from the pitch word `start` it moves\n"
                "// `step` a pass, and stands at `end` after `passes`, where `to` cuts its last step short. 24 steps of\n"
                "// 2^23 to the octave, 0 at note 60.\n"
                "struct Glide {\n    int knob;\n    std::int32_t from, to, start, step;\n    int passes;\n    std::int32_t end;\n};\n"
                "inline constexpr Glide kGlides[] = {\n")
        for line in lines:
            f.write("    {%d, %d, %d, %d, %d, %d, %d},\n" % line)
        f.write("};\n\n// Whether a second key glides from the first, after it (detached) or over it; `first`, the key word the\n"
                "// ARM sends for the first key after a MODE change.\n"
                "struct Who {\n    int mode, knob;   // 1 MONO, 2 LEGATO\n    bool detached, first, glides;\n};\ninline constexpr Who kWho[] = {\n")
        for mode, knob, *flags in who:
            f.write("    {%d, %d, %s},\n" % (mode, knob, ", ".join(str(bool(x)).lower() for x in flags)))
        f.write("};\n\n}  // namespace golden::glide\n")


if __name__ == "__main__":
    main(*sys.argv[1:])
