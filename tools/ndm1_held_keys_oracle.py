"""Keys the Stage 4 ARM (OS v1.66) holds on a SYNTH layer: MONO and LEGATO's priorities with the pedal, and a layer
put out while a key, the pedal, KB HOLD or the arpeggiator holds its notes.

Runs nd-matrix-1's settled ARM image on unicorn with its sections enabled (tools/arm_zone_capture.py), sends real
MIDI keys and CC 64 and reads the key words SYNTH's layer A sends its DSP (DM 0xC1DCC.., 3 words a voice, one a
layer: flags 0x0B a key-down, 0x08 a key-up). Writes tests/golden/held_keys_arm.h: what was run, and after each step
the note that sounds, and the key whose velocity it plays at.

- MONO and LEGATO (Edt_Syn_kVoiceMode 1, 2) under LAST, LO and HI (kVoicePrio 0, 1, 2). The mode speaks only from a
  Q16.16 cell (nd-matrix-1 synth-knob-laws.md) and the priority only from a plain integer (VERIFIED run: 1 << 16 and
  2 << 16 leave LAST's order). Two voices sound, the second (low byte 0x21) on the first note: the first is read.
  Each key has its own velocity, so a word tells whose it carries.
- A layer, then the section, put out and lit again: the program's section table and the layer-enable handlers, as a
  press of the ON key leaves them (nd-matrix-1 arm_zones.py). KB HOLD is set on the layer's own filter, as
  tools/ndm1_transpose_oracle.py does. Checked here: the switch itself sends the DSPs nothing.

    uv run --no-project --with unicorn --with capstone python -I -B tools/ndm1_held_keys_oracle.py \\
        ND_MATRIX_1 OUT/bank0_CODE.bin OUT/bank0_SRAM.bin CACHE

ND_MATRIX_1 is its checkout (only read), CACHE a snapshot of the booted state (written on the first run).
"""

from __future__ import annotations

import argparse
import sys
from pathlib import Path

VOICE_MODE, VOICE_PRIO, ARP_RUN = 0x101, 0x102, 0x10D   # Edt_Syn_*
SYNTH_WORD = range(0xC1DCC, 0xC1DCC + 48 * 3)   # 3 words a voice, one a layer (nd-matrix-1 keydown-zones.md s7)
SECOND_VOICE = 0x21
ARP_KEY = 0xC01DCD04              # the arp engine's key-on
POOL, POOL_COUNT = 0x44, 0x844    # in it: 16 bytes a key, the key first, then their number
HOLD_KEY_ON, HOLD_SWITCH = 0xC00C6F44, 0xC00C6B64   # the KB HOLD filter's words 2 and 5
HOLD_ON, KBD_HOLD = 0xD, 0x25     # its switch, a byte; the parameter word 5 takes
OUT = Path(__file__).resolve().parent.parent / 'tests' / 'golden' / 'held_keys_arm.h'

# '+60' a key down, '-60' up, 'P' the pedal down, 'p' up
MONO = ['+60 +64 +55 -55 -64 -60', '+60 +55 +64 -60 -64 -55', '+64 +60 +55 -55 -60 -64', '+55 +60 +64 -64 -60 -55',
        '+60 +67 +64 -64 -60 -67', '+60 P -60 +64 -64 +55 -55 +67 -67 p', '+60 P -60 +64 p -64', '+60 P -60 +55 p -55',
        '+60 P +64 -64 p -60', '+60 P +55 -55 p -60', 'P +60 +64 -60 -64 +62 p -62', '+60 +64 P -64 -60 +60 p -60',
        'P +64 -64 +60 -60 +67 p -67', 'P +60 -60 +55 -55 p', 'P +55 -55 +60 -60 p', '+60 P +64 -64 p +67 -67 -60',
        '+60 P +55 -55 p +52 -52 -60',
        # three to six keys, struck and released in drawn orders, two in five with the pedal; from four keys up, only
        # those where the order of the presses and the rule of LAST (key_state.h) part
        '+64 +52 +60 -52 +52 -52 -60 -64', '+58 +52 +67 -52 -67 -58', '+55 +64 +58 -58 -55 -64',
        '+52 +58 +60 -58 P -60 p +60 -52 -60', '+60 +55 +52 -60 P -52 -55 p', '+60 +55 +58 +64 -58 -64 -60 -55',
        '+55 +52 +60 +67 -60 -67 -55 +67 -52 -67', '+64 +52 +60 +55 -60 -55 -64 -52',
        '+60 +55 +58 +52 P -52 -55 p +55 -55 -58 -60', '+60 +55 +52 P +58 p -58 -52 -55 -60 +58 -58',
        '+58 +64 +52 +60 +55 -55 -60 -58 -64 -52', '+60 +64 +58 +55 +67 -67 -55 -60 -58 -64 +60 -60',
        '+60 +52 +58 +64 +55 -55 -64 -58 -60 -52', '+60 +67 +55 +64 P +52 -64 p -52 -67 -60 +60 -60 -55',
        '+60 +52 +64 +55 P -55 -64 p +55 -55 +58 -58 -52 -60',
        '+60 +58 +55 +64 +52 -64 -52 -60 -55 +60 +67 -67 -58 -60',
        '+67 +64 +60 +55 +58 -64 +64 -58 -64 +52 -67 -52 -60 -55',
        '+64 +60 +55 +52 +58 +67 -58 -52 -67 -64 +58 -55 -60 -58',
        '+67 +60 +52 +55 +58 P -58 -55 +64 p -64 -52 -60 -67',
        '+60 +55 +64 +58 +67 P +52 -67 p -52 -58 -64 +58 -60 -55 -58']
