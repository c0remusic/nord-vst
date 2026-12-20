"""Oracle goldens and tables of the Stage 4 filter DRIVE (analog-port ticket 20), from nd-matrix-1's
SHARC runner.

Runs the firmware itself in nd-matrix-1's oracle (crates/nord-sharc's sharc-org, built anywhere:
nd-matrix-1 is only read) and writes two headers:

- tests/golden/synth_drive_oracle.h, the goldens:
  - the DRIVE block of ORG core 2 (slot 0, pc 0x127CE7..0x127D75): per lane
    y = st(bus + fmul(lerp(T, FIX31_sat(x * fmul(w42, fmul(f16, V)))), fmul(fmul(f18, A), w44))),
    V and A broadcast (lane y reads lane x's). 8 configurations (DRIVE 0..3 on a normal type and
    on the ladder, the ARM's records) x 24 passes x 2 lanes x 4 samples = 1536 words, every input
    poked before each pass, the bus traced at pc 0x127D76. The image's V store (pc 0x127599) is
    patched out, and the stages are the null stage (A) and its bare RTS 0x125B7F (B), so nothing
    rewrites what is poked;
  - the ladder stage's own f16 and f18 (frame 0xC2942 + 16, + 18), stage 0x12549D with its three
    frame-rewriting control stores patched out (as nd-matrix-1's synth_stage_oracle.py does), the
    cutoff position p (frame -30) and the resonance word (frame -28) poked, 33 p x 6 resonances,
    lane y at p / 2 and resonance 127 - r;
- source/synth/drive_tables.h, the tables: the shaper's curves (the identity 0xC08E0..0xC08E2, the
  1025-point curve centred at 0xB02E8, the ladder's centred at 0xC06DF), the ladder's row 3
  (0xC08E3 + 0x183, 129 words) and f18 table (0xB0E11, 128 words), read from the SRAM image, and the
  ARM's DRIVE records {flag, gain_in, gain_out} (normal types 0xC02F7290, ladder 0xC02F72C0, four
  each) read from content/firmware/ns4_bank0_CODE.bin.

Before writing, the Python model below must give every block word (1536 of 1536) and fail with w42
and w44 swapped, and the ladder's f16 / f18 words must be the model's: the run exits 1 otherwise.
As a check of the image's addresses, the ladder rows 0 and 4 it reads must be filter_tables.h's
kRow0 and kRow4 (nd-matrix-1's fw_ladder_tables.rs), and its shaper the same file's kShaper.

    py -3.13 -I tools/ndm1_synth_drive_oracle.py SHARC_ORG ORG_CORE2_SRAM

The SRAM image comes from nd-matrix-1's `tools/ns4_dsp_ldr.py IMG --sram DIR` on image 2 (ORG) that
`tools/ns4_dsp_images.py` cuts from content/firmware/ns4_bank0_CODE.bin. Nothing of the firmware is
written out but the words named above.
"""

from __future__ import annotations

import argparse
import random
import re
import struct
import subprocess
import sys
import tempfile
from fractions import Fraction
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
GOLDEN = ROOT / 'tests' / 'golden' / 'synth_drive_oracle.h'
TABLES = ROOT / 'source' / 'synth' / 'drive_tables.h'
CODE = ROOT / 'content' / 'firmware' / 'ns4_bank0_CODE.bin'
FILTER_TABLES = ROOT / 'source' / 'synth' / 'filter_tables.h'

