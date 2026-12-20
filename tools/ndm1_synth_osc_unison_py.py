"""UNISON on the single-oscillator stages (analog-port ticket 12): the level words and the goldens.

Writes
- source/synth/osc_unison_tables.h: for each ANALOG (category, wave) of a firmware stage the port
  plays, at UNISON levels 0..3, the P words its two-oscillator, two-lane mix reads at the lane x
  output: the ratios P[-32] / P[-31] (oscillator 1, lanes x / y), P[-30] / P[-29] (oscillator 2),
  the weights P[-16] (osc 1 x), P[-13] (osc 1 y), P[-12] (osc 2 x), P[-9] (osc 2 y) and P[16];
  and lane y's (ticket 17): P[-15] (osc 1 y), P[-14] (osc 1 x), P[-11] (osc 2 y), P[-10] (osc 2 x)
  and P[17]; level n is (a, b) = (n, n) (ASSUMED mapping), the a = b = 0 words with both deltas applied, as
  tools/ndm1_synth_unison_variants_dump.rs builds them (docs/research/data/synth-p-words.csv,
  VERIFIED by run);
- tests/golden/synth_osc_unison_py.h: nd-matrix-1's firmware-exact Python models of those stages
  (synth_stage_sub.py, ...; their mix synth_wave_model.mix_lanes) fed the level words, running
  from phase 0, both lanes' words (lane y's since ticket 17, each lane through its own output
  high pass): the golden the port's two-lane form is held to, at each stage's existing bound.
  PURE 0..5 (ticket 16) on synth_wave_model's stage_sine, stage_triangle, stage_saw and
  stage_pulse, the pulse types at the width s5 cycles (their pulse word W = s5 2^31: the port
  feeds W from OSC CTRL); the noise stages (PURE 6, MISC 0, MISC 1) from the generator words after
  boot, lane x 3 and lane y 4 (VERIFIED, ticket 16's trace), their states carried from call to call.

Run (py -3.13 -I -B) against a COPY of nd-matrix-1's tools (they import each other, and a run in
the checkout would leave __pycache__ in it):
    ndm1_synth_osc_unison_py.py <copy>/tools
"""
import csv
import sys
from pathlib import Path

sys.path.insert(0, sys.argv[1])
import synth_stage_shape3 as shape3  # noqa: E402
import synth_stage_shape_sine as sine  # noqa: E402
import synth_stage_shape_sine2 as sine_hp  # noqa: E402
import synth_stage_shape_sine3 as sine3  # noqa: E402
import synth_stage_shape4 as shape4  # noqa: E402
import synth_stage_shapes as shapes  # noqa: E402
import synth_stage_golden11 as g11  # noqa: E402
import synth_stage_misc as misc  # noqa: E402
import synth_stage_noise as noise  # noqa: E402
import synth_stage_sub as sub  # noqa: E402
import synth_stage_sync as sync  # noqa: E402
import synth_stage_sync1 as sync1  # noqa: E402
import synth_stage_sync3 as sync3  # noqa: E402
import synth_stage_sync6 as sync6  # noqa: E402
import synth_stage_sync7 as sync7  # noqa: E402
import synth_wave_model as m  # noqa: E402

ROOT = Path(__file__).resolve().parent.parent
DATA = Path(sys.argv[1]).parent / 'docs' / 'research' / 'data'



def misc2_carried(lanes):
    """synth_stage_misc.stage_misc2, its operations in its order, with each lane's output high pass
    state carried in `ln.hp` from call to call (the model reads the state, it returns none)."""
    words = sync.table()
    res = [misc.fm_lane(ln, words) for ln in lanes]
    filt = []
    for r, ln in zip(res, lanes, strict=True):
        state = ln.hp or sine_hp.HP_IDLE
        y = sine_hp.output_high_pass(r[0], state)
        ln.hp = (r[0][3], y[3], state[2])
        filt.append(y)
    return misc.common_mix(lanes, filt), [r[1] for r in res], [r[2] for r in res]


def pure_pulse(lanes):
    """synth_wave_model.stage_pulse at the width s5 (`spread`) cycles: the pulse word W = s5 2^31
    (the stage's offset 2W in Q32 cycles)."""
    for ln in lanes:
        ln.pulse = m.fix(m.ld(ln.spread), 31)
    return m.stage_pulse(lanes)


