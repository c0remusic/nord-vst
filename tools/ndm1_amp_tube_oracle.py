"""Oracle goldens of the Stage 4 tube overdrive: DRIVE with no amp model, LP24 or HP24 (ticket 23).

nd-matrix-1 has no port and no golden of this routine, FX core 2 0x124696 (core 1 0x12500A, PNO
core 1 0x125371). This runs it in nd-matrix-1's oracle (crates/nord-sharc's sharc-fx, built
anywhere: nd-matrix-1 is only read) after one pass, so MODE1 is the pass's, on the image's own
context row 0 (DM 0xB04B8, I1 = 0xB04D8) and tables, with the words the ARM sends over it, and
writes tests/golden/amp_tube_oracle.h: per scenario the drive before and after the change, the
level of the input and the output of every call.

The ARM's words were captured from the booted firmware OS v1.66 (nd-matrix-1's unicorn harness,
tools/arm_bulk_tables.py capture_boot and tools/fx_clients.py's units, 2026-12-15): c[-17] = 3.0
(sender 0xC02219E4), c[-16] = 128 (0xC022178C), c[-15] = 16 (0xC0221854), c[-14] = 8 (0xC022191C)
at boot, c[-11] = 2 (0xC0222600, the synth units; 1 on piano and organ), c[-32] = kAmpDrive / 127
(0xC010C158) on every type.

Before writing, it checks that the routine's three tables are the amp drive's of
source/fx/amp_tables.h (kDriveA, kDriveB, kDriveC from its centre), and that the glide to drive
127, from 0 and from 126, ends where the port starts it, in this routine (source/fx/tube_drive.h)
and in the amp drive 0x1228CF (source/fx/amp_drive.h): the run exits 1 otherwise.

    py -3.13 -I tools/ndm1_amp_tube_oracle.py SHARC_FX FX_CORE2_SRAM [--ndm1 DIR]

The SRAM image comes from nd-matrix-1's `tools/ns4_dsp_ldr.py IMG --sram DIR` on image 0 (FX)
that `tools/ns4_dsp_images.py` cuts from content/firmware/ns4_bank0_CODE.bin. Nothing of the
firmware is written out but the words the routine computes.
"""

from __future__ import annotations

import argparse
import re
import struct
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / 'tests' / 'golden' / 'amp_tube_oracle.h'
PC, END = 0x124696, 0x12478B      # the routine and its RTS
IN, ROW = 0xB1000, 0xB04B8
CTX = ROW + 0x20
CALLS, CHANGE, FRAMES = 32, 16, 4
# (drive before CHANGE, drive after, input level): both ends of the knob, a move over the whole
# range, inputs under and over the shaper's bound (powers of two, exact in float)
SCENARIOS = [(0, 1, 0.5), (1, 13, 0.125), (64, 64, 0.015625), (64, 100, 0.5), (126, 127, 0.5), (127, 127, 0.0009765625),
             (127, 0, 2.0), (30, 90, 2.0)]
SEED = 0x2468ACE1
# the smoothed drive c[-31] after a long glide to 127: (pc, end, I1) and the port's word
GLIDES = [((PC, END, CTX), 0x3F7FFFD5), ((0x1228CF, 0x122A1C, 0xB0604), 0x3F7FFF94)]
GLIDE_CALLS = 3000


def bits(x: float) -> int:
    return struct.unpack('<I', struct.pack('<f', x))[0]


def noise(level: float) -> list[int]:
    """The test's input: fx_amp_test.cpp's LCG, scaled."""
    state, out = SEED, []
    for _ in range(CALLS * FRAMES * 2):
        state = (state * 1664525 + 1013904223) & 0xFFFFFFFF
        out.append(bits(((state >> 8) / 16777216.0 - 0.5) * level))
    return out


def port_table(name: str) -> list[int]:
    text = (ROOT / 'source/fx/amp_tables.h').read_text(encoding='utf-8')
    body = re.search(name + r'\[\d+\] = \{(.*?)\};', text, re.S).group(1)
    return [int(w, 16) for w in re.findall(r'0x[0-9a-f]+', body)]


