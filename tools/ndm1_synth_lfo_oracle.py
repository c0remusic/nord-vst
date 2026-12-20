"""Oracle goldens of the Stage 4 synth LFO (analog-port ticket 13), from nd-matrix-1's SHARC runners.

Runs the firmware itself, in nd-matrix-1's oracle (crates/nord-sharc, built anywhere: nd-matrix-1
is only read), and writes tests/golden/synth_lfo_oracle.h:

- the shaper block of the synth cores (ORG core 2, pass code 0x127305): the six records at
  0xC13A6 + 0x28 k, each its wave routine (0x12538C TRIANGLE, 0x12539E SAW, 0x1253A7 INV SAW,
  0x1253AE SQUARE, 0x1253BA S/H) on the phase DM(0xB00C8 + k) and the S/H word DM(0xB00CE + k),
  plus the bias record[3], the one-pole smoother record[4] on its state record[5], and the outputs
  at 0xC1E34 + 10 k (float y, FIX(y BY 29)). One pass a case, six cases a run (sharc-org);
- the phase step of PNO core 1 (0x121211): every pass DM(0xB00FE + k) += DM(0xB00F8 + k), and
  the S/H LCG DM(0xB0110 + k) stepped when the phase wraps (sharc-pass), recorded pass by pass;
- the same under MST CLK: the slot's pointer DM(0xB00F2 + k) on another word and its multiplier
  DM(0xB010A + k), as the ARM writes them (tools/ndm1_clock_sync_oracle.py). Slot 0's own phase
  stands in for the clock's word, which no DSP code here moves; recorded, the phase read + 2^31
  (DM(0xB0104 + k)) and the S/H word.

    py -3.13 -I tools/ndm1_synth_lfo_oracle.py SHARC_ORG SHARC_PASS ORG_CORE2_SRAM PNO_CORE1_SRAM

The SRAM images come from nd-matrix-1's `tools/ns4_dsp_ldr.py IMG --sram DIR` on the images
`tools/ns4_dsp_images.py` cuts from content/firmware/ns4_bank0_CODE.bin (ORG = image 2, PNO =
image 1). Nothing of the firmware is written out: only the words the routines compute.
"""

from __future__ import annotations

import argparse
import re
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / 'tests' / 'golden' / 'synth_lfo_oracle.h'

STAGES = [0x12538C, 0x12539E, 0x1253A7, 0x1253AE, 0x1253BA]   # the panel's waves 0..4
RECORD, STRIDE, OUTS, PHASES = 0xC13A6, 0x28, 0xC1E34, 0xB00C8
SMOOTH = 0x3F7DA3C2   # record[4] in the image


def f32(x: float) -> int:
    return struct.unpack('<I', struct.pack('<f', x))[0]


def spread(x: int) -> int:
    return (x * 1103515245 + 12345) & 0xFFFFFFFF   # only to spread the grid, not the firmware's


def phase_grid() -> list[int]:
    edges = [0, 1, 2, 0x1FFFFFFF, 0x20000000, 0x3FFFFFFF, 0x40000000, 0x40000001, 0x5FFFFFFF,
             0x7FFFFF7F, 0x7FFFFF80, 0x7FFFFFC0, 0x7FFFFFFF, 0x80000000, 0x80000001, 0x800000FF,
             0xBFFFFFFF, 0xC0000000, 0xC0000001, 0xFFFFFF80, 0xFFFFFFC0, 0xFFFFFFFF]
    x, rest = 0x2545F491, []
    while len(rest) < 26:
        x = spread(x)
        rest.append(x)
    return edges + rest


def run_org(exe: str, sram: str, cases: list[dict], passes: int = 1) -> list[tuple[int, int, int]]:
    """Each case: stage, phase, sh, bias, c, state. Returns (state, float out, fixed out) a case."""
    out = []
    for at in range(0, len(cases), 6):
        group = cases[at:at + 6]
        args = [exe, sram, '--dev', '0x282c0380=1', '--dev', '0x3108d008=5', '--passes', str(passes)]
        for k, c in enumerate(group):
            r = RECORD + STRIDE * k
            for addr, v in ((r, c['stage']), (r + 3, c['bias']), (r + 4, c['c']), (r + 5, c['state']),
                            (PHASES + k, c['phase']), (PHASES + 6 + k, c['sh'])):
                args += ['--poke', f'0:{addr:#x}={v:#x}']
            args += ['--dump', f'{r:#x}:6', '--dump', f'{OUTS + 10 * k:#x}:4']
        text = subprocess.run(args, capture_output=True, text=True, check=True).stdout
        if 'skipped ops 0' not in text:
            sys.exit('sharc-org skipped operations: not a strict run\n' + text)
        dumps = {int(a, 16): [int(w, 16) for w in ws.split()]
                 for a, ws in re.findall(r'DM\((0x[0-9a-f]+)\.\.\): ([0-9a-f ]+)', text)}
        for k, c in enumerate(group):
            rec, o = dumps[RECORD + STRIDE * k], dumps[OUTS + 10 * k]
            if rec[0] != c['stage'] or o[0] != o[1] or o[2] != o[3] or rec[5] != o[0]:
                sys.exit(f'record {k} not run as poked: {rec} {o}')
            out.append((rec[5], o[0], o[2]))
    return out


