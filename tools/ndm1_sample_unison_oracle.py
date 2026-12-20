"""Oracle goldens of SYNTH UNISON in SAMPLES mode, from the Stage 4 ARM firmware itself.

Boots the ARM of the Nord Stage 4 OS v1.66 in nd-matrix-1's unicorn harness (arm_sy_voice: synth
layer A in SAMPLES, a library sample loaded and bound; nd-matrix-1 is only read, and no bytecode
is written there), sets Edt_Syn_kOscUnison (edit 0x12C) to 0..3, plays a note and records, for
every voice the SY voice update 0xC01E00AC starts for it:

- the copy's key (0xC01E0B0C, ip: the key whose zone it plays);
- its fine tune (0xC01E0C00, the word stored at voice + 0x74, Q16 semitones) and its two gains
  (voice + 0x7C, + 0x80, float bits);
- its level (voice + 0x78 once the copy is worded, 0xC01E0C50, float bits, 64 times nsmp/map.hpp levelOf);
- the root of the zone it plays (the pitch block's zone object, + 0x60) and the zone's pitch word
  (float bits, what the block leaves in r0 at 0xC01E15A4; the DSP's step is inverse to it).

and writes tests/sample_unison_cases.inc.

    ns4_os_unpack.py "Update Nord Stage 4 OS v1.66.exe" OUT      (bank0_CODE.bin, bank0_SRAM.bin)
    uv run --no-project --with unicorn --with capstone python -I -B tools/ndm1_sample_unison_oracle.py \\
        ND_MATRIX_1_TOOLS OUT/bank0_CODE.bin OUT/bank0_SRAM.bin CACHE \\
        content/samples

CACHE is a snapshot file of the booted state (written on the first run). The samples are the
library's .nsmp4 files; nothing of the firmware or of the samples is written out but the
words above.
"""

from __future__ import annotations

import argparse
import struct
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / 'tests' / 'sample_unison_cases.inc'

EDIT_UNISON = 0x12C          # Edt_Syn_kOscUnison, 0..3 (nd-matrix-1 arm-edit-params.csv)
PC_COPY = 0xC01E0AD8         # a copy starts: r7 its number
PC_KEY = 0xC01E0B0C          # ip: the key whose zone the copy plays
PC_FINE = 0xC01E0C00         # str r0, [r4, #0x74]; r4 the voice, gains stored at +0x7C, +0x80
PC_LEVEL = 0xC01E0C50        # the copy's words are made: its level at voice + 0x78
ZONE_ROOT = 0x60             # [zone + 0x60]: the zone's root key (synth-sample-kernel-rule.md s13)

SPREAD = 0xC02FB354          # mode 0's detune, int32 [key + 128 setting] (0xC01E21B4)
CODE_BASE = 0xC0000000