# ---- the image's addresses (VERIFIED: listing 0x24F9B4..0x24FAE6, the idle dump, the read watch)
B_ENTRY, A_ENTRY = 0xC0B8C, 0xC10B8          # slot 0's stage entries
NULL, RTS_ONLY, LADDER = 0x125B79, 0x125B7F, 0x12549D
IN0 = 0xC1F96 - 13                           # the stage's output record: x at IN0 + 2j, y at + 1
V, A = 0xC10B6, 0xC10BC                      # DM(-18, I1), DM(-12, I1); + 1 the y lane
FRAME = 0xC2942                              # the stage frame: f16 at + 16, f18 at + 18
TAB, FDEP, FEXT = 0xC147E, 0xC1480, 0xC1482  # the curve pointer and its FDEP / FEXT specs
STRIP = 0xE002A                              # strip words 42..47 (layer A)
BUSPTR, BUS = 0xC0B6C, 0xC3F00               # the bus pointer, moved to a scratch area
BLOCK_END = 0x127D76                         # the first instruction after slot 0's block
V_STORE = 0x127599                           # 'IF EQ DM(-18, I2) = R3', two parcels
LADDER_CONTROL_STORES = (0x1262E2, 0x1262E5, 0x12696B)
LINE, CURVE, LADDER_CURVE = 0xC08E1, 0xB02E8, 0xC06DF
ROWS = 0xC08E3                               # ladder rows 0..4, 129 words apart
F18 = 0xB0E11
ARM_BASE, NORMAL_RECORDS, LADDER_RECORDS = 0xC0000000, 0xC02F7290, 0xC02F72C0
SPECS = {LINE: (0x7C0, 0x5F), CURVE: (0x589, 0x296), LADDER_CURVE: (0x589, 0x296)}   # FDEP, FEXT
PASSES_PER_CONFIG, WARM = 24, 4


# ---- the SHARC's 40-bit float arithmetic (nd-matrix-1 tools/sharc40.py, VERIFIED there): exact
# rationals rounded to a 32-bit significand, nearest even, after every operation, denormals
# flushed; a store keeps the top 32 bits (truncation), a load zero-extends
def _ilog2(x: Fraction) -> int:
    e = x.numerator.bit_length() - x.denominator.bit_length()
    return e - 1 if Fraction(2) ** e > x else e


def _nearest_even(q: Fraction) -> int:
    fl = q.numerator // q.denominator
    rem = q - fl
    return fl + 1 if rem > Fraction(1, 2) or (rem == Fraction(1, 2) and fl & 1) else fl


def rnd40(x: Fraction) -> Fraction:
    if x == 0:
        return Fraction(0)
    e = _ilog2(abs(x))
    r = _nearest_even(abs(x) / Fraction(2) ** (e - 31)) * Fraction(2) ** (e - 31)
    return Fraction(0) if r < Fraction(2) ** -126 else (-r if x < 0 else r)


def ld(word: int) -> Fraction:
    word &= 0xFFFFFFFF
    e = (word >> 23) & 0xFF
    if e == 0:
        return Fraction(0)
    v = Fraction((1 << 23) | (word & 0x7FFFFF), 1 << 23) * Fraction(2) ** (e - 127)
    return -v if word >> 31 else v


def st(x: Fraction) -> int:
    if x == 0:
        return 0
    e = _ilog2(abs(x))
    m = int(abs(x) / Fraction(2) ** (e - 23))
    return (1 << 31 if x < 0 else 0) | ((e + 127) << 23) | (m & 0x7FFFFF)


def fadd(a, b): return rnd40(a + b)
def fsub(a, b): return rnd40(a - b)
def fmul(a, b): return rnd40(a * b)
def s32(u: int) -> int: return u - (1 << 32) if u & 0x80000000 else u
def float_by(word: int, scale: int) -> Fraction: return Fraction(s32(word & 0xFFFFFFFF)) * Fraction(2) ** scale
def f2u(x: float) -> int: return struct.unpack('<I', struct.pack('<f', x))[0]


def fix31_sat(x: Fraction) -> int:
    """FIX F BY 31: nearest even, saturating to the Q31 range (the oracle's overflow)."""
    return max(-(1 << 31), min((1 << 31) - 1, _nearest_even(x * Fraction(2) ** 31))) & 0xFFFFFFFF


def fext_se(word: int, spec: int) -> int:
    pos, ln = spec & 0x3F, (spec >> 6) & 0x3F
    v = (word >> pos) & ((1 << ln) - 1)
    return v - (1 << ln) if v >> (ln - 1) else v


def fdep(word: int, spec: int) -> int:
    pos, ln = spec & 0x3F, (spec >> 6) & 0x3F
    return ((word & ((1 << ln) - 1)) << pos) & 0xFFFFFFFF


