"""MST CLK on the LFO and on MOD 1: the words the Stage 4 ARM (OS v1.66) sends the DSPs.

Runs nd-matrix-1's settled ARM image on unicorn, switches MST CLK on and applies every RATE
0..127, on the LFO of SYNTH layer A (kLFOClkEnable, kLFORateClkDiv) and on MOD 1 for each type that
has a rate (kFx1ClkEnable, kFx1RateClkDiv). Prints, for each word that moves with MST CLK or with
RATE, its DM address and its runs `from:value`; with nothing asked, writes the two multipliers of
the clock's phase, every RATE, to tests/golden/clock_sync_arm.h. Nothing else of the firmware is
written out.

    uv run --no-project --with unicorn --with capstone python -I -B tools/ndm1_clock_sync_oracle.py \\
        ND_MATRIX_1 OUT/bank0_CODE.bin OUT/bank0_SRAM.bin CACHE [lfo] [0 .. 11]

ND_MATRIX_1 is its checkout, CACHE a snapshot of the booted state (written on the first run).
"""

from __future__ import annotations

import argparse
import sys
from pathlib import Path

LAYER_A_CLIENT = 4   # nd-matrix-1 synth_lfo_words.py
OUT = Path(__file__).resolve().parent.parent / 'tests' / 'golden' / 'clock_sync_arm.h'
# the word a phase pointer is turned to, and the multiplier beside it: PNO core 1's slot 0 (lfo.h), and
# the rows of the MOD 1 routines that read the clock (c[-29], c[-28] of TREM, WAH and PUMP, c[-27],
# c[-26] of A-PAN; nd-matrix-1 fx-mod-types.md s2, s7.2), a row for each type and its VARIATION
ROWS = {'0': 0xC150D, '1': 0xC150D, '2': 0xC15A1, '3': 0xC15A1, '8': 0xC17EF, '9': 0xC17EF, '10': 0xC165F}
POINTERS = {'lfo': (0xB00F2, 0xB016C), **{t: (at, 0xC0C70) for t, at in ROWS.items()}}
TIMES = {'lfo': 0xB010A, **{t: at + 1 for t, at in ROWS.items()}}
# the pointers MST CLK leaves on the type's own phase: RM's two, and the one-shot of PUMP's VARIATION; A-WAH has none
FREE = {'4': (0xB0461, 0xB045F), '5': (0xB0461, 0xB045F), '11': (0xC165F, 0xC165D)}


def runs(series: list[int | None]) -> str:
    out = []
    for v, word in enumerate(series):
        if v == 0 or word != series[v - 1]:
            out.append(f'{v}:{"-" if word is None else hex(word)}')
    return ' '.join(out[:40]) + (f' ... {len(out)} runs' if len(out) > 40 else '')


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawTextHelpFormatter)
    ap.add_argument('ndm1', type=Path)
    ap.add_argument('code', type=Path)
    ap.add_argument('sram', type=Path)
    ap.add_argument('cache', type=Path)
    ap.add_argument('what', nargs='*', default=[])
    a = ap.parse_args()
    sys.path.insert(0, str(a.ndm1 / 'tools'))
    import arm_edit_capture as cap
    import arm_steady as ast
    import fx_clients as fc

    emu, blob = fc.fx_snapshot(a.code, a.sram, a.cache)
    csv = a.ndm1 / 'docs/research/arm-edit-params.csv'
    fx = {p.name: p for p in cap.load_params(csv, 'Edt_Effects')}
    syn = {p.name: p for p in cap.load_params(csv, 'kLFO')}
    unit = fc.find_units(emu, {p.name: p.edit_id for p in fx.values() if p.name in fc.KIND_MARKERS})[0]
    layer = next(s for s in cap.first_store_per_layer(cap.find_stores(emu)) if s.layer == LAYER_A_CLIENT)
    noise = cap.baseline_keys(emu)

    def lfo(name: str, value: int) -> dict:
        p = syn['Edt_Syn_' + name]
        during, later, _ = cap.apply_value(emu, layer.address, p.edit_id, cap.cell_word(p, value, 'q16'), 20_000)
        return {m.dm_word: m.word2 for m in during + later if (m.chip, m.core, m.path, m.dm_word) not in noise}

    def mod1(name: str, value: int) -> dict:
        p = fx['Edt_Effects_' + name]
        during, later, _ = cap.apply_value(emu, unit.address, p.edit_id, fc.cell_word(p, value), 400_000)
        return {m.dm_word: m.word2 for m in during + later if (m.chip, m.core, m.path, m.dm_word) not in noise}

    times = {}
    for what in a.what or [*POINTERS, *FREE]:
        for clock in (0, 1):
            ast.restore(emu, blob)
            emu.install_dsp_ports()
            if what == 'lfo':
                state = dict(lfo('kLFOClkEnable', clock))
                turn = lambda v: lfo('kLFORateClkDiv', v)  # noqa: E731
            else:
                state = mod1('kFx1Type', int(what))
                state |= mod1('kFx1ClkEnable', clock)
                turn = lambda v: mod1('kFx1RateClkDiv', v)  # noqa: E731
            print(f'== {what} clock {clock}: after the switch', {hex(k): hex(v) for k, v in sorted(state.items())})
            series: dict[int, list] = {}
            for v in range(128):
                for dm, word in turn(v).items():
                    series.setdefault(dm, [None] * 128)[v] = word
            for dm, words in sorted(series.items()):
                # a word not sent again keeps its last value
                for v in range(1, 128):
                    words[v] = words[v - 1] if words[v] is None else words[v]
                print(f'  {dm:#x}  {runs(words)}')
            sys.stdout.flush()
            if what in POINTERS and clock:
                at, to = POINTERS[what]
                if state.get(at) != to:
                    sys.exit(f'{what}: the pointer {at:#x} is not on the clock word')
                times[what] = series[TIMES[what]]
            if what in FREE:
                at, own = FREE[what]
                if state.get(at, own) != own or at in series:
                    sys.exit(f'{what}: the pointer {at:#x} left its own phase')
    if a.what:
        return 0
    if any(times[t] != times['0'] for t in ROWS):
        sys.exit('MOD 1: the types do not share one multiplier')
    rows = [(name, [', '.join(map(str, times[t][i:i + 16])) for i in range(0, 128, 16)])
            for name, t in (('kLfoTimes', 'lfo'), ('kMod1Times', '0'))]
    OUT.write_text(
        '// GENERATED by tools/ndm1_clock_sync_oracle.py from the Stage 4 ARM (OS v1.66) run on unicorn; do\n'
        '// not edit. What the ARM writes beside the pointer to the Master Clock\'s word under MST CLK, for\n'
        '// every byte of RATE: how many times the phase runs in a wrap of it. MOD 1\'s is one for A-PAN,\n'
        '// TREM, WAH and PUMP.\n#pragma once\n\nnamespace nordvst::golden::clock_sync {\n\n'
        + ''.join(f'inline constexpr unsigned {n}[128] = {{\n    ' + ',\n    '.join(r) + '};\n' for n, r in rows)
        + '\n}  // namespace nordvst::golden::clock_sync\n', encoding='utf-8', newline='\n')
    print(OUT)
    return 0


if __name__ == '__main__':
    sys.exit(main())