def sync_pulse(word):
    """synth_stage_sync3.stage_sync3 on a type's pulse word DM(-8, I1) (sync.h kPulseSquare ..)."""
    def stage(lanes, **kw):
        for ln in lanes:
            ln.pulse = word
        return sync3.stage_sync3(lanes, **kw)
    return stage


def noise_carried(lanes):
    """synth_stage_noise.stage_noise, each lane's generator word carried from call to call."""
    res, states, _ = noise.stage_noise(lanes)
    for ln, s in zip(lanes, states, strict=True):
        ln.state = s
    return res, [0, 0], [0, 0]


def misc0_carried(lanes):
    """synth_stage_misc.stage_misc0, its operations in its order, each lane's generator word, pink
    rows, counter and output high pass carried from call to call."""
    filt = []
    for ln in lanes:
        out, s, counter, rows = misc.pink_lane(ln)
        state = ln.hp or sine_hp.HP_IDLE
        y = sine_hp.output_high_pass(out, state)
        ln.hp = (out[3], y[3], state[2])
        ln.state, ln.counter, ln.rows = s, counter, tuple(rows)
        filt.append(y)
    return misc.common_mix(lanes, filt), [0, 0], [0, 0]


def misc1_carried(lanes):
    """synth_stage_misc.stage_misc1, each lane's generator word and low-pass word carried."""
    outs = []
    for ln in lanes:
        out, s, zw = misc.lowpass_lane(ln)
        ln.state, ln.lp = s, zw
        outs.append(out)
    return misc.common_mix(lanes, outs), [0, 0], [0, 0]


SYNC3, SYNC4, SYNC5 = (sync_pulse(w) for w in (0x40000000, 0x55555580, 0x73333300))
# (category, wave, stage function) of the ported single-oscillator stages, family by family. MISC 2
# is one oscillator a lane (its phase 2 the modulator), mixed by the noise stages' common_mix: lane
# x's output (lane y's P[-13] + its own P[-16]) P[16], the high pass on each lane before it.
STAGES = [
    (1, 0, 'SUB OSC 0', sub.stage_sub_osc),
    (3, 0, 'SHAPE 0', m.stage),
    (3, 2, 'SHAPE 2', shapes.stage_shape_square),
    (3, 3, 'SHAPE 3', shape3.stage_shape3),
    (3, 4, 'SHAPE 4', shape4.stage_shape4),
    (4, 0, 'SHAPE SINE 0', sine.stage_shape_sine),
    (4, 1, 'SHAPE SINE 1', sine.stage_shape_sine_1),
    (4, 2, 'SHAPE SINE 2', sine.stage_shape_sine_2),
    (4, 3, 'SHAPE SINE 3', sine3.stage_shape_sine_3),
    (4, 4, 'SHAPE SINE 4', sine_hp.stage_shape_sine_4),
    (4, 5, 'SHAPE SINE 5', sine.stage_shape_sine_5),
    (2, 1, 'SYNC 1', sync1.stage_sync1),
    (2, 6, 'SYNC 6', sync6.stage_sync6),
    (2, 7, 'SYNC 7', sync7.stage_sync7),
    (2, 8, 'SYNC 8', sync6.stage_sync8),
    (7, 2, 'MISC 2', misc2_carried),
    (0, 0, 'PURE 0', m.stage_sine),
    (0, 1, 'PURE 1', m.stage_triangle),
    (0, 2, 'PURE 2', m.stage_saw),
    (0, 3, 'PURE 3', pure_pulse),
    (0, 4, 'PURE 4', pure_pulse),
    (0, 5, 'PURE 5', pure_pulse),
    (0, 6, 'PURE 6', noise_carried),
    (7, 0, 'MISC 0', misc0_carried),
    (7, 1, 'MISC 1', misc1_carried),
    (3, 1, 'SHAPE 1', m.stage_shape_saw),
    (2, 2, 'SYNC 2', sync.stage_sync2),
    (2, 3, 'SYNC 3', SYNC3),
    (2, 4, 'SYNC 4', SYNC4),
    (2, 5, 'SYNC 5', SYNC5),
]
# The generator words after boot (ticket 16's trace, VERIFIED): lane x 3, lane y 4.
NOISE_BOOT = (3, 4)
# The stages that end on the output high pass: run without it, then it on lane x's words with its
# state carried from call to call (the model takes the state as an input, the idle one by default).
HP = {sine_hp.stage_shape_sine_4, sync1.stage_sync1, SYNC3, SYNC4, SYNC5}
LEVELS = (0, 1, 2, 3)
DTS = (0.002, 0.01, 0.06, 0.15)   # cycles a stage sample: low, mid, high, inside the saw's fade
S5S = (0.2, 0.7)
CALLS = 64