def block_model(c: dict, words: dict, bad: bool = False) -> list[list[int]]:
    """The block in listing order. `bad` swaps w42 and w44: the known-bad input."""
    w42, w44 = (c['w44'], c['w42']) if bad else (c['w42'], c['w44'])
    fdep_spec, fext_spec = SPECS[c['table']]
    out = [[0] * 4 for _ in range(2)]
    for lane in range(2):
        g = fmul(ld(w42[lane]), fmul(ld(c['f16'][lane]), ld(c['V'][0])))      # V broadcast
        go = fmul(fmul(ld(c['f18'][lane]), ld(c['A'][0])), ld(w44[lane]))    # A broadcast
        for j in range(4):
            q = fix31_sat(fmul(ld(c['x'][lane][j]), g))
            i = fext_se(q, fext_spec)
            fr = float_by(fdep(q, fdep_spec), -31)
            t0, t1 = ld(words[c['table'] + i]), ld(words[c['table'] + i + 1])
            y = fadd(t0, fmul(fr, fsub(t1, t0)))
            out[lane][j] = st(fadd(ld(c['bus'][lane][j]), fmul(y, go)))
    return out


def ladder_gains_model(p: float, res: int, words: dict) -> tuple[int, int]:
    """f16 = 1 + row3(p) res / 128, row3 at FIX(p, 31): index bits 24..30, fraction the low 24,
    the interpolation (1 - fr) row3[i] + fr row3[i + 1] (INFERRED: the three orders tried all give
    the oracle's words, its fractional rows being few); f18 = the table at the resonance index."""
    q = fix31_sat(ld(f2u(p)))
    i, fr = (q >> 24) & 0x7F, float_by(q & 0xFFFFFF, -24)
    r0, r1 = ld(words[ROWS + 0x183 + i]), ld(words[ROWS + 0x183 + i + 1])
    k = fadd(fmul(fsub(Fraction(1), fr), r0), fmul(fr, r1))
    return st(fadd(Fraction(1), fmul(k, float_by(res << 24, -31)))), words[F18 + res]


# ---- the runs
def run(exe: str, image: Path, script: list[str], passes: int, extra: list[str]) -> str:
    with tempfile.TemporaryDirectory() as tmp:
        msgs = Path(tmp) / 'msgs.script'
        msgs.write_text('\n'.join(script) + '\n')
        args = [exe, str(image), '--dev', '0x282c0380=1', '--dev', '0x3108d008=5', '--pre', '0x3e021=1',
                '--passes', str(passes), '--msg-base', '0', '--msg-script', str(msgs)] + extra
        text = subprocess.run(args, capture_output=True, text=True, check=True).stdout
    if len(re.findall(r'skipped ops 0$', text, re.M)) != passes:
        sys.exit('sharc-org skipped operations: not a strict run\n' + text[-2000:])
    return text


def traced(text: str) -> dict[int, list[int]]:
    """The DM words of each pass's trace line."""
    out, n = {}, -1
    for ln in text.splitlines():
        if ln.startswith('pass '):
            n = int(ln.split()[1].rstrip(':'))
        elif ln.strip().startswith('trace pc') and ' DM ' in ln:
            out[n] = [int(w, 16) for w in ln.split(' DM ')[1].split()[1:]]
    return out


def patched(sram: Path, tmp: Path, name: str, pcs: list[tuple[int, int, bytes | None]]) -> Path:
    """A copy of the image with each (pc, parcels, expected) replaced by NOPs (parcel 0x0001)."""
    img = bytearray(sram.read_bytes())
    for pc, parcels, expected in pcs:
        if expected is not None and img[2 * pc:2 * pc + len(expected)] != expected:
            sys.exit(f'image differs at pc {pc:#x}: not the OS 1.66 ORG core 2 image')
        for k in range(parcels):
            struct.pack_into('<H', img, 2 * (pc + k), 1)
    out = tmp / name
    out.write_bytes(img)
    return out


# The ARM's records as found in the CODE image (normal, ladder), used to choose the configurations.
def arm_records() -> list[list[tuple[int, int, int]]]:
    code = CODE.read_bytes()
    return [[struct.unpack_from('<3I', code, base - ARM_BASE + 12 * d) for d in range(4)]
            for base in (NORMAL_RECORDS, LADDER_RECORDS)]


