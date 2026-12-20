"""TRANSPOSE on the Stage 4 ARM (OS v1.66): which key the layers play, and which one a key-up ends.

Runs nd-matrix-1's settled ARM image on unicorn with its sections enabled (tools/arm_zone_capture.py), sends
real MIDI keys, and edits Edt_Com_kTransposeEnable / kTransposeValue between them through the edit dispatch.
For each key it reads the key KB ZONE tests (0xC00C859C), the key PIANO's layer A is handed (0xC00BC8AC)
and the key word SYNTH's layer A sends its DSP, at OCTAVE 0 and +1. With that layer's
arpeggiator running, the value changed under a held key: the keys of the pool its steps walk ([eng+0x44],
tools/ndm1_arp_oracle.py). Then KB HOLD, set on that layer's own filter (vtable 0xC02BBC04, behind the zone,
the key store and the transposition), and ARP RUN, with keys that share a note or come again. Writes what
was run to tests/golden/transpose_arm.h; nothing else of the firmware is written out.

    uv run --no-project --with unicorn --with capstone python -I -B tools/ndm1_transpose_oracle.py \\
        ND_MATRIX_1 OUT/bank0_CODE.bin OUT/bank0_SRAM.bin CACHE

ND_MATRIX_1 is its checkout, CACHE a snapshot of the booted state (written on the first run).
"""

from __future__ import annotations

import argparse
import sys
from pathlib import Path

ENABLE, VALUE, SYNTH_OCTAVE, ARP_RUN = 0xD8, 0xD9, 0xF5, 0x10D   # Edt_Com_kTranspose*, Edt_Syn_*
ZONE, PIANO_KEY, ARP_KEY = 0xC00C859C, 0xC00BC8AC, 0xC01DCD04
POOL, POOL_COUNT = 0x44, 0x844   # in the arp engine: 16 bytes a key, the key first, then their number
SYNTH_WORD = range(0xC1DCC, 0xC1DCC + 48 * 3)   # 3 words a voice, one a layer (keydown-zones.md s7)
HOLD_KEY_ON, HOLD_SWITCH = 0xC00C6F44, 0xC00C6B64   # the KB HOLD filter's words 2 and 5
HOLD_ON, KBD_HOLD = 0xD, 0x25   # its switch, a byte; the parameter word 5 takes
OUT = Path(__file__).resolve().parent.parent / 'tests' / 'golden' / 'transpose_arm.h'

SET, ON, OFF, HOLD, RUN = range(5)   # the golden's Step::kind, KeyStep::kind

# a scenario: ('set', enable, value), ('on', key), ('off', key)
SCENARIOS = [
    [('on', 60), ('off', 60)],
    [('set', 0, 3), ('on', 60), ('off', 60)],
    *[[('set', 1, v), ('on', 60), ('off', 60)] for v in range(-6, 7)],
    [('on', 60), ('set', 1, 3), ('off', 60)],
    [('set', 1, 3), ('on', 60), ('set', 0, 3), ('off', 60)],
    [('set', 1, 3), ('on', 60), ('set', 1, -2), ('on', 62), ('off', 60), ('off', 62)],
    [('on', 60), ('set', 1, 2), ('on', 58), ('off', 60), ('off', 58)],
    [('on', 60), ('set', 1, 2), ('on', 58), ('off', 58), ('off', 60)],
]

