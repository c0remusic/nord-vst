"""The WAVE stage's P words and their golden (analog-port ticket 15).

Writes
- source/synth/wave_unison_tables.h: the P words the WAVE stage 0x1247B6 (strip type 54) reads
  for lane x at UNISON levels 0..3, in osc_unison_tables.h's layout: P[-32], P[-31], P[-30],
  P[-29] (ratios: oscillator a, lanes x / y; oscillator b, lanes x / y), P[-16], P[-13], P[-12],
  P[-9] (weights at lane x: osc a own, osc a cross, osc b own, osc b cross) and P[16]; level n is
  (a, b) = (n, n) (ASSUMED mapping, ticket 12's), the a = b = 0 words with both deltas applied
  (docs/research/data/synth-p-words.csv, type 54, VERIFIED by run);
- tests/golden/synth_wave_unison_py.h: nd-matrix-1's firmware-exact Python model of the stage
  (synth_stage_wave.stage_wave, 320 of 320 oracle words) on the boot table, fed those words and a
  stress set, from phase 0, its biquad states carried from call to call; both lanes' output words
  (lane y's since ticket 17) and each call's input phases.

Run (py -3.13 -I -B) against a COPY of nd-matrix-1's tools (they import each other, and a run in
the checkout would leave __pycache__ in it), with docs/research/data beside it:
    ndm1_synth_wave_unison_py.py <copy>/tools
"""
import csv
import functools
import sys
from pathlib import Path

sys.path.insert(0, sys.argv[1])
import synth_stage_super2 as s2  # noqa: E402
import synth_stage_wave as wave  # noqa: E402
import synth_wave_model as m  # noqa: E402

ROOT = Path(__file__).resolve().parent.parent
DATA = Path(sys.argv[1]).parent / 'docs' / 'research' / 'data'
TYPE = 54   # the WAVE bank, kOscBank 3
LEVELS = (0, 1, 2, 3)
# cycles a stage sample: low, mid, high, inside the fade; few significant bits, so that the stress
# ratios' increments are exact in the port's float step as in the firmware's FIX (the level words'
# ratios, full words, keep the step's rounding in the test)
DTS = (0.001953125, 0.009765625, 0.0625, 0.150390625)
CALLS = 64
# lane x's, then lane y's (ticket 17), in osc_unison_tables.h's layout
WORDS = (-32, -31, -30, -29, -16, -13, -12, -9, 16, -15, -14, -11, -10, 17)
# A test-only set of words: every ratio apart (inside the half octave the 6-word buffer holds) and
# every weight on, so that a two-lane form that reads the wrong oscillator or weight shows.
STRESS = {-32: 1.25, -31: 0.875, -30: 1.375, -29: 0.75, -16: 0.6, -15: 0.55, -14: 0.5, -13: 0.45,
          -12: 0.4, -11: 0.35, -10: 0.3, -9: 0.25, 16: 0.25, 17: 0.25}

# The table's int16 samples sign-extended, the port's reading (wave_bank.h, ASSUMED, as fw_wave.rs
# and SUPER 2..4): the model zero-extends them as the oracle loads them, and stage_wave takes no
# switch, so its fir_lane is given the one synth_stage_super2 already has.
s2.fir_lane = functools.partial(s2.fir_lane, signed=True)

ROWS = list(csv.DictReader((DATA / 'synth-p-words.csv').open(encoding='utf-8')))
ONE, ZERO = m.f2u(1.0), m.f2u(0.0)


def level_words(n):
    def rows(a, b):
        return {int(r['p_index']): int(r['word'], 16) for r in ROWS
                if int(r['type']) == TYPE and r['a'] == str(a) and r['b'] == str(b)}
    w = rows(0, 0)
    if n:
        da, db = rows(n, 0), rows(0, n)
        assert all(da[i] == db[i] for i in da.keys() & db.keys()), f'deltas ({n}, 0) and (0, {n}) disagree'
        w.update(da)
        w.update(db)
    return w


