"""Oracle goldens of REVERB STAGE without CHORALE (kRvbType 6, analog-port ticket 22), from
nd-matrix-1's SHARC runner.

nd-matrix-1 has no port and no golden of type 6. This runs the multi-tap wrapper 0x120FDB in
nd-matrix-1's oracle (crates/nord-sharc's sharc-fx, built anywhere: nd-matrix-1 is only read) on
the instance of fx_rvbmulti.py (core 2 row 0: the image row, the type words, the kRvbAmt words),
fed the type 6 words of source/fx/reverb_words.h, the words the port plays, and writes
tests/golden/reverb_type6.h:

- a hash of the type 6 words run, which the test recomputes from reverb_words.h;
- the scenarios of fx_rvbmulti.py golden: impulse at amount 127 and noise at amount 63, 3600
  calls: the non-zero words and the first call with output (the oracle's FNV-1a in a comment);
- the oracle's wet output: the impulse at amount 127 (dry 0), WET_CALLS calls from the first
  call with output;
- the T60 of each colour, measured on the oracle's impulse output as fx_reverb_test.cpp
  measures the port's (left channel, 20 000 calls, Schroeder integral, -5 to -25 dB, x 3).
  A colour is the type's words with the colour's delta over them, as ReverbMulti::setColor.

It also writes tests/golden/reverb_colors.h (ticket 23): for DARK and BRIGHT on the CHORALE
types 7, 9 and 11, the colour as ReverbMulti::setColor applies it (the delta without its tap
block words), the oracle's wet output from the first call with output and the T60.

    py -3.13 -I tools/ndm1_reverb_type6_oracle.py SHARC_FX FX_CORE2_SRAM [--ndm1 DIR]

The SRAM image comes from nd-matrix-1's `tools/ns4_dsp_ldr.py IMG --sram DIR` on image 0 (FX)
that `tools/ns4_dsp_images.py` cuts from content/firmware/ns4_bank0_CODE.bin. Nothing of the
firmware is written out but the output words.
"""

from __future__ import annotations

import argparse
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
GOLDEN_CALLS = 3600   # fx_rvbmulti.py golden
WET_CALLS = 600       # also covers the colours' tap words, which show 314 calls after the first (type 7)
TAIL_CALLS = 20000    # emitted as kTailCalls; fx_reverb_test.cpp's t60 asserts it runs as many


def taps() -> range:
    """The tap block setColor leaves to the type: source/fx/rvbm.h tapWord."""
    text = (ROOT / 'source/fx/rvbm.h').read_text(encoding='utf-8')
    lo, hi = re.search(r'tapWord\(std::uint32_t a\) \{ return a >= (0x[0-9A-Fa-f]+)u && a < (0x[0-9A-Fa-f]+)u; \}',
                       text).groups()
    return range(int(lo, 16), int(hi, 16))


def fs_dsp() -> float:
    """The frame rate the test's t60 divides by: reverb_golden.h kFsDsp."""
    text = (ROOT / 'tests/golden/reverb_golden.h').read_text(encoding='utf-8')
    return float(re.search(r'kFsDsp = ([\d.]+);', text).group(1))


