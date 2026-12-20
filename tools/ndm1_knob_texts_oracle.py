"""The Stage 4's name for each knob and fader and the text it shows for each of its positions (OS v1.66).

Boots nd-matrix-1's screen session (tools/arm_screens.py). The ARM makes, when it starts, one object a control
with its name and the text of every value, which its display shows while the control turns; this reads them back
from its memory. Two classes of them: texts it formats itself (class word 0xC02B65F4: the first value, a vector
of texts, the name) and texts its image holds (0xC02BFAD0: the texts, their count, the first value, the name).
Writes source/plugin/KnobTexts.h.

    uv run --no-project --with unicorn --with capstone python -I -B tools/ndm1_knob_texts_oracle.py \\
        ND_MATRIX_1 OUT/bank0_CODE.bin OUT/bank0_SRAM.bin CACHE

ND_MATRIX_1 is its checkout, CACHE a snapshot of the booted state (written on the first run).
"""

from __future__ import annotations

import argparse
import struct
import sys
from pathlib import Path

OUT = Path(__file__).resolve().parent.parent / 'source' / 'plugin' / 'KnobTexts.h'

FORMATTED, HELD = 0xC02B65F4, 0xC02BFAD0
IMAGE = 0xC0000000   # the objects are below it

# the end of our parameter -> the firmware's name, and which of the objects of that name (by its first or last text)
KNOBS = [
    ('piano.a.level', 'Level Piano A'), ('piano.b.level', 'Level Piano B'),
    ('synth.a.level', 'Level Synth A'), ('synth.b.level', 'Level Synth B'), ('synth.c.level', 'Level Synth C'),
    ('.glide', 'Glide Rate'), ('.arp.rate', 'Arpeggiator Rate'), ('.arp.range', 'Arpeggiator Range'),
    ('.lfo.rate', 'LFO Rate'), ('.lfo.amount', 'LFO Amount', '10.0'), ('.lfo.amount/PITCH', 'LFO Amount', '48.0 semi'),
    ('.osc.ctrl', 'Oscillator Ctrl'), ('.osc.env.amt', 'Oscillator Env Amount'),
    ('.filter.freq', 'Filter Frequency'), ('.filter.res', 'Filter Resonance', '10.0', 128),
    ('.filter.res/LP+HP', 'HP Frequency'), ('.filter.env', 'Filter Env Amount'),
    ('.mod1.rate', 'Mod 1 Rate'), ('.mod1.amount', 'Mod 1 Amount'), ('.mod2.rate', 'Mod 2 Rate'), ('.mod2.amount', 'Mod 2 Amount'),
    ('.amp.drive', 'Amp Drive'), ('.amp.freq', 'EQ Mid Freq'), ('.amp.bass', 'EQ Bass'), ('.amp.mid', 'EQ Middle'),
    ('.amp.mid/LP24 HP24', 'Filter Resonance', '10.0', 121), ('.amp.treble', 'EQ Treble'),
    ('.delay.feedback', 'Delay Feedback'), ('.delay.mix', 'Delay Mix'), ('.comp.amount', 'Compressor Amount'), ('.reverb.mix', 'Reverb Amount'),
]


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawTextHelpFormatter)
    for name in ('ndm1', 'code', 'sram', 'cache'):
        ap.add_argument(name, type=Path)
    a = ap.parse_args()
    sys.path.insert(0, str(a.ndm1 / 'tools'))
    import arm_screens as sc

    session = sc.Session(a.code, a.sram)
    if not a.cache.exists():
        session.boot()
        session.run(100)
        a.cache.write_bytes(session.state_bytes())
    session.load_state(a.cache.read_bytes())
    emu = session.emu

    def text(at):
        return bytes(emu.uc.mem_read(at, 48)).split(b'\0')[0].decode('ascii')

    objects = []   # (name, texts)
    for lo, hi, _ in emu.uc.mem_regions():
        if not 0x1000000 <= lo < IMAGE or hi - lo > 0x8000000:
            continue
        block = bytes(emu.uc.mem_read(lo, hi - lo + 1))
        for kind in (FORMATTED, HELD):
            word, i = struct.pack('<I', kind), -1
            while (i := block.find(word, i + 1)) >= 0:
                if i % 4:
                    continue
                one, two, three, four = (emu.read32(lo + i + k) for k in (4, 8, 12, 16))
                if kind == FORMATTED:
                    first, end, name = emu.read32(two), emu.read32(two + 4), three
                else:
                    first, end, name = one, one + 4 * two, four
                objects.append((text(name), tuple(text(emu.read32(p)) for p in range(first, end, 4))))

    tables, rows = [], []
    for param, name, *which in KNOBS:
        found = {t for n, t in objects if n == name and (not which or t[-1] == which[0]) and (len(which) < 2 or len(t) == which[1])}
        if len(found) != 1:
            sys.exit(f'{param}: {len(found)} texts named {name}')
        texts = found.pop()
        if texts not in tables:
            tables.append(texts)
        rows.append((param, name, tables.index(texts)))

    out = ['// Written by tools/ndm1_knob_texts_oracle.py from the Stage 4 ARM (OS v1.66): do not edit.',
           "// Each knob's and fader's name there, and its text at each position (VERIFIED: read from its memory). `param` is",
           '// the end of our id; after a `/`, the setting that makes the control another one.', '#pragma once', '#include <span>', '',
           'namespace nordvst::knobs {', '']
    for i, texts in enumerate(tables):
        out.append(f'inline constexpr const char* kTexts{i}[] = {{')
        out += ['    ' + ', '.join(f'"{t}"' for t in texts[k:k + 10]) + ',' for k in range(0, len(texts), 10)]
        out.append('};')
    out += ['', f'inline constexpr std::span<const char* const> kZeroToTen = kTexts{next(t for p, _, t in rows if p == ".reverb.mix")};']
    out += ['', 'struct Knob { const char *param, *name; std::span<const char* const> texts; };', 'inline constexpr Knob kKnobs[] = {']
    out += [f'    {{"{p}", "{n}", kTexts{t}}},' for p, n, t in rows]
    OUT.write_text('\n'.join([*out, '};', '', '}  // namespace nordvst::knobs', '']), encoding='utf-8', newline='\n')
    print(len(rows), 'knobs,', len(tables), 'lists of texts')
    return 0


if __name__ == '__main__':
    sys.exit(main())