# (library file, keys, settings, velocities). The map header's mode byte is 1 down to Glockenspiel (the
# copies play neighbour zones) and 0 after it (every copy plays the key's own zone).
CASES = [
    ('Kalimba_KG 4.1', [21, 48, 50, 60, 61, 64, 98, 104, 108], [0, 1, 2, 3], [100]),
    ('Kalimba_KG 4.1', [60], [3], [1, 127]),
    ('Carina Accordion 1_PS 4.1', [21, 60, 83, 108], [1, 2, 3], [100]),   # U3 level -7 dB
    ('English Horn_ST 4.1', [48, 60, 72, 96, 97], [1, 3], [100]),   # top key 96
    ('Finger Bass ALB_ST 4.1', [21, 24, 40], [1, 3], [100]),
    ('Supreme Classic 4.2', [60, 107], [1, 2, 3], [30, 127]),
    ('Supreme Soul MrcSoft 4.2', [107], [1, 3], [100]),
    ('Men+Boys Ah_SI 4.1', [60, 107], [1, 3], [100]),
    ('PumpOrgan1 Langegrd_PS 4.1', [40, 60, 84], [0, 3], [100]),   # row bytes 0..2 not unity
    ('Pop Strings_KG 4.1', [60], [1, 2, 3], [100]),   # fine 20 and 50, pan 70 70 80
    ('ARP Quadra Str 8_ 4.13', [60], [1, 2, 3], [100]),   # pan 60 70 80
    ('BrassSection Double 1_CL 4.1', [60], [3], [100]),   # pan 100
    ('Swing Big Band Soft Cls_ProjectSAM 4.1', [60], [1, 2, 3], [100]),   # fine 0, pan 0
    ('Harp 2_DV 4.1', [60], [1, 3], [100]),   # U3 level -12 dB
    ('Eminent 310 Str L 8+4_PH 4.13', [60], [0, 3], [100]),   # prefix detune + 40 / 256
    ('Harp 2_DV 4.1', [60], [0], [100]),   # zone alternation 2, at OFF
    ('Jazz Guitar_ST 4.1', [60], [0, 1, 3], [100]),   # zone alternation 3
    ('Orfeo Accordion 3_PS 4.1', [60], [2, 3], [100]),   # U3 level -8 dB, the one of 132 files
    ('Saxophone Forte_CL 4.1', [60], [3], [100]),   # U3 fine 30
    ('Indian Santoor_PS 4.1', [60], [2, 3], [100]),   # fine 30 and 60
    ('SwingStr Stacc Cls_ProjectSAM 4.1', [60], [1, 2, 3], [100]),   # pan 80 50 50
    ('Spitfire StringQuintet Soft 4.2', [60], [2, 3], [100]),   # pan 80 and 90
    ('Xylophone 4.2', [60, 72], [0, 1, 2, 3], [100]),   # one voice at every setting
    ('Glockenspiel_ST 4.1', [72], [0, 2], [100]),   # prefix detune - 25 / 256
    ('2 Osc Bass 1_Mini CL 4.1', [21, 36, 60, 96, 97, 108], [0, 1, 2, 3], [100]),
    ('ARP Quadra Str 8_BR 4.1', [60], [0, 1, 3], [100]),
    ('1984 Cassette Brass', [60], [0, 1, 3], [100]),
    ('BC Perc Loop', [24, 48, 60], [0, 1], [100]),   # its zone does not track the key
    ('bb_vinyl', [48, 60], [0, 3], [100]),   # nor does this one's
    # the levels: rows that move key by key, strokes of several exponents
    ('Fretless Bass MM_ST 4.1', [24, 36, 50, 60, 72, 84, 96], [0], [100]),
    ('Pick Bass K 63_ST 4.1', [36, 60, 84], [0], [100]),
]


def signed(v: int) -> int:
    return v - (1 << 32) if v >= 1 << 31 else v


def play(setup, emu, kd, sv, law, note: int, velocity: int) -> list[dict]:
    copies: list[dict] = []

    def at_copy(_uc, _a, _s, _u):
        copies.append({'copy': emu.reg(7)})

    def at_key(_uc, _a, _s, _u):
        copies[-1]['key'] = emu.reg(12)

    def at_fine(_uc, _a, _s, _u):
        voice = emu.reg(4)
        copies[-1].update(fine=signed(emu.reg(0)), left=emu.read32(voice + 0x7C), right=emu.read32(voice + 0x80))

    def at_level(_uc, _a, _s, _u):
        copies[-1]['level'] = emu.read32(emu.reg(4) + 0x78)

    roots: list[int] = []
    words: list[int] = []

    def at_pitch(_uc, _a, _s, _u):
        roots.append(emu.read32(emu.read32(emu.reg(6) + 0x34) + ZONE_ROOT))

    def at_word(_uc, _a, _s, _u):
        words.append(emu.reg(0))

    def ack(_uc, _a, _s, _u):
        address, mask = sv.ack_address(emu.reg(5), emu.reg(6), emu.read32)
        emu.write32(address, emu.read32(address) | mask)

    hooks = [(PC_COPY, at_copy), (PC_KEY, at_key), (PC_FINE, at_fine), (PC_LEVEL, at_level),
             (law.BLOCK_START, at_pitch), (law.BLOCK_END, at_word)] + [(pc, ack) for pc in sv.ACK_PCS]
    handles = [emu.uc.hook_add(emu._u.UC_HOOK_CODE, f, begin=pc, end=pc) for pc, f in hooks]
    try:
        setup.rig.send(kd.note_on(note, velocity))
        setup.rig.tick(40)
        sv.pump(emu)
    finally:
        for h in handles:
            emu.uc.hook_del(h)
    if not copies:
        raise SystemExit(f'note {note}: no voice started (the ARM plays none under key 21)')
    if not len(words) == len(roots) == len(copies):
        raise SystemExit(f'note {note}: {len(copies)} copies but {len(roots)} pitch blocks, {len(words)} words')
    for c, root, word in zip(copies, roots, words):
        c.update(root=root, word=word)
    return copies


