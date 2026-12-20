"""Oracle goldens of SHAPE Triangle, Saw and Square (SHAPE 0, 1, 2) on their shape word, from
nd-matrix-1's SHARC runner: the word each reads, what writes it, and their output across it.

Runs the firmware itself in nd-matrix-1's oracle (sharc-org, one pass a trial, through its
tools/synth_wave_oracle.py run_pass) and writes tests/golden/synth_shape_word_oracle.h.

1. The link, run end to end. The ARM writes the OSC CTRL knob as DM(0xE02EE) = knob / 127 - 0.5
   (nd-matrix-1 docs/research/data/synth-knob-laws.csv, 0x128 Edt_Syn_kOscCtrl, VERIFIED by run).
   With that word alone set, the pass moves both copies of the strip's shape word, DM(17, I2) (what
   SHAPE 0 and 2 read) and DM(-5, I2) (SHAPE 1, and every other stage that reads s5), towards
   word + 0.5 (a first-order slew over some hundred passes): s5 = knob / 127; the second word of
   the Square's law, DM(19, I2), stays 0. The run exits 1 when a knob of KNOBS does not settle there.
2. The outputs: TRIALS trials a stage, random phase, note (two octaves under the image's idle pitch
   to three over it, 66 Hz to 2.1 kHz) and shape word (DM(0xC271A), the
   term of the same sum that outlives a pass), at the UNISON 0 words (oscillator 1 of lane x alone,
   ratio, weight and gain 1). nd-matrix-1's Python models must give every oracle word, and none with
   the shape word held at its idle 0.5: the run exits 1 otherwise. The goldens are the oracle's words.

    py -3.13 -I -B tools/ndm1_synth_shape_word_oracle.py <copy>/tools SHARC_ORG ORG_CORE2_SRAM

Run against a COPY of nd-matrix-1's tools, its docs/research/data beside it; the SRAM image as
tools/ndm1_synth_pure_oracle.py says. Nothing of the firmware is written out but the words named above.
"""

from __future__ import annotations

import argparse
import csv
import random
import subprocess
import sys
import tempfile
from pathlib import Path

GOLDEN = Path(__file__).resolve().parent.parent / 'tests' / 'golden' / 'synth_shape_word_oracle.h'
STAGES = (('Triangle', 0x1212D3), ('Saw', 0x12169D), ('Square', 0x121AB5))
KNOB_WORD = 0xE02EE
KNOBS = (0, 32, 64, 96, 127)
SETTLE_PASSES = 1536
TRIALS = 24


def arr(name: str, v: list[int]) -> str:
    body = ',\n    '.join(', '.join('0x%08x' % x for x in v[i:i + 8]) for i in range(0, len(v), 8))
    return f'inline constexpr std::uint32_t {name}[{len(v)}] = {{\n    {body}}};\n'


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('tools', type=Path)
    ap.add_argument('sharc_org')
    ap.add_argument('org_core2_sram')
    ns = ap.parse_args()
    sys.path.insert(0, str(ns.tools))
    import synth_wave_model as m  # noqa: E402
    import synth_wave_oracle as o  # noqa: E402

    shape_word = o.RECORD + 17   # DM(17, I2) of channel 0, lane x
    read = (shape_word, o.RECORD - 5, o.RECORD + 19)   # its other copy, and the Square's second word

    def settled(stage: int, word: int) -> list[float]:
        with tempfile.TemporaryDirectory() as tmp:
            script, out = Path(tmp, 'm.txt'), Path(tmp, 'o.csv')
            script.write_text(f'0 {o.A_ENTRY:#x} {stage:#x}\n0 {KNOB_WORD:#x} {word:#x}\n')
            cmd = [ns.sharc_org, ns.org_core2_sram]
            for dev in o.DEVS:
                cmd += ['--dev', dev]
            cmd += ['--passes', str(SETTLE_PASSES), '--msg-base', '0', '--msg-script', str(script), '--csv', str(out)]
            for a in read:
                cmd += ['--buf', f'{a:#x}:1:f32']
            subprocess.run(cmd, capture_output=True, check=True)
            last = {int(r['address'], 16): int(r['raw'], 16) for r in csv.DictReader(out.open())}   # rows in pass order
            return [float(m.ld(last[a])) for a in read]

    ok = True
    for name, stage in STAGES:
        for knob in KNOBS:
            a, b, second = settled(stage, m.f2u(knob / 127.0 - 0.5))
            good = max(abs(a - knob / 127.0), abs(b - knob / 127.0)) < 1e-3 and second == 0.0
            ok &= good
            print(f'{name} OSC CTRL {knob}: shape words {a:.5f} {b:.5f}, knob / 127 {knob / 127.0:.5f}{"" if good else "  OFF"}')

    one, zero = m.f2u(1.0), m.f2u(0.0)
    dt, phase, shape, out = [], [], [], []
    for s, (name, stage) in enumerate(STAGES):
        good = idle = 0
        for t in range(TRIALS):
            rng = random.Random(1000 * s + t)
            v = (-0.5, 0.5)[t] if t < 2 else rng.uniform(-0.5, 0.5)   # OSC CTRL's two ends first
            pitch = int(rng.uniform(-24.0, 36.0) * 0x01000000) & 0xFFFFFFFF
            lanes = [m.Lane(pitch=0, phase1=rng.getrandbits(32), phase2=0, shape_a=0, shape_b=0, ratio1=one, ratio2=one,
                            weights=(zero, one, zero, zero), out_gain=one, pulse=0, pitch_src=pitch, s5_src=m.f2u(v))
                     for _ in (0, 1)]
            got = o.run_pass(ns.sharc_org, ns.org_core2_sram, lanes, stage)
            words = [got[o.RECORD - 13 + 2 * k] for k in range(4)]
            for i, ln in enumerate(lanes):
                ln.pitch, ln.shape_a, ln.shape_b = got[o.RECORD - 29 + i], got[shape_word + i], got[shape_word + 2 + i]
            good += [w & 0xFFFFFFFF for w in o.MODELS[stage](lanes)[0][0]] == words
            # the stage takes the increment as a Q31 fraction: a cycle is 2, so dt is half the pitch word
            dt.append(m.f2u(float(m.ld(lanes[0].pitch)) / 2.0))
            phase.append(lanes[0].phase1)
            shape.append(lanes[0].shape_a)
            out += words
            for ln in lanes:
                ln.shape_a = m.f2u(0.5)
            idle += [w & 0xFFFFFFFF for w in o.MODELS[stage](lanes)[0][0]] == words
        ok &= good == TRIALS and idle == 0
        print(f'{name}: the model gives {good} of {TRIALS} passes; with the shape word at 0.5, {idle}')
    if not ok:
        return 1
    GOLDEN.write_text(
        '// GENERATED by tools/ndm1_synth_shape_word_oracle.py from the firmware run in nd-matrix-1\'s\n'
        '// SHARC oracle; do not edit. SHAPE 0, 1, 2 (kTrials trials each, in that order), one call:\n'
        '// kDt the increment in cycles and kShape the shape word (float bits), kPhase the phase before the\n'
        '// call (Q32 cycles), kOut lane x\'s 4 words at UNISON 0, gain 1.\n'
        '#pragma once\n#include <cstdint>\n\nnamespace nordvst::golden::synth_shape_word {\n\n'
        f'inline constexpr int kTrials = {TRIALS};\n'
        + arr('kDt', dt) + arr('kPhase', phase) + arr('kShape', shape) + arr('kOut', out)
        + '\n}  // namespace nordvst::golden::synth_shape_word\n', encoding='utf-8', newline='\n')
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