def port_words(rvb_type: int):
    """The type's words and its two colour deltas, as source/fx/reverb_words.h holds them."""
    text = (ROOT / 'source/fx/reverb_words.h').read_text(encoding='utf-8')
    types = [int(t) for t in re.search(r'kMultiTypes\[\d+\] = \{(.*?)\};', text, re.S).group(1).split(',') if t.strip()]
    k = types.index(rvb_type)
    word = lambda s: [(int(a, 16), int(w, 16)) for a, w in re.findall(r'\{(0x[0-9a-f]+), (0x[0-9a-f]+)u\}', s)]
    blocks = re.findall(r'\n    \{\n(.*?)\n    \},', re.search(r'kMultiType\[\d+\]\[64\] = \{(.*?)\n\};', text, re.S).group(1), re.S)
    colors = re.findall(r'\n    \{\n(.*?)\n    \},', re.search(r'kMultiColor\[\d+\]\[2\] = \{(.*?)\n\};', text, re.S).group(1), re.S)
    deltas = re.findall(r'\{\d+, \{(.*?)\}\},', colors[k], re.S)
    if len(blocks) != len(types) or len(colors) != len(types) or len(deltas) != 2:
        raise SystemExit('reverb_words.h: unexpected shapes')
    own = dict(word(blocks[k]))
    if len(own) != 64:
        raise SystemExit('reverb_words.h: not 64 type words')
    return own, [dict(word(d)) for d in deltas]


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawTextHelpFormatter)
    ap.add_argument('sharc_fx')
    ap.add_argument('sram')
    ap.add_argument('--ndm1', default='C:/tools/src/nd-matrix-1-fx')
    a = ap.parse_args()
    sys.dont_write_bytecode = True   # nd-matrix-1 stays read-only
    sys.path.insert(0, str(Path(a.ndm1) / 'tools'))
    import numpy as np
    import fx_biquad_check as fb
    import fx_rvbcore_golden as gold
    import fx_rvbmulti as rm

    own, deltas = port_words(6)

    fs = fs_dsp()
    # FNV-1a of (address, word), the type's then both colours': fx_reverb_test.cpp's
    # type6WordsHash recomputes it from reverb_words.h to find a stale golden.
    fnv_words = lambda items: gold.fnv([v for ad, w in items for v in (ad, w)])
    words_hash = fnv_words([*own.items(), *(x for d in deltas for x in d.items())])

    def run(words, frames, amount):
        # fx_rvbmulti.layout's instance with type 7's words (type 6 has the same
        # addresses, the generator checks it), then the words under test over them
        mem = rm.layout(a.sram, 7, amount)
        mem.update(words)
        got = fb.parse_dumps(rm.run_oracle(a.sram, Path(a.sharc_fx), frames, mem))
        return np.array([[got[k][rm.IN_ADDR + j] for j in range(8)] for k in range(len(frames))], dtype=np.uint32)

    def fingerprint(out):
        flat = [0 if w & 0x7FFFFFFF == 0 else int(w) for w in out.reshape(-1)]
        live = np.flatnonzero((out & 0x7FFFFFFF).any(axis=1))
        return gold.fnv(flat), sum(1 for w in flat if w), int(live[0]) if len(live) else -1

    def t60(out):
        left = out.view(np.float32).reshape(-1, 2)[:, 0].astype(np.float64)
        left[(out.reshape(-1, 2)[:, 0] & 0x7F800000) == 0] = 0.0   # a zero exponent reads as zero
        edc = np.cumsum((left ** 2)[::-1])[::-1]
        db = 10.0 * np.log10(np.maximum(edc, 1e-300) / edc[0])
        at = lambda level: int(np.argmax(db <= level))
        return 3.0 * (at(-25.0) - at(-5.0)) / fs

    # the impulse is one frame then zeros: the golden scenario is the tail run's start
    tail_runs = [run({**own, **(deltas[c - 1] if c else {})}, gold.impulse_words(TAIL_CALLS), 127) for c in (0, 1, 2)]
    imp = tail_runs[0][:GOLDEN_CALLS]
    noi = run(own, gold.noise_words(GOLDEN_CALLS), 63)
    (hi, ni, fi), (hn, nn, fn) = fingerprint(imp), fingerprint(noi)
    if fi < 0 or fi + WET_CALLS > GOLDEN_CALLS:
        raise SystemExit(f'impulse: first call with output {fi}')
    tails = [t60(out) for out in tail_runs]

    hx = lambda ws: ', '.join(f'{int(w):#010x}' for w in ws)
    wet = imp[fi:fi + WET_CALLS].reshape(-1)
    G = ['// GENERATED by tools/ndm1_reverb_type6_oracle.py; do not edit.',
         '// REVERB STAGE without CHORALE (kRvbType 6, ticket 22): the sharc-fx oracle of nd-matrix-1',
         "// (PolyForm Noncommercial 1.0.0) running 0x120FDB on the type 6 words of reverb_words.h.",
         '#pragma once', '#include <cstdint>', '', 'namespace golden::reverb_type6 {', '',
         "// FNV-1a of the words run (address, word; the type's, then both colours'): a golden older",
         "// than reverb_words.h's type 6 words does not match.",
         f'inline constexpr std::uint64_t kWordsHash = {words_hash:#018x}ull;', '',
         '// fx_rvbmulti.py golden scenarios: non-zero output words, first call with output',
         f'// (oracle FNV-1a of the output words: impulse {hi:#018x}, noise {hn:#018x}).',
         'struct Scenario { bool noise; int amount, calls, nonzero, first; };',
         'inline constexpr Scenario kOracle[2] = {',
         f'    {{false, 127, {GOLDEN_CALLS}, {ni}, {fi}}},',
         f'    {{true, 63, {GOLDEN_CALLS}, {nn}, {fn}}},',
         '};', '',
         '// The impulse at amount 127 (wet only): the oracle output of calls kWetFrom on.',
         f'inline constexpr int kWetFrom = {fi};',
         f'inline constexpr int kWetCalls = {WET_CALLS};',
         'inline constexpr std::uint32_t kWet[8 * kWetCalls] = {']
    G += ['    ' + hx(wet[i:i + 8]) + ',' for i in range(0, len(wet), 8)]
    G += ['};', '',
          "// T60 (s) of colours 0, 1, 2 on the oracle's impulse output, fx_reverb_test.cpp's measure",
          '// over kTailCalls calls.',
          f'inline constexpr int kTailCalls = {TAIL_CALLS};',
          f'inline constexpr double kT60[3] = {{{", ".join(f"{t:.3f}" for t in tails)}}};', '',
          '} // namespace golden::reverb_type6', '']
    (ROOT / 'tests/golden/reverb_type6.h').write_text('\n'.join(G), encoding='utf-8', newline='\n')
    print(f'impulse {hi:#018x} {ni} first {fi}; noise {hn:#018x} {nn} first {fn}; T60 {tails}')

    # ticket 23: DARK and BRIGHT on the CHORALE types, the delta without its tap words
    C = ['// GENERATED by tools/ndm1_reverb_type6_oracle.py; do not edit.',
         '// REVERB DARK and BRIGHT on the CHORALE types (ticket 23): the sharc-fx oracle of nd-matrix-1',
         '// (PolyForm Noncommercial 1.0.0) running 0x120FDB on the words of reverb_words.h, each',
         "// colour as ReverbMulti::setColor applies it: the type's words, then the colour's delta",
         "// without its words in the tap block (rvbm.h tapWord). Impulse at amount 127 (wet only).",
         '#pragma once', '#include <cstdint>', '', 'namespace golden::reverb_colors {', '',
         f'inline constexpr int kWetCalls = {WET_CALLS};',
         f'inline constexpr int kTailCalls = {TAIL_CALLS};',
         "// words: FNV-1a of the words run (address, word; the type's, then the colour's), as",
         "// fx_reverb_test.cpp recomputes it from reverb_words.h; first: the first call with output;",
         "// wet: the oracle output of calls first on; t60: the T60 (s) of fx_reverb_test.cpp's measure.",
         'struct Color { int type, color; std::uint64_t words; int first; double t60;',
         '               std::uint32_t wet[8 * kWetCalls]; };',
         'inline constexpr Color kColors[] = {']
    tap = taps()
    for t in (7, 9, 11):
        own_t, deltas_t = port_words(t)
        if sorted(own_t) != sorted(own):   # run() lays type 7's instance, then these words over it
            raise SystemExit(f'type {t}: not the addresses of type 7')
        for c in (1, 2):
            delta = {ad: w for ad, w in deltas_t[c - 1].items() if ad not in tap}
            words_c = fnv_words([*own_t.items(), *delta.items()])
            out = run({**own_t, **delta}, gold.impulse_words(TAIL_CALLS), 127)
            (_, _, first), tail = fingerprint(out), t60(out)
            if first < 0:
                raise SystemExit(f'type {t} colour {c}: silent')
            w = out[first:first + WET_CALLS].reshape(-1)
            C += [f'    {{{t}, {c}, {words_c:#018x}ull, {first}, {tail:.3f}, {{']
            C += ['        ' + hx(w[i:i + 8]) + ',' for i in range(0, len(w), 8)]
            C += ['    }},']
            print(f'type {t} colour {c}: first {first}, T60 {tail:.3f}')
    C += ['};', '', '} // namespace golden::reverb_colors', '']
    (ROOT / 'tests/golden/reverb_colors.h').write_text('\n'.join(C), encoding='utf-8', newline='\n')
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
