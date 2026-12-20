#!/usr/bin/env python3
"""A SAMPLES voice of the Stage 4 through the filter's DRIVE block, from its firmware (OS v1.66).

    uv run --no-project --with unicorn --with numpy python -B tools/ns4_samples_drive_oracle.py \\
        ND_MATRIX_1_TOOLS FW_DIR SHARC-SYS PNO_CORE2.bin SAMPLE.nsmp4 "Acoustic Guitar.ns4p" WORK \\
        tests/golden/synth_samples_drive.h

The arguments are those of ns4_synth_level_oracle.py, whose capture and runner this uses: the ARM's words of
Acoustic Guitar (layer A in SAMPLES), note 60, into the voice core, its input stage 0x124C3A fed a 500 Hz sine of 2.5
as the SY chip feeds it, its started bit set (without it the amp stands at its first step, V 0.007). Over them, the words
the ARM sends for a filter type and DRIVE: strip word 1 in the load, words 42..47 from the ARM's records
(ndm1_synth_drive_oracle.py). FILTER ON off is the null stage with DRIVE 0's record, as the ARM sends it.

Written: passes of each case in synth_drive_oracle.h's kBlock layout, the voice record as x, the bus after the block as
out. Before that:
- the block's model (ndm1_synth_drive_oracle.py) must give every bus word of every case, at passes from the key on, and
  wherever the curve is not the line, the record times V, the amp with no block, must miss by over 1 %;
- V must come up near 1 on the velocity word's 1.0, and each curve be read past half its range;
- the ladder's f16, its cutoff index at 120, as every case's, and RES at 127, must be the f16 of that index and not of the octave above.
"""

import sys
from pathlib import Path

import ndm1_synth_drive_oracle as drive
import ns4_synth_level_oracle as level
import numpy as np

V, A, F16, CURVE_AT = drive.V, drive.A, drive.FRAME + 16, drive.TAB
WORD1, CUTOFF, RES = 0xE0001, 0xE02E9, 0xE02EF
INDEX = 120   # the ladder's cutoff index: the word is (index - 52) << 24, its position 0.36083 + 0.0079301 (index - 52)
FILTERS = (("LP24", 0x8612566E, 0, range(4)), ("LP M", 0x8612549D, 1, range(4)), ("FILTER ON off", 0x86125B79, 0, range(1)))
KEPT = 8   # the passes written a case


def f16_at(index, words):
    return float(drive.ld(drive.ladder_gains_model(0.36083 + 0.0079301 * (index - 52), 127, words)[0]))


def main(tools, fw, exe, image, sample, program, work, out):
    work = Path(work)
    work.mkdir(parents=True, exist_ok=True)
    rows = level.capture(Path(tools), Path(fw), Path(sample), Path(program), work)
    level.TAPS = ((level.RECORD, 8), (level.BUS, 8), (V, 2), (A, 2), (F16, 4), (CURVE_AT, 1), (level.STAGE, 1))
    level.PASSES, level.FROM = 4000, level.ON
    words = drive.image_words(Path(image))   # the curves, at the same addresses as ORG core 2's
    sine = 2.5 * np.sin(2 * np.pi * 500 * np.arange(2 * level.PASSES) / 43402.34375)
    kept = []
    for name, word1, ladder, drives in FILTERS:
        for d in drives:
            flag, gain_in, gain_out = drive.arm_records()[ladder][d]
            mine = [dict(r, w2=word1) if (r["chip"], r["core"], r["dm"]) == ("PNO", 2, WORD1) else r for r in rows]
            opened = {CUTOFF: (INDEX - 52) << 24} | ({RES: 0x3F000000} if ladder else {})
            record = {drive.STRIP + i: w for i, w in enumerate((gain_in, gain_in, gain_out, gain_out, flag, flag))}
            t = level.run(exe, image, mine, work, level.POKES | opened | record, sine, 1)
            assert (t[level.STAGE] == level.SAMPLE_STAGE).any(), "a SAMPLES voice"
            block = total = 0
            plain, reach = 0.0, 0.0
            at = range(60, len(t[V]), 41)
            for k in at:
                lanes = lambda a: [[int(t[a][k][2 * j + lane]) for j in range(4)] for lane in range(2)]
                c = {"table": int(t[CURVE_AT][k][0]), "w42": [gain_in] * 2, "w44": [gain_out] * 2,
                     "V": t[V][k].tolist(), "A": t[A][k].tolist(), "f16": t[F16][k][:2].tolist(),
                     "f18": t[F16][k][2:].tolist(), "x": lanes(level.RECORD), "bus": [[0] * 4] * 2, "out": lanes(level.BUS)}
                model = drive.block_model(c, words)
                for lane in range(2):
                    for j in range(4):
                        x = drive.fmul(drive.ld(c["x"][lane][j]), drive.ld(c["V"][0]))
                        total += 1
                        block += model[lane][j] == c["out"][lane][j]
                        plain = max(plain, abs(float(x - drive.ld(c["out"][lane][j]))))
                        reach = max(reach, abs(float(x * drive.ld(c["f16"][lane]) * drive.ld(gain_in))))
                if k in at[::len(at) // KEPT][:KEPT]:
                    kept.append(c)
            peak, bus = level.real(t[V]).max(), np.abs(level.real(t[level.BUS])).max()
            print(f"{name} DRIVE {d}: the block gives {block} of {total} bus words, the record x V is {plain / bus:.2g} of the "
                  f"bus's peak off; V to {peak:.3f}, the curve read to {reach:.2f}")
            assert block == total and 0.95 < peak <= 1.0
            assert not flag or (plain > 0.01 * bus and reach > 0.5)
            if ladder:
                f16 = level.real(t[F16])[-1, 0]
                print(f"    f16 {f16:.5f}; the index's {f16_at(INDEX, words):.5f}, an octave up {f16_at(INDEX + 12, words):.5f}")
                assert abs(f16 - f16_at(INDEX, words)) < 2e-3 < abs(f16 - f16_at(INDEX + 12, words))
    table = {drive.LINE: 0, drive.CURVE: 1, drive.LADDER_CURVE: 2}
    flat = []
    for c in kept:
        flat += [table[c["table"]]] + sum((c[w] for w in ("w42", "w44", "V", "A", "f16", "f18")), [])
        for lane in range(2):
            flat += c["x"][lane] + c["bus"][lane] + c["out"][lane]
    Path(out).write_text(
        "// GENERATED by tools/ns4_samples_drive_oracle.py from the Stage 4 firmware's voice core (OS v1.66, PNO core 2)\n"
        "// playing a SAMPLES voice; do not edit. Cases in synth_drive_oracle.h's kBlock layout: LP24 and LP M at DRIVE\n"
        f"// 0..3, then FILTER ON off, {KEPT} passes each. x is the voice record, out the bus after the block.\n"
        "#pragma once\n#include <cstdint>\n\nnamespace nordvst::golden::synth_samples_drive {\n\n"
        f"inline constexpr int kCases = {len(kept)};\n" + drive.fmt("kBlock", flat)
        + "\n}  // namespace nordvst::golden::synth_samples_drive\n", encoding="utf-8", newline="\n")


if __name__ == "__main__":
    main(*sys.argv[1:])
