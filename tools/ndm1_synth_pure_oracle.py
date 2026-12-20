"""Oracle goldens of the PURE and noise stages on the UNISON level words (analog-port ticket 16), from
nd-matrix-1's SHARC runner.

Runs the firmware itself in nd-matrix-1's oracle (crates/nord-sharc's sharc-org, built anywhere:
nd-matrix-1 is only read) through nd-matrix-1's tools/synth_wave_oracle.py run_pass, one pass a
trial, and writes tests/golden/synth_pure_oracle.h:

- PURE 0..5, ORG core 2's stages sine 0x120CD0, triangle 0x121183, saw 0x1215FB and pulse
  0x121B99 (types 3, 4, 5 on their own pulse word, DM(0xC15AE) = P[-236]): at UNISON levels 0..3
  (level n: the a = b = 0 words of synth-p-words.csv with the rows (n, 0) and (0, n) applied, as
  tools/ndm1_synth_osc_unison_py.py builds them), TRIALS trials each: random phases of both
  oscillators of both lanes (all 0 in the first two trials, a voice start) and a random note
  (the pitch word the firmware forms from DM(0xC2716), recorded). Both lanes' four output words
  and the four phases after the pass.
- the noise stages PURE 6 0x121FD8, MISC 0 0x122030 and MISC 1 0x122151 at the same levels:
  random generator words of lanes x and y (DM(0xB2EF9), DM(0xB2EFA)), random pink rows, counter,
  low-pass word and output high pass as nd-matrix-1's driver draws them. Both lanes' four output
  words and the two generator words after the pass (4 steps of the LCG for PURE 6 and MISC 1, 8
  for MISC 0).

Before writing, nd-matrix-1's 40-bit Python models (synth_wave_model stage_sine, stage_triangle,
stage_saw, stage_pulse; synth_stage_noise, synth_stage_misc) must give every oracle word, and fail
with the lanes' words swapped (PURE: each lane's weights and oscillator-1 ratio; noise: the two
generator words): the run exits 1 otherwise. The goldens are the oracle's words.

    py -3.13 -I tools/ndm1_synth_pure_oracle.py <copy>/tools SHARC_ORG ORG_CORE2_SRAM [--trials N]

Run against a COPY of nd-matrix-1's tools (they import each other, and a run in the checkout would
leave __pycache__ in it); its docs/research/data/synth-p-words.csv beside it. The SRAM image comes
from nd-matrix-1's `tools/ns4_dsp_ldr.py IMG --sram DIR` on image 2 (ORG) that
`tools/ns4_dsp_images.py` cuts from content/firmware/ns4_bank0_CODE.bin. Nothing of the firmware is
written out but the words named above.
"""

from __future__ import annotations

import argparse
import csv
import random
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
GOLDEN = ROOT / 'tests' / 'golden' / 'synth_pure_oracle.h'