ROWS = list(csv.DictReader((DATA / 'synth-p-words.csv').open(encoding='utf-8')))


def level_words(ty, n):
    def rows(a, b):
        return {int(r['p_index']): int(r['word'], 16) for r in ROWS
                if int(r['type']) == ty and r['a'] == str(a) and r['b'] == str(b)}
    w = rows(0, 0)
    if n:
        w.update(rows(n, 0))
        w.update(rows(0, n))
    return w


ONE, ZERO = m.f2u(1.0), m.f2u(0.0)


def lanes_for(words, dt, s5):
    p = lambda i, d: words.get(i, d)  # noqa: E731
    # the shape word as both the SHAPE stages' DM(17) and the others' s5 (each reads one)
    return [m.Lane(pitch=m.f2u(2.0 * dt), phase1=0, phase2=0, shape_a=m.f2u(s5), shape_b=ZERO,
                   ratio1=p(-32 + lane, ONE), ratio2=p(-30 + lane, ONE),
                   weights=(p(-14 + lane, ZERO), p(-16 + lane, ZERO), p(-12 + lane, ZERO), p(-10 + lane, ZERO)),
                   out_gain=p(16 + lane, ZERO), spread=m.f2u(s5), state=NOISE_BOOT[lane])
            for lane in (0, 1)]


def run(fn, words, dt, s5, phases):
    """Both lanes' words of CALLS calls from phase 0, (lane x, lane y); each call's input phases
    into `phases` (oscillator 1 of lanes x, y, oscillator 2 of lanes x, y, Q32 cycles)."""
    lanes = lanes_for(words, float(m.ld(m.f2u(dt))), s5)
    out = ([], [])
    hp = [sine_hp.HP_IDLE, sine_hp.HP_IDLE]   # each lane's own high pass
    for _ in range(CALLS):
        phases += [lanes[0].phase1, lanes[1].phase1, lanes[0].phase2, lanes[1].phase2]
        if fn in HP:
            res, ph1, ph2 = fn(lanes, high_pass=False)
            ys = []
            for lane in (0, 1):
                y = sine_hp.output_high_pass(res[lane], hp[lane])
                hp[lane] = (res[lane][3], y[3], hp[lane][2])
                ys.append(y)
            res = ys
        else:
            res, ph1, ph2 = fn(lanes)
        for lane in (0, 1):
            out[lane].extend(w & 0xFFFFFFFF for w in res[lane])
        for ln, a, b in zip(lanes, ph1, ph2, strict=True):
            ln.phase1, ln.phase2 = a, b
    return out


def arr(name, v, fmt='0x%08x'):
    body = ',\n    '.join(', '.join(fmt % x for x in v[i:i + 8]) for i in range(0, len(v), 8))
    return f'inline constexpr std::uint32_t {name}[{len(v)}] = {{\n    {body}}};\n'


# lane x's (ticket 12), then lane y's (ticket 17): its weights P[-15] (osc 1 y), P[-14] (osc 1 x),
# P[-11] (osc 2 y), P[-10] (osc 2 x) and its gain P[17]
WORDS = (-32, -31, -30, -29, -16, -13, -12, -9, 16, -15, -14, -11, -10, 17)
# A test-only set of words far from the levels' (ratios a fifth and more apart, every weight on),
# so that a two-lane form that takes an oscillator's increment from the wrong place shows: the
# models are VERIFIED for any words (nd-matrix-1's oracle ran them on random ratios and weights).
STRESS = {-32: 1.3, -31: 0.8, -30: 1.7, -29: 0.6, -16: 0.6, -15: 0.55, -14: 0.5, -13: 0.45,
          -12: 0.4, -11: 0.35, -10: 0.3, -9: 0.25, 16: 0.25, 17: 0.25}