def header(rows: list[tuple], code: bytes) -> str:
    out = ['// Generated by tools/ndm1_sample_unison_oracle.py from the Stage 4 ARM (OS v1.66): one line',
           '// per voice the SAMPLES voice update starts.',
           '// {sample, unison, note, velocity, copy, key, root, fine (Q16 semitones),',
           '//  left gain bits, right gain bits, pitch word bits, level bits}',
           'constexpr Case kCases[] = {']
    for name, u, note, vel, c in rows:
        out.append(f'{{"{name}", {u}, {note}, {vel}, {c["copy"]}, {c["key"]}, {c["root"]}, '
                   f'{c["fine"]}, 0x{c["left"]:08X}u, 0x{c["right"]:08X}u, '
                   f'0x{c["word"]:08X}u, 0x{c["level"]:08X}u}},')
    out += ['};', f'// {SPREAD:#x}: the detune of a sound with one zone a key, UNISON 1, 2, 3 by key.',
            'constexpr int kSpread[3][128] = {']
    for u in (1, 2, 3):
        words = struct.unpack_from('<128i', code, SPREAD - CODE_BASE + 4 * 128 * u)
        out.append('{' + ', '.join(map(str, words)) + '},')
    return '\n'.join(out + ['};']) + '\n'


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawTextHelpFormatter)
    ap.add_argument('tools', type=Path, help="nd-matrix-1's tools directory")
    ap.add_argument('code', type=Path, help='bank0_CODE.bin of OS v1.66 (ns4_os_unpack.py)')
    ap.add_argument('sram', type=Path, help='bank0_SRAM.bin of OS v1.66')
    ap.add_argument('cache', type=Path, help='the booted state snapshot (written if absent)')
    ap.add_argument('samples', type=Path, help="the library's .nsmp4 files (content/samples)")
    ns = ap.parse_args()
    sys.dont_write_bytecode = True
    sys.path.insert(0, str(ns.tools))
    import arm_edit_capture as aec   # noqa: E402
    import arm_keydown as kd   # noqa: E402
    import arm_sy_pitch_law as law   # noqa: E402
    import arm_sy_voice as sv   # noqa: E402

    rows = []
    for stem, notes, settings, velocities in CASES:
        name = stem + '.nsmp4'
        # whole: the loader reads each stroke's header for its rate, in the last megabytes too
        data = (ns.samples / name).read_bytes()
        setup, store = sv.boot_sample_rig(ns.code, ns.sram, ns.cache, data)
        for u in settings:
            for note in notes:
                for vel in velocities:
                    setup.reset()
                    aec.apply_value(setup.emu, store.address, EDIT_UNISON, u)
                    setup.rig.tick(2)
                    copies = play(setup, setup.emu, kd, sv, law, note, vel)
                    print(name, u, note, vel, [(c['key'], c['root'], c['fine'],
                                                round(struct.unpack('<f', struct.pack('<I', c['left']))[0], 4),
                                                round(struct.unpack('<f', struct.pack('<I', c['right']))[0], 4))
                                               for c in copies], flush=True)
                    rows += [(name, u, note, vel, c) for c in copies]
    OUT.write_text(header(rows, ns.code.read_bytes()), encoding='utf-8', newline='\n')
    print(OUT)
    return 0


if __name__ == '__main__':
    sys.exit(main())