# The P words of a level in the order of osc_unison_tables.h (tools/ndm1_synth_osc_unison_py.py WORDS)
WORDS = (-32, -31, -30, -29, -16, -13, -12, -9, 16, -15, -14, -11, -10, 17)
PURE_TYPES = (0, 1, 2, 3, 4, 5)
NOISE_TYPES = (46, 47, 48)   # PURE 6, MISC 0, MISC 1
LEVELS = (0, 1, 2, 3)
ROWS = 10                    # MISC 0's pink rows


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('tools', type=Path)
    ap.add_argument('sharc_org')
    ap.add_argument('org_core2_sram')
    ap.add_argument('--trials', type=int, default=12)
    ns = ap.parse_args()
    sys.path.insert(0, str(ns.tools))
    import synth_stage_misc as misc  # noqa: E402
    import synth_stage_noise as noise  # noqa: E402
    import synth_wave_model as m  # noqa: E402
    import synth_wave_oracle as o  # noqa: E402

    rows = list(csv.DictReader((ns.tools.parent / 'docs' / 'research' / 'data' / 'synth-p-words.csv')
                               .open(encoding='utf-8')))
    one, zero = m.f2u(1.0), m.f2u(0.0)

    def level_words(ty: int, n: int) -> dict[int, int]:
        def of(a: int, b: int) -> dict[int, int]:
            return {int(r['p_index']): int(r['word'], 16) for r in rows
                    if int(r['type']) == ty and r['a'] == str(a) and r['b'] == str(b)}
        w = of(0, 0)
        if n:
            w.update(of(n, 0))
            w.update(of(0, n))
        return w

    def table_row(w: dict[int, int]) -> list[int]:
        return [w.get(i, one if i < -28 else zero) for i in WORDS]

    def lanes_for(w: dict[int, int], rng: random.Random, zero_phase: bool, semis: float):
        p = lambda i, d: w.get(i, d)  # noqa: E731
        return [m.Lane(pitch=0,
                       phase1=0 if zero_phase else rng.getrandbits(32),
                       phase2=0 if zero_phase else rng.getrandbits(32),
                       shape_a=0, shape_b=0,
                       ratio1=p(-32 + lane, one), ratio2=p(-30 + lane, one),
                       weights=(p(-14 + lane, zero), p(-16 + lane, zero), p(-12 + lane, zero), p(-10 + lane, zero)),
                       out_gain=p(16 + lane, zero),
                       pulse=p(-236, 0),
                       pitch_src=int(semis * 0x01000000) & 0xFFFFFFFF)
                for lane in (0, 1)]

    def outputs(got: dict[int, int]) -> list[int]:
        return [got[o.RECORD - 13 + 2 * k + i] for i in (0, 1) for k in range(4)]

    def model_words(want) -> list[int]:
        return [want[i][k] & 0xFFFFFFFF for i in (0, 1) for k in range(4)]

    ok = True
    # ---- PURE 0..5
    pure_models = {0: (o.STAGE_SINE, m.stage_sine), 1: (o.STAGE_TRIANGLE, m.stage_triangle),
                   2: (o.STAGE_SAW, m.stage_saw), 3: (o.STAGE_PULSE, m.stage_pulse),
                   4: (o.STAGE_PULSE, m.stage_pulse), 5: (o.STAGE_PULSE, m.stage_pulse)}
    pure_words, pure_pulse, pitch, phase, phase_after, pure_out = [], [], [], [], [], []
    good = bad = total = ph_good = ph_total = 0
    for ty in PURE_TYPES:
        stage, model = pure_models[ty]
        pure_pulse.append(level_words(ty, 0).get(-236, 0))
        for lvl in LEVELS:
            w = level_words(ty, lvl)
            pure_words.append(table_row(w))
            for t in range(ns.trials):
                rng = random.Random(1000 * ty + 100 * lvl + t)
                semis = rng.uniform(-24.0, 36.0)
                lanes = lanes_for(w, rng, t < 2, semis)
                got = o.run_pass(ns.sharc_org, ns.org_core2_sram, lanes, stage)
                for i, ln in enumerate(lanes):
                    ln.pitch = got[o.RECORD - 29 + i]
                if lanes[0].pitch != lanes[1].pitch:
                    print(f'type {ty} level {lvl} trial {t}: the lanes\' pitch words differ', file=sys.stderr)
                    ok = False
                words = outputs(got)
                want, ph1, ph2 = model(lanes)
                good += sum(a == b for a, b in zip(model_words(want), words, strict=True))
                after = [got[o.RECORD - 21], got[o.RECORD - 20], got[o.RECORD - 19], got[o.RECORD - 18]]
                ph_good += sum(a == (b & 0xFFFFFFFF) for a, b in zip(after, ph1 + ph2, strict=True))
                ph_total += 4
                swapped = [m.Lane(**vars(ln)) for ln in lanes]
                swapped[0].weights, swapped[1].weights = lanes[1].weights, lanes[0].weights
                swapped[0].ratio1, swapped[1].ratio1 = lanes[1].ratio1, lanes[0].ratio1
                bad += sum(a == b for a, b in zip(model_words(model(swapped)[0]), words, strict=True))
                total += 8
                pitch.append(lanes[0].pitch)
                phase += [lanes[0].phase1, lanes[1].phase1, lanes[0].phase2, lanes[1].phase2]
                phase_after += after
                pure_out += words
        print(f'PURE {ty} done', file=sys.stderr)
    print(f'PURE: the model {good} of {total} output words, {ph_good} of {ph_total} phases; '
          f'the lanes\' words swapped {bad} of {total}')
    ok = ok and good == total and ph_good == ph_total and bad < total

    # ---- PURE 6, MISC 0, MISC 1
    noise_models = {46: (o.STAGE_NOISE, noise.stage_noise, 4), 47: (o.STAGE_MISC0, misc.stage_misc0, 8),
                    48: (o.STAGE_MISC1, misc.stage_misc1, 4)}
    noise_words, state, state_after, pink, counter, lp, hp, noise_out = [], [], [], [], [], [], [], []
    good = bad = total = st_good = st_total = 0
    for ty in NOISE_TYPES:
        stage, model, steps = noise_models[ty]
        for lvl in LEVELS:
            w = level_words(ty, lvl)
            noise_words.append(table_row(w))
            for t in range(ns.trials):
                seed = 7000 + 1000 * (ty - 46) + 100 * lvl + t
                rng = random.Random(seed)
                lanes = lanes_for(w, rng, False, 0.0)
                for ln in lanes:
                    ln.pitch_src = None
                    ln.state = rng.getrandbits(32)
                o.random_hp(rng, lanes, stage)
                o.random_misc(seed, lanes, stage)
                got = o.run_pass(ns.sharc_org, ns.org_core2_sram, lanes, stage)
                for i, ln in enumerate(lanes):
                    ln.pitch = got[o.RECORD - 29 + i]
                words = outputs(got)
                good += sum(a == b for a, b in zip(model_words(model(lanes)[0]), words, strict=True))
                after = [got[o.NOISE_STATE], got[o.NOISE_STATE + 1]]
                for i in (0, 1):
                    s = lanes[i].state
                    for _ in range(steps):
                        s = (s * noise.MULT + noise.INC) & 0xFFFFFFFF
                    st_good += s == after[i]
                    st_total += 1
                swapped = [m.Lane(**vars(ln)) for ln in lanes]
                swapped[0].state, swapped[1].state = lanes[1].state, lanes[0].state
                bad += sum(a == b for a, b in zip(model_words(model(swapped)[0]), words, strict=True))
                total += 8
                state += [lanes[0].state, lanes[1].state]
                state_after += after
                pink += [ln.rows[j] if ln.rows else 0 for ln in lanes for j in range(ROWS)]
                counter += [ln.counter for ln in lanes]
                lp += [ln.lp for ln in lanes]
                hp += [x for ln in lanes for x in (ln.hp[:2] if ln.hp else (0, 0))]
                noise_out += words
        print(f'noise type {ty} done', file=sys.stderr)
    print(f'noise: the model {good} of {total} output words, generator words {st_good} of {st_total}; '
          f'the lanes\' generator words swapped {bad} of {total}')
    ok = ok and good == total and st_good == st_total and bad < total
    if not ok:
        print('FAIL: the models do not hold to the oracle; nothing written', file=sys.stderr)
        return 1

    def arr(name: str, v: list[int]) -> str:
        body = ',\n    '.join(', '.join('0x%08x' % x for x in v[i:i + 8]) for i in range(0, len(v), 8))
        return f'inline constexpr std::uint32_t {name}[{len(v)}] = {{\n    {body}}};\n'

    GOLDEN.write_text(
        '// GENERATED by tools/ndm1_synth_pure_oracle.py from the Stage 4 firmware run in nd-matrix-1\'s\n'
        '// sharc-org (ORG core 2, OS 1.66); do not edit. PolyForm Noncommercial 1.0.0.\n'
        '//\n'
        '// PURE 0..5 (types kPureTypes) x UNISON levels 0..3 x kTrials trials, type outer: kPureWords the\n'
        '// level\'s P words (osc_unison_tables.h\'s order), kPurePulse each type\'s pulse word P[-236];\n'
        '// per trial the pitch word (both lanes\'), the phases in (osc 1 x, y, osc 2 x, y; Q32), the\n'
        '// phases after and the output words (lane x\'s 4, then lane y\'s 4). The first two trials of\n'
        '// each level start at phase 0.\n'
        '// PURE 6, MISC 0, MISC 1 (kNoiseTypes) x levels x trials: kNoiseWords, then per trial the\n'
        '// generator words in and after (x, y), MISC 0\'s pink rows (lane x\'s 10, lane y\'s 10) and\n'
        '// counters (x, y), MISC 1\'s low-pass words (x, y), MISC 0\'s output high pass states\n'
        '// (x1, y1 of lane x, then of lane y; coefficient the idle 0x3F7F9DB2), the output words.\n'
        '// VERIFIED: nd-matrix-1\'s 40-bit models give every word (the tool\'s check).\n'
        '#pragma once\n#include <cstdint>\n\nnamespace nordvst::golden::synth_pure_oracle {\n\n'
        f'inline constexpr int kTrials = {ns.trials};\n'
        f'inline constexpr int kPureTypes = {len(PURE_TYPES)};\n'
        f'inline constexpr int kNoiseTypes = {len(NOISE_TYPES)};\n'
        f'inline constexpr int kLevels = {len(LEVELS)};\n'
        f'inline constexpr int kWordCount = {len(WORDS)};\n'
        + arr('kPureWords', [x for r in pure_words for x in r]) + arr('kPurePulse', pure_pulse)
        + arr('kPurePitch', pitch) + arr('kPurePhase', phase) + arr('kPurePhaseAfter', phase_after)
        + arr('kPureOut', pure_out)
        + arr('kNoiseWords', [x for r in noise_words for x in r]) + arr('kNoiseState', state)
        + arr('kNoiseStateAfter', state_after) + arr('kNoisePink', pink) + arr('kNoiseCounter', counter)
        + arr('kNoiseLp', lp) + arr('kNoiseHp', hp) + arr('kNoiseOut', noise_out)
        + '\n}  // namespace nordvst::golden::synth_pure_oracle\n', encoding='utf-8', newline='\n')
    print(f'wrote {GOLDEN.relative_to(ROOT)}')
    return 0


if __name__ == '__main__':
    sys.exit(main())
