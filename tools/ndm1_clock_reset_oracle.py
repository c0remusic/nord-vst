"""Keyboard Sync (KBS) on the Stage 4 ARM (OS v1.66): when a key restarts the Master Clock.

Runs nd-matrix-1's settled ARM image on unicorn. For each value of Edt_Com_kMasterClockKbdSync it calls
the clock's parameter setter 0xC023D488, places the position some way from where every key went up
([clock+0xFC], stored by the last key-up) and calls the reset 0xC023CB40, as the layers' first-key listeners
do (0xC01215C0 for SYNTH). Once with the clock its own, once locked to a MIDI clock that runs
([clock+0xD8]+0x5A and +0x58), once to one that stopped. Writes what was run to
tests/golden/clock_reset_arm.h; nothing else of the firmware is written out.

Then a SYNTH layer's first key itself, through its listener 0xC01215C0, with the layer's arpeggiator on
MST CLK or not (the wiring 0xC02421FC, which the Glue's case 0xC011DE28 calls, puts the pattern player on the
Master Clock's list or on the layer's own clock's), KB SYNC on or off and KBS Off or On, a step sounding: which
clock restarts, and whether the step is let go.

    uv run --no-project --with unicorn --with capstone python -I -B tools/ndm1_clock_reset_oracle.py \\
        ND_MATRIX_1 OUT/bank0_CODE.bin OUT/bank0_SRAM.bin CACHE

ND_MATRIX_1 is its checkout, CACHE a snapshot of the booted state (written on the first run).
"""

from __future__ import annotations

import argparse
import sys
from pathlib import Path

SETTER, RESET = 0xC023D488, 0xC023CB40
KBD_SYNC = 0x97   # Edt_Com_kMasterClockKbdSync
SCRATCH = 0x98000000
LIFTED = 0x300000
FIRST_KEY, FIRST_KEY_VTABLE = 0xC01215C0, 0xC02BCA94   # its object: +4 layer, +8 group, +0x2C on the clock, +0x2D KB SYNC
WIRE = 0xC02421FC                                      # of group [+0x3C + 4 layer]: 1 off MST CLK
GROUPS = 0xC059B340
OUT = Path(__file__).resolve().parent.parent / 'tests' / 'golden' / 'clock_reset_arm.h'


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawTextHelpFormatter)
    for name in ('ndm1', 'code', 'sram', 'cache'):
        ap.add_argument(name, type=Path)
    a = ap.parse_args()
    sys.path.insert(0, str(a.ndm1 / 'tools'))
    import arm_steady as ast
    import fx_clients as fc

    emu, blob = fc.fx_snapshot(a.code, a.sram, a.cache)
    # the clock: the one object whose second vtable starts with the reset, 0xD0 into it
    image = emu.read_bytes(0xC0000000, 0x800000)
    tables = [0xC0000000 + i for i in range(0, len(image), 4) if image[i:i + 4] == RESET.to_bytes(4, 'little')]
    clocks = [at - 0xD0 for t in tables for at in fc.scan_word(emu, t)]
    if len(clocks) != 1:
        sys.exit(f'{len(clocks)} clocks')
    clock = clocks[0]
    position, sync = emu.read32(clock + 0xE8) + 0x1C, emu.read32(clock + 0xD8)

    rows = []
    for external, running in ((0, 0), (1, 1), (1, 0)):
        for value in range(3):
            for moved in (0, 1, 0x7FFFF, 0x80000, 0x80001, 0x200000, -0x7FFFF, -0x80000, -0x200000):
                ast.restore(emu, blob)
                emu.install_dsp_ports()
                emu.write32(SCRATCH, KBD_SYNC)
                emu.write32((emu.reg(13) - 0x800) & ~7, value)   # the setter's fifth argument
                ast.call_preserving(emu, SETTER, clock, 0, 0, SCRATCH)
                emu.write_bytes(sync + 0x5A, bytes([external]))
                emu.write_bytes(sync + 0x58, bytes([running]))
                emu.write32(clock + 0xFC, LIFTED)
                emu.write32(position, LIFTED + moved)
                ast.call_preserving(emu, RESET, clock + 0xD0)
                now = emu.read32(position)
                if now not in (0, LIFTED + moved):
                    sys.exit(f'position {now:#x}')
                rows.append((value, external, running, moved, int(now == 0)))
    # layer A of the first group: its first key, with a step of its pattern sounding
    group = emu.read32(GROUPS)
    own, pattern = emu.read32(group + 8), emu.read32(group + 0x20)
    listeners = [at for at in fc.scan_word(emu, FIRST_KEY_VTABLE) if emu.read32(at + 4) == 0 and emu.read32(at + 8) == 0]
    if len(listeners) != 1 or emu.read32(group + 4) != clock + 0xD0:
        sys.exit(f'{len(listeners)} listeners')
    firsts = []
    for mst in (0, 1):
        for kb_sync in (0, 1):
            for kbs in (0, 2):
                ast.restore(emu, blob)
                emu.install_dsp_ports()
                emu.write32(clock + 0x100, kbs)
                emu.write32(position, LIFTED)
                emu.write32(group + 0x3C, 1 - mst)
                ast.call_preserving(emu, WIRE, group)
                emu.write_bytes(listeners[0] + 0x2C, bytes([mst, kb_sync]))
                emu.write_bytes(own + 0x1D, bytes([kb_sync]))   # the Glue's case 0xC011C1EC
                emu.write32(own + 0x40, 0)
                emu.write32(group + 0x50, 0)
                emu.write_bytes(pattern + 0xBC, b'\1')
                ast.call_preserving(emu, FIRST_KEY, listeners[0], 1)
                firsts.append((mst, kb_sync, kbs, int(emu.read32(position) == 0), int(emu.read32(own + 0x40) == 1),
                               int(emu.read_bytes(pattern + 0xBC, 1)[0] == 0)))
    OUT.write_text(
        '// GENERATED by tools/ndm1_clock_reset_oracle.py from the Stage 4 ARM (OS v1.66) run on unicorn; do\n'
        '// not edit. Whether a first key puts the Master Clock\'s position at 0: the stored value of Keyboard\n'
        '// Sync, the clock locked to a MIDI clock, that clock running, the position less the one where every\n'
        '// key went up (0x80000 a quarter note), and the answer.\n#pragma once\n\n'
        'namespace nordvst::golden::clock_reset {\n\n'
        'struct Row {\n    int value, external, running, moved, restarted;\n};\ninline constexpr Row kRows[] = {\n'
        + ''.join(f'    {{{", ".join(map(str, r))}}},\n' for r in rows)
        + '};\n\n// A layer\'s first key: its arpeggiator on MST CLK, its KB SYNC, the stored Keyboard Sync; then whether\n'
        '// the Master Clock restarts, the layer\'s own clock does, and the sounding step is let go.\n'
        'struct FirstKey {\n    int mst, kbSync, kbs, master, own, released;\n};\ninline constexpr FirstKey kFirstKeys[] = {\n'
        + ''.join(f'    {{{", ".join(map(str, r))}}},\n' for r in firsts)
        + '};\n\n}  // namespace nordvst::golden::clock_reset\n', encoding='utf-8', newline='\n')
    print(OUT, f'{len(rows)} rows, {sum(r[-1] for r in rows)} restarts')
    return 0


if __name__ == '__main__':
    sys.exit(main())