# 'L' layer A out, 'S' the section out, 'l' both lit; 'H' KB HOLD on, 'h' off; 'R' RUN on
LAYER = ['+60 {} -60 +64 -64 l +62 -62', '+60 {} l -60', '+60 P -60 {} +64 -64 p', 'H +60 -60 {} +64 -64 l +62 -62 h',
         'H +60 -60 {} h', 'H +60 {} -60 l h', 'R +60 {} -60', 'R H +60 -60 {} l h']


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawTextHelpFormatter)
    for name in ('ndm1', 'code', 'sram', 'cache'):
        ap.add_argument(name, type=Path)
    a = ap.parse_args()
    sys.path.insert(0, str(a.ndm1 / 'tools'))
    import arm_edit_capture as aec
    import arm_keydown as kd
    import arm_steady as ast
    import arm_zone_capture as zc
    import arm_zones as az

    setup = zc.prepare(a.code, a.sram, a.cache)
    emu, rig = setup.emu, setup.rig
    seen: dict[str, int] = {}
    for name, address in (('hold', HOLD_KEY_ON), ('arp', ARP_KEY)):
        emu.uc.hook_add(emu._u.UC_HOOK_CODE, lambda *_, n=name: seen.setdefault(n, emu.reg(0)), begin=address, end=address)

    def edit(edit_id, value):
        _, _, error = aec.apply_value(emu, setup.stores[4].address, edit_id, value, window=200_000)
        if error:
            sys.exit(f'{edit_id:#x} = {value}: {error}')

    def switch(enable, mask):
        """SYNTH's ON and its layers' as the program holds them, and the layers' own handlers run."""
        base = az.setup_object(emu) + az.SECTION_VIEW + az.SECTION_STRIDE * az.SECTIONS['synth']
        for table in (0, az.SECTION_SCENE_A - az.SECTION_VIEW):
            emu.write32(base + table, enable)
            emu.write32(base + table + 4, mask)
        for layer in (4, 5, 6):
            az.refresh_zone(emu, setup.stores[layer], layer)
        if emu.messages:
            sys.exit('the layer switch speaks to a DSP')

    def hold(on, keys):
        if on and not keys:   # with no key down all the switch does is its byte
            emu.uc.mem_write(seen['hold'] + HOLD_ON, b'\1')
            return []
        sp = (emu.reg(13) - 0x800) & ~7   # call_preserving's
        emu.write32(aec.SCRATCH, KBD_HOLD)
        emu.write32(sp, 0)
        emu.write32(sp + 4, aec.SCRATCH + 8)
        ast.call_preserving(emu, HOLD_SWITCH, seen['hold'], 0, aec.SCRATCH, on)
        return [(0, m) for m in emu.messages]

    def run(steps):
        """A row a step: what it is, its key, the note of layer A's first voice after it, the key of its velocity."""
        keys, note, by = set(), -1, -1
        for s in steps.split():
            emu.clear_messages()
            kind, key, sent = s[0], int(s[1:] or 0), []
            if kind in '+-':
                rig.send(kd.note_on(key, key + 40) if kind == '+' else kd.note_off(key))
                (keys.add if kind == '+' else keys.discard)(key)
            elif kind in 'Pp':
                rig.send(bytes([0xB0, 64, 127 if kind == 'P' else 0]))
            elif kind in 'LSl':
                switch(*{'L': (1, 6), 'S': (0, 7), 'l': (1, 7)}[kind])
            elif kind in 'Hh':
                sent = hold(int(kind == 'H'), keys)
            else:
                edit(ARP_RUN, 1)
            for _, m in sent + rig.tick(14):
                if m.chip != 'PNO' or m.core != 2 or m.dm_word not in SYNTH_WORD or m.word2 >> 29 or m.word2 & 0xFF == SECOND_VOICE:
                    continue
                flags, of, velocity = m.word2 >> 24, 60 + ((m.word2 >> 16 & 0xFF) ^ 0x80) - 0x80, m.word2 >> 8 & 0xFF
                if flags not in (0x0B, 0x08):
                    sys.exit(f'{steps}: flags {flags:#x}')
                if flags == 0x0B:
                    nearest = min(velocities, key=lambda v: abs(v - velocity))
                    if abs(nearest - velocity) > 1:   # a key struck again under the pedal comes 1 up
                        sys.exit(f'{steps} at {s}: velocity byte {velocity:#x} on {of}')
                    note, by = of, velocities[nearest]
                elif of == note:
                    note = by = -1
            yield ord(kind), key, note, by

    setup.keep({4})   # layer A alone
    setup.freeze()
    velocities = {}   # a word's velocity byte, the key it was struck at
    for key in sorted({int(s[1:]) for steps in MONO for s in steps.split() if s[1:]}):
        setup.reset()
        rig.send(kd.note_on(key, key + 40))
        word = next(m.word2 for _, m in rig.tick(14) if m.chip == 'PNO' and m.core == 2 and m.dm_word in SYNTH_WORD)
        if velocities.setdefault(word >> 8 & 0xFF, key) != key:
            sys.exit(f'{key}: another key\'s velocity')
    mono = []
    for mode in (1, 2):
        for priority in (0, 1, 2):
            for n, steps in enumerate(MONO):
                setup.reset()
                edit(VOICE_MODE, mode << 16)
                edit(VOICE_PRIO, priority)
                rig.tick(3)
                mono += [(n, mode, priority, *r) for r in run(steps)]
    layer = []
    setup.fresh()
    rig.send(kd.note_on(60, 100))   # layer A's filter and engine, the first a key reaches
    seen.clear()
    rig.tick(14)
    for n, steps in enumerate(s.format(out) for out in 'LS' for s in LAYER):
        setup.reset()
        for r in run(steps):
            pool = [emu.read32(seen['arp'] + POOL + 16 * k) for k in range(emu.read32(seen['arp'] + POOL_COUNT))]
            if len(pool) > 1:
                sys.exit(f'{steps}: {pool}')
            layer.append((n, *r, *(pool or [-1])))
    table = lambda rows: ''.join(f'    {{{", ".join(map(str, r))}}},\n' for r in rows)
    OUT.write_text(
        '// GENERATED by tools/ndm1_held_keys_oracle.py from the Stage 4 ARM (OS v1.66) run on unicorn; do not\n'
        '// edit. Keys held on SYNTH\'s layer A. A step `kind`: \'+\' `key` down, \'-\' up, \'P\' the pedal down, \'p\' up,\n'
        '// \'L\' the layer put out, \'S\' the section, \'l\' both lit, \'H\' KB HOLD on, \'h\' off, \'R\' RUN on. Then the note\n'
        '// sounding after it and the key whose velocity it plays at, -1 none.\n'
        '#pragma once\n\nnamespace nordvst::golden::held_keys {\n\n'
        '// MONO (mode 1) and LEGATO (2) under LAST, LO and HI (priority 0, 1, 2)\n'
        'struct MonoStep {\n    int scenario, mode, priority, kind, key, note, velocity;\n};\ninline constexpr MonoStep kMono[] = {\n'
        + table(mono)
        + '};\n\n// the layer put out; `pool` the key the arpeggiator walks, -1 none\n'
        'struct LayerStep {\n    int scenario, kind, key, note, velocity, pool;\n};\ninline constexpr LayerStep kLayer[] = {\n'
        + table(layer) + '};\n\n}  // namespace nordvst::golden::held_keys\n', encoding='utf-8', newline='\n')
    print(OUT, f'{len(mono)} and {len(layer)} rows')
    return 0


if __name__ == '__main__':
    sys.exit(main())
