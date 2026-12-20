"""SUPER Organ, Saw Bright, Square Bright on their WAVE tables (analog-port ticket 15).

SUPER 2, 3 and 4 (firmware types 24, 25, 26) run one stage, 0x124985, on one set of P words and
differ by the WAVE-registry table the ARM sends with each: 8 (FullOrganPlus), 24 (SawBright), 25
(SqrBright) (the ticket's code-only run, scratchpad t15b). Writes tests/golden/synth_super24_bank_py.h:
nd-matrix-1's firmware-exact Python model of the stage (synth_stage_super2.stage_super24, 320 of 320
oracle words on the boot table) fed
- the table rebuilt from the user's bank0_CODE image by nd-matrix-1's synth_wave_registry.build_l2
  (rows and int16 samples, packed low half first), with the boot slot's FIR and biquads;
- each type's words at UNISON levels 0..3 from docs/research/data/synth-p-words.csv (level n is
  (a, b) = (n, n), ASSUMED, ticket 12's), the a = b = 0 words with both deltas applied;
- the int16 samples sign-extended, the port's reading (ASSUMED, as SUPER 2..4 and WAVE);
from the staggered start (unison.h kStartPhases as float32 words, both lanes), its biquad states
carried from call to call; both lanes' output words (lane y's since ticket 17). The oracle checked the stage on the boot table
only: on the rebuilt tables the model is ASSUMED to be the firmware.

Run (py -3.13 -I -B) against a COPY of nd-matrix-1's tools, with docs/research/data beside it:
    ndm1_synth_super24_bank_py.py <copy>/tools <bank0_CODE.bin>
"""
import csv
import functools
import struct
import sys
from pathlib import Path

sys.path.insert(0, sys.argv[1])
import synth_stage_super2 as s2  # noqa: E402
import synth_wave_model as m  # noqa: E402
import synth_wave_registry as reg  # noqa: E402

ROOT = Path(__file__).resolve().parent.parent
DATA = Path(sys.argv[1]).parent / 'docs' / 'research' / 'data'
TYPES = ((24, 8), (25, 24), (26, 25))   # (strip type, WAVE table id): SUPER 2, 3, 4
LEVELS = (0, 1, 2, 3)
DTS = (0.001953125, 0.009765625, 0.0625, 0.150390625)   # low, mid, high, inside the fade
SPREADS = (0.2, 0.7)
CALLS = 32
# unison.h kStartPhases: lane x voices 0..3 from 0, lane y from 8 (emitted as kStart, which the
# test holds to unison.h's)
START = (0.59, 0.29, 0.30, 0.10, 0.75, 0.01, 0.78, 0.75, 0.01, 0.88, 0.10, 0.15, 0.71, 0.65, 0.51, 0.74)

s2.fir_lane = functools.partial(s2.fir_lane, signed=True)
ROWS = list(csv.DictReader((DATA / 'synth-p-words.csv').open(encoding='utf-8')))
ONE, ZERO = m.f2u(1.0), m.f2u(0.0)
BOOT = s2.load_tables()   # the boot slot's FIR and biquads, every table's


def f32(x):
    return struct.unpack('<f', struct.pack('<f', x))[0]


def level_words(ty, n):
    def rows(a, b):
        return {int(r['p_index']): int(r['word'], 16) for r in ROWS
                if int(r['type']) == ty and r['a'] == str(a) and r['b'] == str(b)}
    w = rows(0, 0)
    if n:
        da, db = rows(n, 0), rows(0, n)
        assert all(da[i] == db[i] for i in da.keys() & db.keys()), f'deltas ({n}, 0) and (0, {n}) disagree'
        w.update(da)
        w.update(db)
    return w


def table(code, entries, tid):
    rows, samples = reg.build_l2(code, entries[tid])
    samples = samples + [0] * (len(samples) % 2)
    wave = [samples[i] | samples[i + 1] << 16 for i in range(0, len(samples), 2)]
    return s2.Tables(rows, BOOT.fir, BOOT.lattice, wave)


def run(words, tab, dt, spread):
    p = lambda i: words.get(i, ZERO)  # noqa: E731
    groups = tuple(tuple(p(-16 + 4 * j + k) for k in range(4)) for j in range(s2.VOICES))
    lanes = [m.Lane(pitch=m.f2u(2.0 * dt), phase1=0, phase2=0, shape_a=ZERO, shape_b=ZERO, ratio1=ONE,
                    ratio2=ONE, weights=(), out_gain=p(16 + lane),
                    ratios=tuple(p(-32 + 2 * j + lane) for j in range(s2.VOICES)),
                    phases=tuple(int(f32(START[8 * lane + j]) * 2**32) & 0xFFFFFFFF for j in range(s2.VOICES)),
                    groups=groups, spread=m.f2u(spread))
             for lane in (0, 1)]
    out = ([], [])   # lane x, lane y
    for _ in range(CALLS):
        res, ph, states = s2.stage_super24(lanes, tab)
        for lane in (0, 1):
            out[lane].extend(w & 0xFFFFFFFF for w in res[lane])
        for ln, phs, s in zip(lanes, ph, states, strict=True):
            ln.phases, ln.lat = tuple(phs), tuple(s)
    return out


def arr(name, v):
    body = ',\n    '.join(', '.join('0x%08x' % x for x in v[i:i + 8]) for i in range(0, len(v), 8))
    return f'inline constexpr std::uint32_t {name}[{len(v)}] = {{\n    {body}}};\n'


def main():
    code = Path(sys.argv[2]).read_bytes()
    entries = reg.parse(code)
    golden, goldenY = [], []
    for ty, tid in TYPES:
        tab = table(code, entries, tid)
        for n in LEVELS:
            w = level_words(ty, n)
            for dt in DTS:
                for spread in SPREADS:
                    x, y = run(w, tab, float(m.ld(m.f2u(dt))), float(m.ld(m.f2u(spread))))
                    golden += x
                    goldenY += y
    (ROOT / 'tests' / 'golden' / 'synth_super24_bank_py.h').write_text(
        '// GENERATED by tools/ndm1_synth_super24_bank_py.py from nd-matrix-1\'s Python model of stage\n'
        '// 0x124985 (synth_stage_super2.py) on the WAVE tables 8, 24, 25 rebuilt from the bank0_CODE\n'
        '// image, fed the type 24..26 P words at UNISON 0..3; do not edit. PolyForm Noncommercial 1.0.0.\n'
        '// kOut: per type, level, dt (kDt), spread (kSpread), kCalls calls of 4 lane x words from the\n'
        '// staggered start; kOutY lane y\'s (ticket 17). ASSUMED beyond the boot table (the oracle\n'
        '// checked the stage there only).\n'
        '#pragma once\n#include <cstdint>\n\nnamespace nordvst::golden::synth_super24_bank {\n\n'
        f'inline constexpr int kCalls = {CALLS};\n'
        + 'inline constexpr int kTables[3] = {%s};\n' % ', '.join(str(t) for _, t in TYPES)
        + arr('kStart', [m.f2u(f32(x)) for x in START])
        + arr('kDt', [m.f2u(float(m.ld(m.f2u(d)))) for d in DTS])
        + arr('kSpread', [m.f2u(float(m.ld(m.f2u(s)))) for s in SPREADS]) + arr('kOut', golden) + arr('kOutY', goldenY)
        + '\n}  // namespace nordvst::golden::synth_super24_bank\n', encoding='utf-8', newline='\n')
    print('rows', len(golden) // 4)


main()