def shaper_cases() -> list[dict]:
    cases = []
    base = dict(sh=0, bias=0, c=0, state=0)
    for stage in STAGES[:4]:
        for p in phase_grid():
            cases.append(dict(base, stage=stage, phase=p))
    for s in phase_grid():   # S/H reads its word, not the phase
        cases.append(dict(base, stage=STAGES[4], phase=0, sh=s))
    # the bias: 1.0 (OFF, OSC CTRL, FILTER) and 0.25 (a value no destination writes)
    for stage in STAGES:
        for p in (0, 0x40000000, 0x9ABCDEF1):
            for bias in (1.0, 0.25):
                cases.append(dict(base, stage=stage, phase=p, sh=p, bias=f32(bias)))
    # the smoother: the image's c on a held state, and c = 0.5
    x = 0x13579BDF
    for i in range(24):
        x = spread(x)
        state = f32((x / 2**32) * 4.0 - 2.0)
        cases.append(dict(base, stage=STAGES[i % 5], phase=spread(x), sh=spread(x), bias=f32(1.0 if i % 2 else 0.0),
                          c=SMOOTH if i % 3 else f32(0.5), state=state))
    return cases


CHAINED_PASSES = 3
PNO_PASSES = 600
PNO_RATES = [0x062C2E00, 0x0C5800, 0x02000000, 0x7FFFFFFF, 0x80000000, 0x00001600]
PNO_PHASES = [0x7FFF0000, 0, 0xFFFFFF00, 0x40000000, 0x80000000, 0x12345678]
PNO_SEEDS = [0x1267, 0x9652D2F3, 0xA2065728, 0xADB9DB5D, 0, 0xFFFFFFFF]


def run_pno(exe: str, sram: str) -> list[list[int]]:
    """Every pass: the six phases DM(0xB00FE..) and the six LCG words DM(0xB0110..)."""
    with tempfile.TemporaryDirectory() as tmp:
        ph, sh = Path(tmp) / 'ph.bin', Path(tmp) / 'sh.bin'
        args = [exe, sram, '--passes', str(PNO_PASSES),
                '--rec', f'0xb00fe:6:{ph}', '--rec', f'0xb0110:6:{sh}']
        for k in range(6):
            for addr, v in ((0xB00F8 + k, PNO_RATES[k]), (0xB00FE + k, PNO_PHASES[k]),
                            (0xB0104 + k, PNO_PHASES[k] ^ 0x80000000), (0xB010A + k, 1),
                            (0xB0110 + k, PNO_SEEDS[k]), (0xB00F2 + k, 0xB00FE + k)):
                args += ['--poke', f'0:{addr:#x}={v:#x}']
        text = subprocess.run(args, capture_output=True, text=True, check=True).stdout
        if len(re.findall(r'^pass \d+: .*, ok$', text, re.M)) != PNO_PASSES:
            sys.exit('sharc-pass: a pass did not end in the poll loop\n' + text[-2000:])
        a, b = ph.read_bytes(), sh.read_bytes()
    n = PNO_PASSES * 6
    return [list(struct.unpack(f'<{n}I', a)), list(struct.unpack(f'<{n}I', b))]


CLOCK_STEP = 0x00912345
CLOCK_TIMES = [1, 2, 3, 24, 192, 512]


def run_pno_clock(exe: str, sram: str) -> list[list[int]]:
    with tempfile.TemporaryDirectory() as tmp:
        last, sh = Path(tmp) / 'last.bin', Path(tmp) / 'sh.bin'
        args = [exe, sram, '--passes', str(PNO_PASSES),
                '--rec', f'0xb0104:6:{last}', '--rec', f'0xb0110:6:{sh}']
        for k in range(6):
            for addr, v in ((0xB00F8 + k, CLOCK_STEP), (0xB00FE + k, 0), (0xB0104 + k, 0x80000000),
                            (0xB010A + k, CLOCK_TIMES[k]), (0xB0110 + k, PNO_SEEDS[k]), (0xB00F2 + k, 0xB00FE)):
                args += ['--poke', f'0:{addr:#x}={v:#x}']
        text = subprocess.run(args, capture_output=True, text=True, check=True).stdout
        if len(re.findall(r'^pass \d+: .*, ok$', text, re.M)) != PNO_PASSES:
            sys.exit('sharc-pass: a pass did not end in the poll loop\n' + text[-2000:])
        a, b = last.read_bytes(), sh.read_bytes()
    n = PNO_PASSES * 6
    return [list(struct.unpack(f'<{n}I', a)), list(struct.unpack(f'<{n}I', b))]