def run(words, dt, phases):
    """Both lanes' words of CALLS calls from phase 0, (lane x, lane y); each call's input phases
    into `phases` (oscillator a of lanes x, y, oscillator b of lanes x, y, Q32 cycles)."""
    p = lambda i, d: words.get(i, d)  # noqa: E731
    groups = (tuple(p(i, ZERO) for i in (-16, -15, -14, -13)), tuple(p(i, ZERO) for i in (-12, -11, -10, -9)))
    lanes = [m.Lane(pitch=m.f2u(2.0 * dt), phase1=0, phase2=0, shape_a=ZERO, shape_b=ZERO,
                    ratio1=p(-32 + lane, ONE), ratio2=p(-30 + lane, ONE), weights=(), out_gain=p(16 + lane, ZERO),
                    groups=groups)
             for lane in (0, 1)]
    tab = s2.load_tables()
    out = ([], [])
    for _ in range(CALLS):
        phases += [lanes[0].phase1, lanes[1].phase1, lanes[0].phase2, lanes[1].phase2]
        res, ph, states = wave.stage_wave(lanes, tab)
        for lane in (0, 1):
            out[lane].extend(w & 0xFFFFFFFF for w in res[lane])
        for ln, (a, b), s in zip(lanes, ph, states, strict=True):
            ln.phase1, ln.phase2, ln.lat = a, b, tuple(s)
    return out


def arr(name, v, fmt='0x%08x'):
    body = ',\n    '.join(', '.join(fmt % x for x in v[i:i + 8]) for i in range(0, len(v), 8))
    return f'inline constexpr std::uint32_t {name}[{len(v)}] = {{\n    {body}}};\n'


def main():
    tables = [[level_words(n).get(i, ONE if i < -28 else ZERO) for i in WORDS] for n in LEVELS]
    golden, goldenY, phases = [], [], []
    for n in LEVELS + ('stress',):
        w = level_words(n) if n != 'stress' else {k: m.f2u(v) for k, v in STRESS.items()}
        for dt in DTS:
            x, y = run(w, float(m.ld(m.f2u(dt))), phases)
            golden += x
            goldenY += y
    (ROOT / 'source' / 'synth' / 'wave_unison_tables.h').write_text(
        '#pragma once\n'
        '// GENERATED by tools/ndm1_synth_wave_unison_py.py from nd-matrix-1\n'
        '// docs/research/data/synth-p-words.csv; do not edit. PolyForm Noncommercial 1.0.0.\n'
        '//\n'
        '// kWaveUnisonBits[level]: the P words the WAVE stage (type 54) reads at UNISON level 0..3,\n'
        '// (a, b) = (level, level) (ASSUMED), in kOscUnisonBits\'s layout: P[-32], P[-31], P[-30],\n'
        '// P[-29] (ratios: osc a x, y; osc b x, y), P[-16], P[-13], P[-12], P[-9] (weights: osc a x,\n'
        '// osc a y, osc b x, osc b y at lane x), P[16] (gain), then lane y\'s P[-15], P[-14], P[-11],\n'
        '// P[-10] (osc a y, osc a x, osc b y, osc b x at lane y), P[17] (gain). VERIFIED words.\n'
        '#include <cstdint>\n\nnamespace nordvst::synth::osc_unison_words {\n\n'
        f'inline constexpr std::uint32_t kWaveUnisonBits[4][{len(WORDS)}] = {{\n'
        + ''.join('    {' + ', '.join('0x%08x' % x for x in t) + '},\n' for t in tables)
        + '};\n\n}  // namespace nordvst::synth::osc_unison_words\n', encoding='utf-8', newline='\n')
    dts = [m.f2u(float(m.ld(m.f2u(d)))) for d in DTS]
    (ROOT / 'tests' / 'golden' / 'synth_wave_unison_py.h').write_text(
        '// GENERATED by tools/ndm1_synth_wave_unison_py.py from nd-matrix-1\'s Python model of the WAVE\n'
        '// stage (synth_stage_wave.py) on the boot table, fed the type-54 P words; do not edit.\n'
        '// PolyForm Noncommercial 1.0.0. kOut: levels 0..3 then the stress words (kStress), dt (kDt),\n'
        '// kCalls calls of 4 lane x words (kOut) and 4 lane y words (kOutY, ticket 17), from phase 0;\n'
        '// kPhase the input phases of each call (osc a x, y, osc b x, y; Q32). The model includes\n'
        '// P[16] (P[17] on lane y); the port applies it in the level table.\n'
        '#pragma once\n#include <cstdint>\n\nnamespace nordvst::golden::synth_wave_unison {\n\n'
        f'inline constexpr int kCalls = {CALLS};\n'
        + arr('kStress', [m.f2u(STRESS[i]) for i in WORDS]) + arr('kDt', dts) + arr('kOut', golden)
        + arr('kOutY', goldenY) + arr('kPhase', phases)
        + '\n}  // namespace nordvst::golden::synth_wave_unison\n', encoding='utf-8', newline='\n')
    print('rows', len(golden) // 4)


main()