def block_cases(records) -> list[dict]:
    rnd = random.Random(20)
    cases = []
    for ladder in (0, 1):
        for d in range(4):
            flag, w42, w44 = records[ladder][d]
            table = (LADDER_CURVE if ladder else CURVE) if flag else LINE
            for k in range(PASSES_PER_CONFIG):
                amp = 3.0 if k % 3 == 2 else 0.9   # every third pass drives |u| past 1: Q31 saturation
                c = {'config': ladder * 4 + d, 'table': table, 'w42': [w42, w42], 'w44': [w44, w44],
                     'V': [f2u(rnd.choice([0.25, 0.5, 1.0, 1.7])), f2u(rnd.choice([0.3, 1.0, 1.3]))],
                     'A': [f2u(rnd.choice([1.0, 0.7])), f2u(rnd.choice([1.0, 0.45]))],
                     'f16': [f2u(rnd.choice([1.0, 0.8, 1.25])), f2u(1.0)],
                     'f18': [f2u(rnd.choice([1.0, 0.9])), f2u(rnd.choice([1.0, 1.1]))],
                     'x': [[f2u(rnd.uniform(-amp, amp)) for _ in range(4)] for _ in range(2)],
                     'bus': [[f2u(rnd.uniform(-0.5, 0.5)) for _ in range(4)] for _ in range(2)]}
                if k == 0:
                    c['x'][0] = [f2u(v) for v in (0.0, 1e-9, -1e-9, 2.0 ** -31)]   # rounding edges
                cases.append(c)
    return cases


def run_block(exe: str, image: Path, cases: list[dict]) -> None:
    script = [f'0 {B_ENTRY:#x} {RTS_ONLY:#x}', f'0 {A_ENTRY:#x} {NULL:#x}', f'0 {BUSPTR:#x} {BUS:#x}']
    for p, c in enumerate(cases):
        fdep_spec, fext_spec = SPECS[c['table']]
        w = []
        for lane in range(2):
            w += [(V + lane, c['V'][lane]), (A + lane, c['A'][lane]), (FRAME + 16 + lane, c['f16'][lane]),
                  (FRAME + 18 + lane, c['f18'][lane]), (TAB + lane, c['table']), (FDEP + lane, fdep_spec),
                  (FEXT + lane, fext_spec), (STRIP + lane, c['w42'][lane]), (STRIP + 2 + lane, c['w44'][lane])]
            for j in range(4):
                w += [(IN0 + 2 * j + lane, c['x'][lane][j]), (BUS + 2 * j + lane, c['bus'][lane][j])]
        script += [f'{p + WARM} {a:#x} {v:#x}' for a, v in w]
    passes = len(cases) + WARM + 1
    text = run(exe, image, script, passes, ['--trace', f'{BLOCK_END:#x}:{BLOCK_END:#x}:100000',
                                            '--trace-dm', f'{BUS:#x}:8'])
    tr = traced(text)
    for p, c in enumerate(cases):
        words = tr[p + WARM]
        c['out'] = [[words[2 * j + lane] for j in range(4)] for lane in range(2)]


LADDER_PS = [i / 32 for i in range(32)] + [0.99]
LADDER_RES = (0, 16, 32, 64, 96, 127)


def run_ladder(exe: str, image: Path) -> list[tuple[int, int, int, int, int, int]]:
    """Rows (p word, res x, res y, f16 x, f16 y, f18 x, f18 y): lane x at (p, r), lane y at
    (p / 2, 127 - r); three passes a point, the last one read."""
    grid = [(p, r) for p in LADDER_PS for r in LADDER_RES]
    script = [f'0 {B_ENTRY:#x} {LADDER:#x}', f'0 {A_ENTRY:#x} {NULL:#x}']
    for n, (p, r) in enumerate(grid):
        for k in range(3):
            q = 3 * n + k
            script += [f'{q} {FRAME - 30:#x} {f2u(p):#x}', f'{q} {FRAME - 29:#x} {f2u(p / 2):#x}',
                       f'{q} {FRAME - 28:#x} {r << 24:#x}', f'{q} {FRAME - 27:#x} {(127 - r) << 24:#x}']
    text = run(exe, image, script, 3 * len(grid) + 1,
               ['--trace', '0x127ce7:0x127ce7:100000', '--trace-dm', f'{FRAME + 16:#x}:4'])
    tr = traced(text)
    rows = []
    for n, (p, r) in enumerate(grid):
        w = tr[3 * n + 2]
        rows.append((f2u(p), r, 127 - r, w[0], w[1], w[2], w[3]))
    return rows


