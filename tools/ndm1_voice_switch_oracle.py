"""VOICE switched under held keys on the Stage 4 ARM (OS v1.66): which keys of SYNTH A sound after each step.

As tools/ndm1_held_keys_oracle.py: nd-matrix-1's settled ARM image on unicorn, real MIDI keys and CC 64, the key
words SYNTH's layer A sends its DSP, its first voice alone. Edt_Syn_kVoiceMode goes in as Q16.16, the unit it
speaks from. A key sounds from its on-word to its off-word. Writes tests/golden/voice_switch_arm.h.

Not written: a key struck after the switch while a voice of POLY is still held. The ARM then starts no voice for it
(under LO and HI, one that outranks them also ends them), which the plugin does not follow: it plays the key.

    uv run --no-project --with unicorn --with capstone python -I -B tools/ndm1_voice_switch_oracle.py \\
        ND_MATRIX_1 OUT/bank0_CODE.bin OUT/bank0_SRAM.bin CACHE

ND_MATRIX_1 is its checkout (only read), CACHE a snapshot of the booted state (written on the first run).
"""

from __future__ import annotations

import argparse
import sys
from pathlib import Path

VOICE, PRIO = 0x101, 0x102   # Edt_Syn_kVoiceMode (POLY, MONO, LEGATO), kVoicePrio (LAST, LO, HI)
SYNTH_WORD = range(0xC1DCC, 0xC1DCC + 48 * 3)   # 3 words a voice, one a layer (nd-matrix-1 keydown-zones.md s7)
SECOND_VOICE = 0x21
OUT = Path(__file__).resolve().parent.parent / 'tests' / 'golden' / 'voice_switch_arm.h'

# '+60' a key down, '-60' up, 'P' the pedal down, 'p' up, 'V1' VOICE to MONO, 'O2' its priority to HI; {} MONO or LEGATO, [] the other
FROM_POLY = ['+60 +64 {} -60 -64', '+60 +64 {} -64 -60', '+60 +64 +67 {} -60 -67 -64', '+60 +64 +67 {} -64 -67 -60',
             '+60 +64 +67 {} -67 -64 -60', '+60 +64 {} V0 -60 -64', '+60 +64 P -60 {} p -64', '+60 +64 P -64 {} p -60',
             '+60 +64 {} P -60 p -64', '+60 +64 {} P -64 p -60']
FROM_MONO = ['+60 +64 V0 -64 -60', '+60 +64 V0 -60 -64', '+60 +64 V0 {} -64 -60', '+60 +64 V0 {} -60 -64',
             '+60 +64 O0 -64 -60', '+60 +64 O1 -64 -60', '+60 +64 O2 -64 -60', '+60 +64 O1 -60 -64', '+60 +64 O2 -60 -64',
             '+60 +64 [] -64 -60', '+60 +64 [] -60 -64', '+60 +64 [] {} -64 -60', '+60 +64 [] {} -60 -64',
             '+60 +64 V0 O0 {} -64 -60', '+60 +64 V0 O0 {} -60 -64', '+60 +64 V0 O1 {} -64 -60', '+60 +64 V0 O1 {} -60 -64',
             '+60 +64 V0 O2 {} -64 -60', '+60 +64 V0 O2 {} -60 -64',
             '+60 +64 P [] -64 p -60', '+60 +64 P [] -60 p -64', '+60 +64 P O1 -64 p -60', '+60 +64 P O1 -60 p -64',
             '+60 +64 P O2 -64 p -60', '+60 +64 P O2 -60 p -64', '+60 +64 P V0 {} -64 p -60', '+60 +64 P V0 {} -60 p -64',
             '+60 +67 +64 O1 -64 -67 -60', '+60 +67 +64 O1 -64 -60 -67', '+67 +60 +64 O2 -64 -67 -60', '+67 +60 +64 O2 -64 -60 -67',
             '+60 +67 +64 V0 O1 {} -64 -60 -67', '+67 +60 +64 V0 O2 {} -64 -67 -60',
             '+60 +67 +64 +62 O1 -62 -64 -60 -67']


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawTextHelpFormatter)
    for name in ('ndm1', 'code', 'sram', 'cache'):
        ap.add_argument(name, type=Path)
    a = ap.parse_args()
    sys.path.insert(0, str(a.ndm1 / 'tools'))
    import arm_edit_capture as aec
    import arm_keydown as kd
    import arm_zone_capture as zc
    s = zc.prepare(a.code, a.sram, a.cache)

    def edit(param, value):
        error = aec.apply_value(s.emu, s.stores[4].address, param, value, window=200_000)[2]   # SYNTH A
        assert not error, error

    lines, n = [], 0
    for phrases, start in ((FROM_POLY, 0), (FROM_MONO, 1), (FROM_MONO, 2)):
        for to in ((1, 2) if start == 0 else (start,)):
            for prio in (0, 1, 2):
                for phrase in phrases:
                    s.reset()
                    edit(VOICE, start << 16)
                    edit(PRIO, prio)
                    s.rig.tick(14)
                    sounding = set()
                    for step in phrase.format(f'V{to}').replace('[]', f'V{3 - to}').split():
                        kind, value = step[0], int(step[1:] or 0)
                        if kind in 'VO':
                            edit(*((VOICE, value << 16) if kind == 'V' else (PRIO, value)))
                        else:
                            s.rig.send({'+': kd.note_on(value, 100), '-': kd.note_off(value), 'P': bytes([0xB0, 64, 127]),
                                        'p': bytes([0xB0, 64, 0])}[kind])
                        for _, m in s.rig.tick(14):
                            if m.chip != 'PNO' or m.core != 2 or m.dm_word not in SYNTH_WORD or m.word2 >> 29 or m.word2 & 0xFF == SECOND_VOICE:
                                continue
                            assert kind not in 'VO', 'the switch itself starts and ends nothing'
                            key, flags = 60 + ((m.word2 >> 16 & 0xFF) ^ 0x80) - 0x80, m.word2 >> 24
                            assert flags in (0x0B, 0x08), hex(flags)
                            if flags == 0x0B and m.word2 & 0x40:   # the voice MONO has goes to this key
                                sounding.clear()
                            (sounding.add if flags == 0x0B else sounding.discard)(key)
                        keys = (sorted(sounding) + [-1] * 3)[:3]
                        lines.append(f"    {{{n}, {start}, {prio}, '{kind}', {value}, {{{', '.join(map(str, keys))}}}}},")
                    assert not sounding, phrase
                    n += 1
    OUT.write_text(
        '// GENERATED by tools/ndm1_voice_switch_oracle.py from the Stage 4 ARM (OS v1.66) run on unicorn; do\n'
        '// not edit by hand.\n#pragma once\n\nnamespace nordvst::golden::voice_switch {\n\n'
        "// `voice` (POLY, MONO, LEGATO) and `prio` (LAST, LO, HI) as a scenario starts. `kind` '+' key `value` down, '-'\n"
        "// up, 'P' the pedal down, 'p' up, 'V' VOICE to `value`, 'O' its priority; then the keys sounding, -1 for none.\n"
        'struct Step {\n    int scenario, voice, prio;\n    char kind;\n    int value;\n    int sounding[3];\n};\n'
        'inline constexpr Step kSteps[] = {\n' + '\n'.join(lines) + '\n};\n\n'
        '}  // namespace nordvst::golden::voice_switch\n', encoding='utf-8', newline='\n')
    print(f'{n} scenarios, {len(lines)} steps')
    return 0


if __name__ == '__main__':
    sys.exit(main())
