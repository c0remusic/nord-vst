"""Oracle goldens of the Stage 4 synth voice pool (analog-port ticket 19), from the ARM firmware itself.

Plays key scripts on the booted ARM of the Nord Stage 4 OS v1.66 (nd-matrix-1's unicorn harness:
arm_zone_capture rebuilds the settled state from CODE and SRAM, arm_keydown sends MIDI through its
UART2 model; nd-matrix-1 is only read, and no bytecode is written there) with synth layers A, B and
C enabled (zones 4..6), and writes tests/golden/synth_voice_pool_oracle.h:

- every synth key word the ARM sends (DM 0xC1DCC..0xC1DDB of PNO core 2, ORG core 1, ORG core 2,
  slot i at table 0xC05495C8's i % 16 of its core): the slot, the flags byte (bits 6..5 the layer,
  bits 1..0 on, bit 3 the key bit, bit 2 the kill a steal sends) and the note;
- the counter 0x80001DC0 when the synth voice event 0xC01EC690 runs for an event: the time the
  voices it starts take (group +0x20, checked here);
- every steal: the candidate list the allocator 0xC01DD69C sorts (its order before, as it stood
  since the last steal), each candidate's score as the score method 0xC01DF1CC stores it at
  group +0x48 (the float's word), and the order after the sort 0xC01DD3B4.

The DSP's level read-back (0xC01B1840, three SPI reads of DM 0xC1DDC..F) is answered by the
scenario: one signed byte per slot, written into the buffer 0xC05A4AB0 in the order the parse reads
it (voice j of each 16 at byte [0,4,1,5,2,6,3,7,8,12,9,13,10,14,11,15][j]). The clock is moved by
`advance` events (the 64-bit counter written forward) rather than ticked, as a ticked 30 s costs
hours here. Limits: the boot default program's synth layers (voice mode Poly, ASSUMED); the DSP
answers only what the scenario says.

    ns4_os_unpack.py "Update Nord Stage 4 OS v1.66.exe" OUT      (bank0_CODE.bin, bank0_SRAM.bin)
    uv run --no-project --with unicorn --with capstone python -I tools/ndm1_voice_pool_oracle.py \\
        ND_MATRIX_1_TOOLS OUT/bank0_CODE.bin OUT/bank0_SRAM.bin CACHE

CACHE is a snapshot file of the booted state (written on the first run, a minute of boot saved).
Nothing of the firmware is written out but the words its routines send and compute.
"""

from __future__ import annotations

import argparse
import struct
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / 'tests' / 'golden' / 'synth_voice_pool_oracle.h'

KEY0 = 0xC1DCC                     # the first synth key word of a core
SLOT_BASE = {('PNO', 2): 0, ('ORG', 1): 16, ('ORG', 2): 32}   # table 0xC05495C8: slot i at core i / 16
NOW = 0x80001DC0                   # the 64-bit counter the score reads (literal at 0xC01DF7DC)
VOICE_EVENT = 0xC01EC690           # the synth voice event, once per layer of a key
SORT = 0xC01DD69C                  # scores the list r1 (count, then group ids), then sorts it
SORTED = 0xC01E7634                # its return in the key-on path
SCORE_STORE = 0xC01DF6FC           # str r1, [r4, #0x48]: a computed score
SCORE_MAX = 0xC01DF534             # str r1, [r4, #0x48]: FLT_MAX
LEVELS_PARSE = 0xC01B19B4          # in 0xC01B1840, after the three reads, before the parse
LEVEL_BUF = 0xC05A4AB0             # 3 x 16 signed bytes
PERM = [0, 4, 1, 5, 2, 6, 3, 7, 8, 12, 9, 13, 10, 14, 11, 15]
GROUPS = 0xC0561434                # the group table: count, then one object a slot
STEP = 10                          # ticks run after each key event
SHUFFLE48 = [60, 41, 79, 52, 70, 33, 85, 47, 66, 57, 74, 38, 62, 49, 81, 44, 68, 55, 72, 36,
             64, 50, 77, 42, 59, 83, 46, 67, 53, 75, 39, 61, 48, 80, 45, 69, 56, 73, 37, 63,
             51, 78, 43, 58, 84, 65, 54, 71]