def image_word(sram: str, addr: int) -> int:
    """DM word `addr` of a flat core SRAM image (a word address times 4)."""
    return struct.unpack_from('<I', Path(sram).read_bytes(), addr * 4)[0]


def chained_cases() -> list[dict]:
    """CHAINED_PASSES passes on the same inputs: each smooths from the state the last one stored."""
    cases, x = [], 0x6C078965
    for i in range(12):
        x = spread(x)
        cases.append(dict(stage=STAGES[i % 5], phase=x, sh=spread(x), bias=f32(1.0 if i % 2 else 0.0),
                          c=SMOOTH if i % 3 else f32(0.75), state=f32(((x >> 8) / 2**24) * 2.0 - 1.0)))
    return cases


def words(name: str, ws: list[int]) -> str:
    rows = [', '.join(f'{w:#010x}' for w in ws[i:i + 8]) for i in range(0, len(ws), 8)]
    return f'inline constexpr std::uint32_t {name}[{len(ws)}] = {{\n    ' + ',\n    '.join(rows) + '};\n'


def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('sharc_org')
    ap.add_argument('sharc_pass')
    ap.add_argument('org_core2_sram')
    ap.add_argument('pno_core1_sram')
    a = ap.parse_args()
    cases = shaper_cases()
    got = run_org(a.sharc_org, a.org_core2_sram, cases)
    fields = ('stage', 'phase', 'sh', 'bias', 'c', 'state')
    case_words = [c[k] for c in cases for k in fields]
    out_words = [w for g in got for w in g]
    chained = chained_cases()
    chained_out = [w for g in run_org(a.sharc_org, a.org_core2_sram, chained, CHAINED_PASSES) for w in g]
    phases, shs = run_pno(a.sharc_pass, a.pno_core1_sram)
    clocked, clocked_sh = run_pno_clock(a.sharc_pass, a.pno_core1_sram)
    smoothing = image_word(a.org_core2_sram, RECORD + 4)
    seed = image_word(a.pno_core1_sram, 0xB0110)
    text = (
        '// GENERATED by tools/ndm1_synth_lfo_oracle.py from the Stage 4 firmware run in nd-matrix-1\'s\n'
        '// SHARC oracle (sharc-org, sharc-pass); do not edit.\n'
        '// kCases: stage, phase, sh, bias, c, state a case; kOut: record[5], float y, FIX(y BY 29) a\n'
        '// case, after one pass of ORG core 2. kPno*: PNO core 1 from rate kPnoRate, phase kPnoPhase,\n'
        '// the LCG word kPnoSeed, multiplier 1; kPnoPhaseOut / kPnoShOut every pass, six slots a pass.\n'
        '// kChained*: kChainedPasses passes on the same inputs, the state carried. kImage*: the\n'
        '// images\' record[4] of record 0 and DM(0xB0110), read from the SRAM files. kClock*: the slots on\n'
        '// one word that steps by kClockStep from 0 each pass, times kClockTimes: the phase read + 2^31, the\n'
        '// S/H word from kPnoSeed.\n'
        '#pragma once\n#include <cstdint>\n\nnamespace nordvst::golden::synth_lfo {\n\n'
        f'inline constexpr int kCaseCount = {len(cases)};\n'
        + words('kCases', case_words) + words('kOut', out_words)
        + f'inline constexpr int kChainedCount = {len(chained)};\n'
        + f'inline constexpr int kChainedPasses = {CHAINED_PASSES};\n'
        + words('kChained', [c[k] for c in chained for k in fields]) + words('kChainedOut', chained_out)
        + f'inline constexpr std::uint32_t kImageSmoothing = {smoothing:#010x};\n'
        + f'inline constexpr std::uint32_t kImageSeed = {seed:#010x};\n'
        + f'inline constexpr int kPnoPasses = {PNO_PASSES};\n'
        + words('kPnoRate', PNO_RATES) + words('kPnoPhase', PNO_PHASES) + words('kPnoSeed', PNO_SEEDS)
        + words('kPnoPhaseOut', phases) + words('kPnoShOut', shs)
        + f'inline constexpr std::uint32_t kClockStep = {CLOCK_STEP:#010x};\n'
        + words('kClockTimes', CLOCK_TIMES) + words('kClockLastOut', clocked) + words('kClockShOut', clocked_sh)
        + '\n}  // namespace nordvst::golden::synth_lfo\n')
    OUT.write_text(text, encoding='utf-8', newline='\n')
    print(f'{OUT}: {len(cases)} shaper cases, {PNO_PASSES} PNO passes')


if __name__ == '__main__':
    main()