def check_tables(image: bytes) -> None:
    word = lambda a: struct.unpack_from('<I', image, 4 * a)[0]
    centre = int(re.search(r'kDriveCCenter = (\d+)', (ROOT / 'source/fx/amp_tables.h').read_text(encoding='utf-8')).group(1))
    for off, name, start in ((-29, 'kDriveA', 0), (-28, 'kDriveB', 0), (-20, 'kDriveC', -centre)):
        want, at = port_table(name), word(CTX + off) + start
        got = [word(at + i) for i in range(len(want))]
        if got != want:
            raise SystemExit(f'{name} is not the table at DM {at:#x}')
        print(f'{name}: {len(want)} words at DM {at:#x}')


def check_glides(run) -> None:
    for (pc, end, ctx), want in GLIDES:
        for start in (0, 126):
            first = {ctx - 32: bits(1.0), ctx - 31: bits(start / 127.0)}
            got = run(pc, end, ctx, [first] + [{IN: 0}] * (GLIDE_CALLS - 1), {ctx - 31})[-1][ctx - 31]
            if got != want:
                raise SystemExit(f'{pc:#x}: the drive glides from {start} to {got:#010x}, the port starts at {want:#010x}')
        print(f'{pc:#x}: DRIVE 127 settles at {want:#010x}')


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawTextHelpFormatter)
    ap.add_argument('sharc_fx')
    ap.add_argument('sram')
    ap.add_argument('--ndm1', default='C:/tools/src/nd-matrix-1-fx')
    a = ap.parse_args()
    sys.dont_write_bytecode = True   # nd-matrix-1 stays read-only
    sys.path.insert(0, str(Path(a.ndm1) / 'tools'))
    import fx_biquad_check as fb
    import fx_oracle as fo

    check_tables(Path(a.sram).read_bytes())

    def run(pc: int, end: int, ctx: int, cases: list[dict], dump: set[int]) -> list[dict]:
        rt = fo.Routine('amp', pc, end, {'I0': IN, 'I1': ctx, 'M0': 0, 'M2': 2, 'M9': 1}, None, None)
        return fb.parse_dumps(fo.run_oracle(a.sram, Path(a.sharc_fx), rt, cases, dump))

    check_glides(run)
    hx = lambda ws: ',\n        '.join(', '.join(f'{w:#010x}' for w in ws[i:i + 8]) for i in range(0, len(ws), 8))
    rows = []
    for before, after, level in SCENARIOS:
        signal = noise(level)
        cases = []
        for call in range(CALLS):
            mem = {IN + i: signal[8 * call + i] for i in range(8)}
            if call == 0:
                target = bits(before / 127.0)
                # the drive settled, the two high-pass states at rest
                mem |= {CTX - 32: target, CTX - 31: min(target, GLIDES[0][1]), CTX - 17: bits(3.0), CTX - 16: bits(128.0),
                        CTX - 15: bits(16.0), CTX - 14: bits(8.0), CTX - 11: 2}
                mem |= {CTX + o: 0 for o in range(-27, -23)}
            if call == CHANGE:
                mem[CTX - 32] = bits(after / 127.0)
            cases.append(mem)
        got = run(PC, END, CTX, cases, set(range(IN, IN + 8)))
        out = [got[call][IN + i] for call in range(CALLS) for i in range(8)]
        rows.append(f'    {{{before}, {after}, {level}f, {{\n        {hx(out)}\n    }}}}')
    OUT.write_text('\n'.join([
        '// GENERATED by tools/ndm1_amp_tube_oracle.py; do not edit.',
        '// The tube overdrive, FX core 2 0x124696: the output of the sharc-fx oracle of',
        '// nd-matrix-1 (PolyForm Noncommercial 1.0.0).',
        '#pragma once', '#include <cstdint>', '', 'namespace golden::amp_tube {', '',
        f'inline constexpr int kCalls = {CALLS}, kChange = {CHANGE};',
        f'inline constexpr std::uint32_t kSeed = {SEED:#010x}u;', '',
        'struct Case {', '    int before, after;   // kAmpDrive, the second from call kChange on',
        '    float level;', '    std::uint32_t out[8 * kCalls];',
        '};', '', f'inline constexpr Case kCases[{len(rows)}] = {{', ',\n'.join(rows), '};', '',
        '} // namespace golden::amp_tube', '']), encoding='utf-8', newline='\n')
    print(f'{OUT}: {len(rows)} scenarios, {len(rows) * CALLS * 8} output words')
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