def main():
    tables, golden, goldenY, phases = [], [], [], []
    for cat, wave, name, fn in STAGES:
        ty = g11.type_of(cat, wave)
        for n in LEVELS:
            w = level_words(ty, n)
            tables.append([w.get(i, ONE if i < -28 else ZERO) for i in WORDS])
        for n in LEVELS + ('stress',):
            w = level_words(ty, n) if n != 'stress' else {k: m.f2u(v) for k, v in STRESS.items()}
            for dt in DTS:
                for s5 in S5S:
                    x, y = run(fn, w, dt, s5, phases)
                    golden += x
                    goldenY += y
        print(name, 'type', ty, 'done', file=sys.stderr)
    pairs = ', '.join(f'{{{c}, {w}}}' for c, w, _, _ in STAGES)
    (ROOT / 'source' / 'synth' / 'osc_unison_tables.h').write_text(
        '#pragma once\n'
        '// GENERATED by tools/ndm1_synth_osc_unison_py.py from nd-matrix-1\n'
        '// docs/research/data/synth-p-words.csv; do not edit. PolyForm Noncommercial 1.0.0.\n'
        '//\n'
        '// kOscUnisonBits[stage][level]: the P words a single-oscillator stage\'s two-oscillator,\n'
        '// two-lane mix reads at UNISON level 0..3, (a, b) = (level, level) (ASSUMED): P[-32], P[-31],\n'
        '// P[-30], P[-29] (ratios: osc 1 x, y; osc 2 x, y), P[-16], P[-13], P[-12], P[-9] (weights:\n'
        '// osc 1 x, osc 1 y, osc 2 x, osc 2 y at lane x), P[16] (gain), then lane y\'s: P[-15],\n'
        '// P[-14], P[-11], P[-10] (weights: osc 1 y, osc 1 x, osc 2 y, osc 2 x at lane y), P[17]\n'
        '// (gain). VERIFIED words.\n'
        '#include <cstdint>\n\nnamespace nordvst::synth::osc_unison_words {\n\n'
        f'inline constexpr int kStageCount = {len(STAGES)};\n'
        f'inline constexpr int kStages[{len(STAGES)}][2] = {{{pairs}}};   // (category, wave)\n'
        f'inline constexpr std::uint32_t kOscUnisonBits[{len(STAGES)}][4][{len(WORDS)}] = {{\n'
        + ''.join('    {' + ', '.join('{' + ', '.join('0x%08x' % x for x in tables[4 * s + n]) + '}'
                                      for n in range(4)) + '},\n' for s in range(len(STAGES)))
        + '};\n\n}  // namespace nordvst::synth::osc_unison_words\n', encoding='utf-8', newline='\n')
    dts = [m.f2u(float(m.ld(m.f2u(d)))) for d in DTS]
    (ROOT / 'tests' / 'golden' / 'synth_osc_unison_py.h').write_text(
        '// GENERATED by tools/ndm1_synth_osc_unison_py.py from nd-matrix-1\'s Python stage models fed\n'
        '// the UNISON level words; do not edit. PolyForm Noncommercial 1.0.0. kOut: stages (kStages of\n'
        '// osc_unison_tables.h) outer, levels 0..3 then the stress words (kStress), dt (kDt), s5 (kS5),\n'
        '// kCalls calls of 4 lane x words (kOut) and 4 lane y words (kOutY, ticket 17),\n'
        '// from phase 0; kPhase the input phases of each call (osc 1 x, y, osc 2 x, y; Q32). The\n'
        '// models include P[16] (P[17] on lane y); the port applies it in the level table.\n'
        '#pragma once\n#include <cstdint>\n\nnamespace nordvst::golden::synth_osc_unison {\n\n'
        f'inline constexpr int kCalls = {CALLS};\n'
        + arr('kStress', [m.f2u(STRESS[i]) for i in WORDS]) + arr('kDt', dts) + arr('kS5', [m.f2u(s) for s in S5S])
        + arr('kOut', golden) + arr('kOutY', goldenY) + arr('kPhase', phases)
        + '\n}  // namespace nordvst::golden::synth_osc_unison\n', encoding='utf-8', newline='\n')
    print('rows', len(golden) // 4)


main()