# KB HOLD and RUN, a scenario: (kind, the key or the value), a SET turning TRANSPOSE on
SHARED = [(ON, 60), (SET, 2), (ON, 58)]   # 60 and 58 both on 60
HOLDS = [
    [(HOLD, 1), (ON, 60), (OFF, 60), (ON, 64), (ON, 67), (OFF, 64), (HOLD, 0), (OFF, 67)],
    [(ON, 60), (HOLD, 1), (OFF, 60), (ON, 64), (OFF, 64), (ON, 64), (HOLD, 0), (OFF, 64)],
    # a key held, pressed again with another down
    [(HOLD, 1), (ON, 67), (ON, 60), (OFF, 60), (ON, 60), (OFF, 60), (OFF, 67), (ON, 72)],
    [(HOLD, 1), (ON, 67), (ON, 60), (OFF, 60), (ON, 60), (HOLD, 0), (OFF, 60), (OFF, 67)],
    [(HOLD, 1), (ON, 60), (ON, 67), (OFF, 60), (SET, 2), (ON, 58), (OFF, 58), (OFF, 67), (ON, 72)],
    *[steps for a, b in ((60, 58), (58, 60)) for steps in (
        [(HOLD, 1), *SHARED, (OFF, a), (ON, 70), (OFF, b), (OFF, 70), (ON, 71)],
        [(HOLD, 1), *SHARED, (OFF, a), (OFF, b), (ON, 70)],
        [(HOLD, 1), *SHARED, (OFF, a), (HOLD, 0), (OFF, b)],
        [(HOLD, 1), *SHARED, (ON, 70), (OFF, a), (OFF, 70), (ON, 71), (OFF, b), (OFF, 71), (ON, 72)],
        [(HOLD, 1), *SHARED, (OFF, a), (ON, a), (OFF, a), (OFF, b), (HOLD, 0)],
        # RUN switched under the first key, then the second on its note
        [(ON, 60), (RUN, 1), (RUN, 0), (SET, 2), (ON, 58), (OFF, a), (OFF, b), (ON, 58)],
        [(ON, 60), (RUN, 1), (SET, 2), (ON, 58), (OFF, a), (RUN, 0), (ON, 65), (OFF, b)])],
]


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

    setup = zc.prepare(a.code, a.sram, a.cache)
    emu, rig = setup.emu, setup.rig
    seen: dict[str, list] = {}

    def watch(address, name, read):
        emu.uc.hook_add(emu._u.UC_HOOK_CODE, lambda *_: seen.setdefault(name, []).append(read()), begin=address, end=address)

    watch(ZONE, 'zone', lambda: emu.reg(3))
    watch(PIANO_KEY, 'piano', lambda: emu.read32(emu.reg(2)))
    watch(ARP_KEY, 'arp', lambda: emu.reg(0))
    watch(HOLD_KEY_ON, 'hold', lambda: emu.reg(0))

    def edit(layers, edit_id, value):
        """How many messages each layer sent."""
        sent = []
        for layer in layers:
            during, _, error = aec.apply_value(emu, setup.stores[layer].address, edit_id, value & 0xFFFFFFFF, window=200_000)
            if error:
                sys.exit(f'{edit_id:#x} = {value}: {error}')
            sent.append(len(during))
        return sent

    def played(messages, kind):
        """The notes of layer A's key words of `kind` (0x0B a key-down, 0x08 a key-up) among `messages`."""
        words = [m.word2 for _, m in messages if m.chip == 'PNO' and m.core == 2 and m.dm_word in SYNTH_WORD and m.word2 >> 29 == 0]
        return [60 + ((w >> 16 & 0xFF) ^ 0x80) - 0x80 for w in words if w >> 24 & 0x1F == kind]

    def one(notes):
        if len(set(notes)) > 1:
            sys.exit(f'several notes: {notes}')
        return notes[0] if notes else -1

    def transpose(enable, value):
        edit(range(7), VALUE, value)
        return edit(range(7), ENABLE, enable)

    rows, arps = [], []
    for octave in (0, 1):
        for steps in SCENARIOS:
            setup.reset()
            if octave:
                edit([4], SYNTH_OCTAVE, octave)
            rows.append((SCENARIOS.index(steps), octave, SET, 0, 0, -1, -1, -1))   # as it boots
            for step in steps:
                if step[0] == 'set':
                    transpose(*step[1:])
                    rows.append((SCENARIOS.index(steps), octave, SET, *step[1:], -1, -1, -1))
                    rig.tick(6)
                    continue
                seen.clear()
                down, key = step[0] == 'on', step[1]
                rig.send(kd.note_on(key, 100) if down else kd.note_off(key))
                sent = rig.tick(14)
                rows.append((SCENARIOS.index(steps), octave, ON if down else OFF, key, 0, one(seen['zone']),
                             one(seen.get('piano', [])), one(played(sent, 0x0B if down else 0x08))))
    setup.reset()
    edit([4], ARP_RUN, 1)
    seen.clear()
    for value, down, key in ((3, 1, 60), (-2, 1, 64), (-2, 0, 60), (-2, 0, 64)):
        transpose(1, value)
        rig.send(kd.note_on(key, 100) if down else kd.note_off(key))
        rig.tick(14)
        engine = seen['arp'][0]   # layer A's, the first a key reaches
        keys = [emu.read32(engine + POOL + 16 * k) for k in range(emu.read32(engine + POOL_COUNT))]
        arps.append((value, down, key, (keys + [-1, -1])[:2]))
    engine, hold = seen['arp'][0], seen['hold'][0]

    def switch_hold(on, keys):
        """The filter's switch. Put on with no key down, all it does is its byte."""
        emu.clear_messages()
        if on and not keys:
            emu.uc.mem_write(hold + HOLD_ON, b'\1')
            return
        sp = (emu.reg(13) - 0x800) & ~7   # call_preserving's
        emu.write32(aec.SCRATCH, KBD_HOLD)
        emu.write32(sp, 0)
        emu.write32(sp + 4, aec.SCRATCH + 8)
        ast.call_preserving(emu, HOLD_SWITCH, hold, 0, aec.SCRATCH, on)

    holds = []
    for scenario, steps in enumerate(HOLDS):
        setup.reset()
        keys = set()
        for kind, a in steps:
            sent = []
            if kind == SET:
                if transpose(1, a)[4] == 0:   # after word 5 is called, an edit reaches nothing
                    sys.exit(f'{steps}: TRANSPOSE not taken')
            elif kind == HOLD:
                switch_hold(a, keys)
                sent = [(0, m) for m in emu.messages]
            elif kind == RUN:
                edit([4], ARP_RUN, a)
            else:
                rig.send(kd.note_on(a, 100) if kind == ON else kd.note_off(a))
                (keys.add if kind == ON else keys.discard)(a)
            sent += rig.tick(14)
            pool = sorted(emu.read32(engine + POOL + 16 * k) for k in range(emu.read32(engine + POOL_COUNT)))
            ups = played(sent, 0x08)
            if max(len(ups), len(pool)) > 3:
                sys.exit(f'{steps}: {ups}, {pool}')
            holds.append((scenario, kind, a, one(played(sent, 0x0B)), (ups + [-1] * 3)[:3], (pool + [-1] * 3)[:3]))
    OUT.write_text(
        '// GENERATED by tools/ndm1_transpose_oracle.py from the Stage 4 ARM (OS v1.66) run on unicorn; do\n'
        '// not edit. TRANSPOSE: the scenario, SYNTH A\'s OCTAVE, then a step: 0 sets the switch `a` and the\n'
        '// value `b` (a scenario\'s first: as it boots), 1 a key `a` down, 2 up. Then the key KB ZONE tests,\n'
        '// the one PIANO A is handed (key-downs alone are read) and the note SYNTH A starts or ends; -1 none.\n'
        '#pragma once\n\nnamespace nordvst::golden::transpose {\n\n'
        'struct Step {\n    int scenario, octave, kind, a, b, zone, piano, synth;\n};\ninline constexpr Step kSteps[] = {\n'
        + ''.join(f'    {{{", ".join(map(str, r))}}},\n' for r in rows)
        + '};\n\n// SYNTH A\'s arpeggiator running, TRANSPOSE on at `value`, then `key` down or up: the keys its steps\n'
        '// walk after it, -1 none.\n'
        'struct Arp {\n    int value, down, key, pool[2];\n};\ninline constexpr Arp kArps[] = {\n'
        + ''.join(f'    {{{v}, {d}, {k}, {{{p[0]}, {p[1]}}}}},\n' for v, d, k, p in arps)
        + '};\n\n// KB HOLD and RUN on SYNTH A: the scenario, then a step: 0 TRANSPOSE on at `a`, 1 a key `a` down, 2 up,\n'
        '// 3 KB HOLD on or off, 4 RUN on or off. Then the note a voice starts, the note of each voice released\n'
        '// (RUN\'s all-notes-off is no key word: not listed) and the arpeggiator\'s keys, -1 none.\n'
        'struct KeyStep {\n    int scenario, kind, a, on, off[3], pool[3];\n};\ninline constexpr KeyStep kKeySteps[] = {\n'
        + ''.join(f'    {{{", ".join(map(str, r[:4]))}, {{{", ".join(map(str, r[4]))}}}, {{{", ".join(map(str, r[5]))}}}}},\n' for r in holds)
        + '};\n\n}  // namespace nordvst::golden::transpose\n', encoding='utf-8', newline='\n')
    print(OUT, f'{len(rows)} and {len(holds)} rows')
    return 0


if __name__ == '__main__':
    sys.exit(main())