# ---- the image's words, and the cross-checks
def image_words(sram: Path) -> dict[int, int]:
    data = sram.read_bytes()
    want = [range(LINE - 1, LINE + 2), range(CURVE - 512, CURVE + 513), range(LADDER_CURVE - 512, LADDER_CURVE + 513),
            range(ROWS, ROWS + 5 * 129), range(F18, F18 + 128)]
    return {a: struct.unpack_from('<I', data, 4 * a)[0] for r in want for a in r}


def header_array(text: str, name: str) -> list[int]:
    m = re.search(name + r'\[\d+\] = \{([^}]*)\}', text)
    return [int(w, 16) for w in re.findall(r'0x[0-9a-fA-F]+', m.group(1))]


def cross_check(words: dict[int, int], sram: Path) -> None:
    t = FILTER_TABLES.read_text()
    data = sram.read_bytes()
    shaper = [struct.unpack_from('<I', data, 4 * a)[0] for a in range(0xC02DE - 512, 0xC02DE + 513)]
    for name, got in (('kRow0', [words[ROWS + i] for i in range(129)]),
                      ('kRow4', [words[ROWS + 0x204 + i] for i in range(129)]), ('kShaper', shaper)):
        if header_array(t, name) != got:
            sys.exit(f'{name} of filter_tables.h is not the image\'s: wrong image or wrong address')
    if [words[LINE - 1], words[LINE], words[LINE + 1]] != [0xBF800000, 0, 0x3F800000]:
        sys.exit('the identity curve is not {-1, 0, 1}')


def fmt(name: str, ws: list[int], kind: str = 'std::uint32_t') -> str:
    rows = [', '.join(f'{w:#010x}' for w in ws[i:i + 8]) for i in range(0, len(ws), 8)]
    return f'inline constexpr {kind} {name}[{len(ws)}] = {{\n    ' + ',\n    '.join(rows) + '};\n'


