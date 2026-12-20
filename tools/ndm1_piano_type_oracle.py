"""PIANO SELECT's TYPE key on the Stage 4 ARM (OS v1.66): which type it goes to, and which piano of it.

Boots nd-matrix-1's screen session (tools/arm_screens.py: the panels, the EEPROMs and the key matrix), puts
names in the cells of the piano list (6 types x 20 pianos x 4 sizes, its docs/research/arm-oled-render.md
16.1) and has the firmware rebuild its view of them, then works the real controls: TYPE, PIANO's layer
buttons A and B, and MODEL's dial. Read after each step: the focused layer's type and piano (Edt_Pno_kBank,
Edt_Pno_kEntry). The dial speeds up, so the golden has the piano it landed on, not the detents. (The panel's
setter on Edt_Pno_kEntry does not stand in for it: what it puts is remembered only when TYPE leaves it.)
No piano sound is loaded: the list is all these controls read. Writes the steps to
tests/golden/piano_type_arm.h; nothing else of the firmware is written out.

    uv run --no-project --with unicorn --with capstone python -I -B tools/ndm1_piano_type_oracle.py \\
        ND_MATRIX_1 OUT/bank0_CODE.bin OUT/bank0_SRAM.bin CACHE

ND_MATRIX_1 is its checkout, CACHE a snapshot of the booted state (written on the first run).
"""

from __future__ import annotations

import argparse
import sys
from pathlib import Path

OUT = Path(__file__).resolve().parent.parent / 'tests' / 'golden' / 'piano_type_arm.h'

BANK, ENTRY, LAYERS_ON = 0x153, 0x154, 0xB4   # Edt_Pno_kBank, Edt_Pno_kEntry, Edt_PnoCom_kLayerEnablePno_I
SETTER, PANEL_RANGE, UI = 0xC003B590, 0xC0542638, 0x90DF97C0   # (store, range, &{id, index}, value)
VIEW, REBUILD, CELLS, CELL = 0x90E2FC60, 0xC00ED3B4, 0x90E304B0, 0x40
KEYS = {'type': (0x40, 0, 7), 'a': (0x02, 0, 3), 'b': (0x01, 0, 2)}   # strobe, port, bit: found by a sweep of the matrix

LIBRARY = (4, 3, 5, 0, 2, 2)   # pianos of each type, in the firmware's order; CLAV has none
PRESS, MODEL, LAYER = range(3)   # MODEL's argument here: detents
SCENARIOS = [
    # MODEL, then TYPE round twice: each type at its last piano, or its first
    [(MODEL, 3), (PRESS,), (MODEL, 2), (PRESS,), (MODEL, 2), *[(PRESS,)] * 8],
    # the two layers share what is remembered, as soon as a piano is chosen
    [(PRESS,), (MODEL, 2), (LAYER, 1), (PRESS,), (PRESS,), (MODEL, 1), (LAYER, 0), (PRESS,)],
    # TYPE remembers the piano it leaves; a layer put in focus does not
    [(MODEL, 2), (LAYER, 1), *[(PRESS,)] * 5],
    [(MODEL, 2), (PRESS,), (LAYER, 1), (LAYER, 0), *[(PRESS,)] * 4],
]
# then TYPE with one type in the list, and with no piano at all


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawTextHelpFormatter)
    for name in ('ndm1', 'code', 'sram', 'cache'):
        ap.add_argument(name, type=Path)
    a = ap.parse_args()
    sys.path.insert(0, str(a.ndm1 / 'tools'))
    import arm_edit_capture as aec
    import arm_keys as ak
    import arm_screens as sc
    import arm_steady as st

    def port_byte(self, port):
        # a held key reads 1 (its docs/research/firmware-gesture-timings.md 4); the encoders idle high
        value = 0xFF if self.strobe == ak.ENCODER_STROBE else 0
        for strobe, p, bit in self.held:
            if strobe == self.strobe and p == port:
                value ^= 1 << bit
        return value

    ak.KeyMatrix.port_byte = port_byte
    session = sc.Session(a.code, a.sram)
    if not a.cache.exists():
        session.boot()
        session.run(100)
        a.cache.write_bytes(session.state_bytes())
    emu = session.emu

    def call(function, *args):
        saved = emu.reg(13)
        emu.set_reg(13, saved - 0x3000)
        try:
            st.call_preserving(emu, function, *args)
        finally:
            emu.set_reg(13, saved)

    def edit(ident, value):
        at = emu.reg(13) - 0x2000
        emu.write32(at, ident)
        emu.write32(at + 4, 0)
        call(SETTER, emu.read32(UI + 0x138), PANEL_RANGE, at, value)
        session.run(100)

    def library(counts):
        for kind in range(6):
            for n in range(20):
                cell = CELLS + (kind * 20 + n) * 4 * CELL
                if (emu.read32(cell), emu.read32(cell + 4)) != (kind, n):
                    sys.exit(f'no piano cell at {cell:#x}')
                there = n < counts[kind]
                emu.uc.mem_write(cell + 0x10, bytes([not there]) + f'{kind} {n}'.encode().ljust(0x1F, bytes(1)))
        call(REBUILD, VIEW, 0)
        session.run(50)

    def layer_value(layer, ident):
        table = emu.read32(emu.read32(emu.read32(stores[layer] + aec.PARENT_OFFSET) + aec.TABLE_OFFSET))
        return emu.read32(emu.read32(emu.read32(table + 4 * ident)))

    def press(key):
        session.press([KEYS[key]], hold=100, after=250)

    rows = []
    for counts, steps in [*[(LIBRARY, s) for s in SCENARIOS], ((2, 0, 0, 0, 0, 0), [(MODEL, 3), (PRESS,)]), ((0,) * 6, [(PRESS,)])]:
        session.load_state(a.cache.read_bytes())
        session.run(300)
        stores = {s.layer - 2: s.address for s in aec.first_store_per_layer(aec.find_stores(emu)) if s.kind == 'piano'}
        library(counts)
        edit(LAYERS_ON, 3)
        focus, out = 0, []
        for op, *arg in steps:
            if op == MODEL:
                session.turn(0, arg[0], after=300)
                arg = [layer_value(focus, ENTRY)]
            elif op == LAYER:
                focus = arg[0]
                press('ab'[focus])
            else:
                press('type')
            out.append((op, arg[0] if arg else 0, layer_value(focus, BANK), layer_value(focus, ENTRY)))
            print(out[-1], flush=True)
        rows.append((counts, out))

    text = ['// Written by tools/ndm1_piano_type_oracle.py from the Stage 4 ARM (OS v1.66): do not edit.',
            '// A scenario: the pianos of each type in the list, and the steps from layer A on type 0, piano 0:',
            '// {step (0 TYPE pressed, 1 MODEL to piano `arg`, 2 layer `arg` in focus), arg, then the focused',
            "// layer's type and piano}.", '#pragma once', '#include <vector>', '',
            'struct PianoTypeStep { int step, arg, type, piano; };',
            'struct PianoTypeScenario { int pianos[6]; std::vector<PianoTypeStep> steps; };',
            'inline const std::vector<PianoTypeScenario> kPianoTypeArm{']
    for counts, out in rows:
        text.append('    {{%s}, {%s}},' % (', '.join(map(str, counts)), ', '.join('{%d, %d, %d, %d}' % o for o in out)))
    OUT.write_text('\n'.join([*text, '};', '']), encoding='utf-8', newline='\n')
    print(sum(len(o) for _, o in rows), 'steps')
    return 0


if __name__ == '__main__':
    sys.exit(main())