def keys(n: int, first: int) -> list[tuple]:
    return [('on', first + i) for i in range(n)]


# name: (layers (4 = A, 5 = B, 6 = C), the DSP's level byte per slot ('default' for the rest), script)
# Script events: ('on', note[, velocity]), ('off', note), ('pedal', 0 / 127), ('advance', units).
def _dup() -> list[tuple]:
    ev = [e for e in keys(40, 30) if e[1] != 60]
    ev += [('on', 60), ('off', 60)] * 3 + [('on', 60)]
    return ev + keys(5, 80) + [('advance', 30000)] + keys(4, 90)


SCENARIOS = {
    # one layer past 48 keys, 10 ticks apart: the first steals, the oldest first at equal levels
    'asc1': ({4}, {'default': 100}, keys(52, 30)),
    # two and three layers: each layer of a key its own slot, one pool
    'asc2': ({4, 5}, {'default': 100}, keys(28, 40)),
    'fill3': ({4, 5, 6}, {'default': 100},
              keys(20, 36) + [('off', 37), ('on', 80), ('off', 41), ('advance', 2000), ('on', 81)]),
    # released voices first, oldest first; a key again after its release takes a new slot, a second
    # note-on of a held key nothing
    'rel1': ({4}, {'default': 100}, keys(48, 30) + [('off', 50), ('off', 60)] + [('on', k) for k in (90, 91, 92)]),
    'retrig1': ({4}, {'default': 100},
                [('on', 50), ('on', 60), ('off', 60), ('on', 60), ('off', 60), ('on', 60), ('on', 60), ('on', 61)]),
    'rel3': ({4, 5, 6}, {'default': 100},
             keys(16, 40) + [('off', 45), ('off', 50), ('on', 90), ('on', 91), ('off', 42), ('advance', 10000),
                             ('on', 92), ('on', 93)]),
    # the level and the age: 30 000 units later, slots 40 (level 0) and 41 (10) go first
    'lvl1': ({4}, {'default': 100, 40: 0, 41: 10}, keys(48, 30) + [('advance', 30000)] + keys(3, 90)),
    # a negative byte reads as 127
    'lvlneg': ({4}, {'default': 10, 40: -1, 41: 0}, keys(48, 30) + [('advance', 30000)] + keys(3, 90)),
    # the lowest and highest notes of a layer kept (x 8)
    'prot1': ({4}, {'default': 100}, [('on', k) for k in SHUFFLE48] + [('advance', 30000)] + keys(4, 90)),
    'prot3': ({4, 5, 6}, {'default': 100}, [('on', k) for k in SHUFFLE48[:16]] + [('advance', 30000)] + keys(3, 90)),
    # several voices of one key: those not the loudest x 1, 1, 0.25, 0.125, 1/64 by their count
    'dup1': ({4}, {'default': 100}, _dup()),
    'dup2': ({4}, {'default': 100, 42: 120, 0: 1, 47: 2}, _dup()),
    # the pedal: x 2 for a voice it holds, against x 4 for a key down
    'ped1': ({4}, {'default': 100},
             keys(48, 30) + [('pedal', 127)] + [('off', k) for k in (40, 41, 42, 43)] + [('advance', 30000)]
             + keys(3, 90)),
    # mixed: two layers, levels by slot, releases, the pedal, then steals spread over time
    'mix2': ({4, 5}, {**{'default': 64}, **{s: (s * 37) % 128 for s in range(48)}},
             keys(14, 50) + [('off', 52), ('off', 57), ('pedal', 127), ('off', 60), ('off', 61),
                             ('advance', 1500)] + keys(10, 70) + [('pedal', 0), ('advance', 700)]
             + [('on', k) for k in (84, 85, 51, 86)] + [('advance', 40000)] + keys(3, 30)),
}