def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('sharc_org')
    ap.add_argument('org_core2_sram', type=Path)
    a = ap.parse_args()
    words = image_words(a.org_core2_sram)
    cross_check(words, a.org_core2_sram)
    records = arm_records()
    cases = block_cases(records)
    with tempfile.TemporaryDirectory() as tmp:
        tmp = Path(tmp)
        block_image = patched(a.org_core2_sram, tmp, 'block.bin', [(V_STORE, 2, bytes.fromhex('8164bf71'))])
        run_block(a.sharc_org, block_image, cases)
        ladder_image = patched(a.org_core2_sram, tmp, 'ladder.bin', [(pc, 3, None) for pc in LADDER_CONTROL_STORES])
        ladder = run_ladder(a.sharc_org, ladder_image)

    # the model must give every word, and fail on the known-bad input
    n = len(cases) * 8
    good = sum(m == o for c in cases for ml, ol in zip(block_model(c, words), c['out']) for m, o in zip(ml, ol))
    swapped = sum(m == o for c in cases for ml, ol in zip(block_model(c, words, True), c['out']) for m, o in zip(ml, ol))
    print(f'block: the model gives {good} of {n} words; with w42 and w44 swapped {swapped}')
    if good != n or swapped == n:
        sys.exit(1)
    lad_off = 0
    for pw, rx, ry, f16x, f16y, f18x, f18y in ladder:
        p = struct.unpack('<f', struct.pack('<I', pw))[0]
        # lane y: lane x's p and its own resonance for f16, lane x's resonance for f18 (the run)
        lad_off += (ladder_gains_model(p, rx, words) != (f16x, f18x)) + (ladder_gains_model(p, ry, words)[0] != f16y)
        lad_off += words[F18 + rx] != f18y
    print(f'ladder gains: {3 * len(ladder) - lad_off} of {3 * len(ladder)} words are the model\'s')
    if lad_off:
        sys.exit(1)

    table = {LINE: 0, CURVE: 1, LADDER_CURVE: 2}
    case_words = []
    for c in cases:
        case_words += [table[c['table']]] + c['w42'] + c['w44'] + c['V'] + c['A'] + c['f16'] + c['f18']
        for lane in range(2):
            case_words += c['x'][lane] + c['bus'][lane] + c['out'][lane]
    GOLDEN.write_text(
        '// GENERATED by tools/ndm1_synth_drive_oracle.py from the Stage 4 firmware run in nd-matrix-1\'s\n'
        '// SHARC oracle (sharc-org, OS 1.66 ORG core 2); do not edit.\n'
        '// kBlock: kBlockCases cases of the DRIVE block (slot 0, pc 0x127CE7) a pass, each kBlockWords words:\n'
        '// the curve (0 the identity 0xC08E1, 1 the curve 0xB02E8, 2 the ladder\'s 0xC06DF), then w42, w44, V,\n'
        '// A, f16, f18 for lanes x and y, then per lane x[4], bus[4] and the bus words after the block\n'
        '// out[4]. V and A are broadcast: lane y reads lane x\'s. kLadder: kLadderRows rows of the ladder\n'
        '// stage 0x12549D, each the cutoff position word p (frame -30), resonance indexes x and y (frame\n'
        '// -28 >> 24), and the stage\'s f16 x, f16 y, f18 x, f18 y (frame 16, 18); lane y\'s p was p / 2,\n'
        '// and the stage read lane x\'s.\n'
        '#pragma once\n#include <cstdint>\n\nnamespace nordvst::golden::synth_drive {\n\n'
        f'inline constexpr int kBlockCases = {len(cases)};\n'
        'inline constexpr int kBlockWords = 37;\n'
        + fmt('kBlock', case_words)
        + f'inline constexpr int kLadderRows = {len(ladder)};\n'
        + fmt('kLadder', [w for row in ladder for w in row])
        + '\n}  // namespace nordvst::golden::synth_drive\n', encoding='utf-8', newline='\n')

    TABLES.write_text(
        '#pragma once\n'
        '// GENERATED by tools/ndm1_synth_drive_oracle.py; do not edit. The DRIVE block\'s words (analog-port\n'
        '// ticket 20), from the OS 1.66 ORG core 2 SRAM image and the ARM\'s CODE image (ns4_bank0_CODE.bin):\n'
        '// - kLine: the identity curve DM(0xC08E0..0xC08E2), read at FEXT 31 (flag 0);\n'
        '// - kCurve: the 1025-point curve DM(0xB02E8 + i), i = -512..512 (flag 1, every type but the ladder);\n'
        '// - kLadderCurve: the ladder\'s, DM(0xC06DF + i) (flag 1 when the stage is the ladder 0x12549D);\n'
        '// - kLadderRow3: the ladder rows\' row 3, DM(0xC08E3 + 0x183 + i), i = 0..128 (f16);\n'
        '// - kLadderGainOut: DM(0xB0E11 + r), the ladder\'s f18 at resonance index r = 0..127;\n'
        '// - kNormalRecords, kLadderRecords: the ARM\'s {flag, gain_in, gain_out} for DRIVE 0..3, at\n'
        '//   0xC02F7290 (LP12, LP24, type 3, BP, HP; filter off takes DRIVE 0\'s) and 0xC02F72C0 (ladder).\n'
        '#include <cstdint>\n\nnamespace nordvst::synth::drive_tables {\n\n'
        + fmt('kLine', [words[LINE - 1], words[LINE], words[LINE + 1]])
        + fmt('kCurve', [words[CURVE + i] for i in range(-512, 513)])
        + fmt('kLadderCurve', [words[LADDER_CURVE + i] for i in range(-512, 513)])
        + fmt('kLadderRow3', [words[ROWS + 0x183 + i] for i in range(129)])
        + fmt('kLadderGainOut', [words[F18 + r] for r in range(128)])
        + fmt('kNormalRecords', [w for rec in records[0] for w in rec])
        + fmt('kLadderRecords', [w for rec in records[1] for w in rec])
        + '\n}  // namespace nordvst::synth::drive_tables\n', encoding='utf-8', newline='\n')
    print(f'{GOLDEN}: {len(cases)} block cases, {len(ladder)} ladder rows\n{TABLES}')


if __name__ == '__main__':
    main()