def run(setup, kd, layers: set[int], levels: dict, script: list[tuple]) -> dict:
    emu = setup.emu
    rig = setup.rig
    setup.fresh()
    setup.keep(layers)
    rig.tick(2)
    events: list[dict] = []
    cur: dict = {}
    hooks = []

    def now() -> int:
        return emu.read32(NOW) | emu.read32(NOW + 4) << 32

    def on_voice(_uc, _a, _s, _u):
        if cur.get('now') is None:
            cur['now'] = now()

    def on_sort(_uc, _a, _s, _u):
        r1 = emu.reg(1)
        n = emu.read32(r1)
        cur['sorts'].append({'now': now(), 'before': [emu.read32(r1 + 4 + 4 * i) for i in range(n)],
                             'scores': {}, 'after': None})

    def on_score(_uc, a, _s, _u):
        g = emu.reg(4)
        slot = emu.read32(g + 0x2C)
        assert emu.read32(g + 4) == slot, 'a group id is its slot'
        cur['sorts'][-1]['scores'][slot] = emu.reg(1) & 0xFFFFFFFF

    def on_sorted(_uc, _a, _s, _u):
        fp = emu.reg(11)
        n = emu.read32(fp + 8)
        cur['sorts'][-1]['after'] = [emu.read32(fp + 0xC + 4 * i) for i in range(n)]

    def on_parse(_uc, _a, _s, _u):
        buf = bytearray(48)
        for i in range(48):
            buf[(i // 16) * 16 + PERM[i % 16]] = levels.get(i, levels['default']) & 0xFF
        emu.write_bytes(LEVEL_BUF, bytes(buf))

    u = emu._u
    for at, f in ((VOICE_EVENT, on_voice), (SORT, on_sort), (SCORE_STORE, on_score), (SCORE_MAX, on_score),
                  (SORTED, on_sorted), (LEVELS_PARSE, on_parse)):
        hooks.append(emu.uc.hook_add(u.UC_HOOK_CODE, f, begin=at, end=at))
    try:
        for ev in script:
            if ev[0] == 'advance':
                v = now() + ev[1]
                emu.write32(NOW, v & 0xFFFFFFFF)
                emu.write32(NOW + 4, v >> 32)
                events.append({'ev': ev, 'now': v, 'words': [], 'sorts': []})
                continue
            cur = {'ev': ev, 'now': None, 'words': [], 'sorts': []}
            if ev[0] == 'on':
                rig.send(kd.note_on(ev[1], ev[2] if len(ev) > 2 else 100))
            elif ev[0] == 'off':
                rig.send(kd.note_off(ev[1]))
            else:
                rig.send(bytes([0xB0, 64, ev[1]]))
            for _k, m in rig.tick(STEP):
                base = SLOT_BASE.get((m.chip, m.core))
                if base is None or not KEY0 <= m.dm_word < KEY0 + 16:
                    continue
                w = m.word2
                n = (w >> 16) & 0xFF
                cur['words'].append((base + m.dm_word - KEY0, (w >> 24) & 0xFF, 60 + (n - 256 if n >= 128 else n)))
            if cur['now'] is None:
                cur['now'] = now()
            events.append(cur)
    finally:
        for h in hooks:
            emu.uc.hook_del(h)
    # a voice started takes its event's counter (group +0x20, the low word): each slot's last start
    started = {slot: e['now'] for e in events for slot, flags, _note in e['words'] if flags & 3}
    for slot, at in started.items():
        assert emu.read32(emu.read32(GROUPS + 4 + 4 * slot) + 0x20) == at & 0xFFFFFFFF, slot
    return {'events': events}


def header(results: dict) -> str:
    out = ['// Generated by tools/ndm1_voice_pool_oracle.py from the Nord Stage 4 OS v1.66 ARM (ticket 19).',
           '// Do not edit. The firmware itself is not here: only the words its voice pool sends and computes.',
           '#pragma once', '', '#include <cstdint>', '', 'namespace golden::voice_pool {', '',
           '// An event: kind (n note-on, f note-off, p pedal CC 64, a the counter moved forward), its',
           '// note (or the pedal\'s value, or the units moved), its velocity, and the counter when it ran.',
           'struct Event {', '    char kind;', '    int value;', '    int velocity;', '    std::uint64_t now;', '};',
           '// A key word: its event, the slot, the flags byte (bits 6..5 the layer, 1..0 on, 2 kill), the note.',
           'struct Word {', '    int event;', '    int slot;', '    int flags;', '    int note;', '};',
           '// A steal: its event, the candidates before and after the sort, and every candidate\'s score',
           '// word by slot (0 for a slot not in the list).',
           'struct Steal {', '    int event;', '    int count;', '    int before[48];', '    int after[48];',
           '    std::uint32_t score[48];', '};',
           'struct Scenario {', '    const char* name;', '    int layers;           // bit 0 A, 1 B, 2 C',
           '    int level[48];        // the DSP byte each slot answers', '    const Event* events;',
           '    int eventCount;', '    const Word* words;', '    int wordCount;', '    const Steal* steals;',
           '    int stealCount;', '};', '']
    table = []
    for name, (layers, levels, _script) in SCENARIOS.items():
        r = results[name]
        evs, words, steals = [], [], []
        for i, e in enumerate(r['events']):
            ev = e['ev']
            kind = {'on': 'n', 'off': 'f', 'pedal': 'p', 'advance': 'a'}[ev[0]]
            vel = ev[2] if len(ev) > 2 else (100 if ev[0] == 'on' else 0)
            evs.append(f"    {{'{kind}', {ev[1]}, {vel}, {e['now']}ull}},")
            words += [f'    {{{i}, {s}, 0x{f:02X}, {n}}},' for s, f, n in e['words']]
            for st in e['sorts']:
                pad = lambda xs: ', '.join(str(x) for x in xs + [0] * (48 - len(xs)))
                sc = ', '.join(f'0x{st["scores"].get(s, 0):08X}' for s in range(48))
                steals.append(f'    {{{i}, {len(st["before"])}, {{{pad(st["before"])}}},\n'
                              f'     {{{pad(st["after"])}}},\n     {{{sc}}}}},')
        out += [f'inline constexpr Event k{name}Events[] = {{', *evs, '};']
        out += [f'inline constexpr Word k{name}Words[] = {{', *words, '};']
        if steals:
            out += [f'inline constexpr Steal k{name}Steals[] = {{', *steals, '};']
        out.append('')
        lv = ', '.join(str(levels.get(s, levels['default'])) for s in range(48))
        mask = sum(1 << (layer - 4) for layer in layers)
        table.append(f'    {{"{name}", {mask}, {{{lv}}}, k{name}Events, {len(evs)}, k{name}Words, {len(words)}, '
                     + (f'k{name}Steals, {len(steals)}}},' if steals else 'nullptr, 0},'))
    out += ['inline constexpr Scenario kScenarios[] = {', *table, '};', '', '}  // namespace golden::voice_pool', '']
    return '\n'.join(out)


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawTextHelpFormatter)
    ap.add_argument('tools', type=Path, help="nd-matrix-1's tools directory")
    ap.add_argument('code', type=Path, help='bank0_CODE.bin of OS v1.66 (ns4_os_unpack.py)')
    ap.add_argument('sram', type=Path, help='bank0_SRAM.bin of OS v1.66')
    ap.add_argument('cache', type=Path, help='the booted state snapshot (written if absent)')
    ap.add_argument('--only', nargs='*', help='scenarios to run (all by default); the header needs all')
    ns = ap.parse_args()
    sys.dont_write_bytecode = True
    sys.path.insert(0, str(ns.tools))
    import arm_keydown as kd   # noqa: E402
    import arm_zone_capture as zc   # noqa: E402

    setup = zc.prepare(ns.code, ns.sram, ns.cache)
    names = ns.only or list(SCENARIOS)
    results = {}
    for name in names:
        layers, levels, script = SCENARIOS[name]
        results[name] = run(setup, kd, layers, levels, script)
        r = results[name]
        n_steals = sum(len(e['sorts']) for e in r['events'])
        n_kills = sum(1 for e in r['events'] for w in e['words'] if w[1] & 4)
        print(f'{name}: {len(r["events"])} events, {n_steals} steals, {n_kills} kill words')
    if ns.only:
        return 0
    OUT.write_text(header(results), encoding='utf-8', newline='\n')
    print(OUT)
    return 0


if __name__ == '__main__':
    sys.exit(main())
