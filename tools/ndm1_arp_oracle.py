"""Oracle goldens of the Stage 4 arpeggiator (analog-port ticket 14), from the ARM firmware itself.

Runs the routines of content/firmware/ns4_bank0_CODE.bin (OS v1.66) on nd-matrix-1's unicorn
harness (tools/arm_emu.py; nd-matrix-1 is only read, and no bytecode is written there) and writes
tests/golden/synth_arp_oracle.h:

- the clock and player, end to end: the Glue rate update 0xC011A51C (dial -> rate and re-based
  start time), the clock tick 0xC01E6368 (called every 16 units of the 24 kHz counter 0x80001DC0,
  the firmware's 1,500 Hz cadence) and the pattern player 0xC023B3EC it calls, which hands its
  events to a recording listener. Per scenario: the integer phase of each call (kPhase*) and every
  event (call, on/off, the arp note index, pan, accent);
- the pattern compiler 0xC02424DC on the 28 factory presets (ns4_arp_presets.py runs the preset
  routine 0xC010FF50 for their words) and on the all-zero words of PATTERN off: each slot's record
  (type, tick, pan, acc), the ticks of a cycle [obj+0xB4] and the accent flag [obj+0xB8];
- the RANGE law of the Glue (0xC011BC50..0xC011BC7C): the stored value -> octaves [eng+0x848] and
  the notes of the partial octave [eng+0x84C], all 128 values;
- the arp engine's note-on 0xC01E81DC with the walk 0xC01DC280 it calls: the notes and source keys
  of a step (the voice list [eng+0x14]/[eng+0x18]/[eng+0x1C]) for ARP and POLY, UP, DOWN,
  UP/DOWN and RANDOM with ZIG ZAG off and UP, DOWN and UP/DOWN with it on, chords of 1, 3, 4 and
  5 keys and a high one the note-on folds, seven RANGE (o, p) pairs, steps 0..11 and two far
  ones. RANDOM's two generators, globals, are set to their boot seeds before each step 0.
- the key path: the KB HOLD filter (vtable 0xC02BBC04) wired in front of the arp engine (vtable
  0xC02FC520, built by its constructor 0xC01E8644) wired in front of a recording sink, as the
  synth Glue wires them (0xC01233BC..0xC01234A4). Scenarios of actions: a key-on (the filter's
  word 2, which the engine's key-on 0xC01DCD04 follows), a key-off (word 3; 0xC01DCBA0), RUN
  (0xC01E8518), KB HOLD (the filter's word 5, 0xC00C6B64) and a step (the note-on 0xC01E81DC).
  After each: the pool [eng+0x44] (press order) and what reached the sink: an all-notes-off
  (word 0), a key-on (word 2: key, velocity), a key-off (word 3: each key of its list); a step's
  own words are left out, its new voices [eng+0x18] kept with their keys' velocities. The event
  codes are the zone sender's (0xC00C7650: key-on flags 7, key-off value -velocity), INFERRED.
  KB HOLD's release is not run: without the booted zone and store state the filter frees
  nothing, at a new first key-down or at hold off.
- KB SYNC (patch-nav ticket 20): the gate filter (vtable 0xC02BBB54, built at 0xC01232B0), which the
  Glue wires behind KB HOLD and in front of the arp engine, tells the Glue's listener 0xC01215C0 of
  the first key down; that one has each clock of the layer restarted (0xC023CA20) when KB SYNC is
  on. KB HOLD, the gate and their listener in front of the clock and player above, keys pressed
  between two ticks: every event the player and the restart emit. ARP RUN's and the mode's switch
  (0xC011DD78) restarts the clock too: its part past the engine's RUN, 0xC011E6B8..0xC011E878, run
  at the calls RUN is switched on, and the byte [clock+0x1C] it clears at those it is switched off.

    uv run --with unicorn --with capstone python -I tools/ndm1_arp_oracle.py ND_MATRIX_1_TOOLS CODE

Nothing of the firmware is written out but the words its routines compute and the preset names.
"""

from __future__ import annotations

import argparse
import struct
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / 'tests' / 'golden' / 'synth_arp_oracle.h'
PATTERNS_OUT = ROOT / 'source' / 'synth' / 'arp_patterns.h'

RATE_UPDATE = 0xC011A51C
CLOCK_TICK = 0xC01E6368
CLOCK_PRE = 0xC01E623C            # called first by the tick (a lock), stubbed
CLOCK_ROOT = 0xC05B0C78           # [[root] + 0x88] + 0xC: its argument
CLOCKS = 0xC054CC10               # count, then one clock per layer
PATTERNS = 0xC054CBD0             # count, then one pattern object per layer
COUNTER = 0x80001DC0              # the 24 kHz time base, 64 bits
PLAYER = 0xC023B3EC
NOTE_ON = 0xC01E81DC
RANGE_AT, RANGE_END = 0xC011BC50, 0xC011BC7C
RANDOM_LCG, RANDOM_LFSR = 0xC052B8B8, 0xC053B608   # the walk's generators, read at 0xC01DC338 / 0xC01DC360 (as tools/wave2/w2_walk.py NS4)
RANDOM_SEED = 0x12345678
GLUE_SWITCH = 0xC011BDB4          # the Glue's parameter switch for ids 0xA7 .. 0x14C
CALL_UNITS = 16                   # the tick runs every 16 units: 1,500 Hz
PHASE_CALLS = 300                 # the calls whose integer phase is kept, a scenario

# scratch memory: SRAM window, clear of ns4_arp_gate's harness (OBJ 0x80040000 .. 0x80061000)
GLUE = 0x80070000
CLOCK = 0x80071000
LISTENER, VTABLE, STUB = 0x80072000, 0x80072100, 0x80072200
ROOTOBJ = 0x80073000
ENGINE = 0x80080000               # the arp engine object (0x900 bytes)
ENG_LISTS = 0x80082000
ENG_SINK, ENG_VTABLE, ENG_STUB = 0x80083000, 0x80083100, 0x80083200

# the key path
NEW = 0xC025D5C8                  # operator new, a bump allocator here
ENGINE_NEW = 0xC01E8644           # the arp engine's constructor (vtable 0xC02FC520)
RUN_RESTART = (0xC011E6B8, 0xC011E878)   # the Glue's RUN on, past the engine's: the clock's restart
RUN_MODE = 0xC01E8518             # the engine's RUN: r1 0 on, 1 off
HOLD_VTABLE = 0xC02BBC04          # the KB HOLD filter
KB_HOLD_ID = 0x25                 # the parameter the filter takes ([filter+0x418])
KP_ENGINE, KP_HOLD = 0x80090000, 0x80091000
KP_SINK, KP_VTABLE, KP_STUB = 0x80092000, 0x80092100, 0x80092200
KP_KEY, KP_LIST = 0x80093000, 0x80093100
GATE_VTABLE = 0xC02BBB54          # the filter that counts the keys down
GATE_LISTENER_VTABLE = 0xC02BCA94  # word 0: 0xC01215C0, the Glue's listener (its object's +0x88)
CLOCK_VTABLE = 0xC02B79EC         # word 0: 0xC023CA20, KB SYNC's restart
PATTERN_RELEASE = 0xC023C984      # the pattern object's word 0
CLOCK_GROUP = 0xC059B340          # [+4 i]: the object whose [+0x2C + 4 layer] lists a layer's clocks
KS_GATE, KS_LISTENER, KS_GROUP, KS_LIST = 0x80094000, 0x80094100, 0x80094200, 0x80094300
KP_RUN, KP_KEY_ON, KP_KEY_OFF, KP_HOLD_SET, KP_STEP = range(5)   # the actions: (code, a, b)


def d64(x: float) -> tuple[int, int]:
    lo, hi = struct.unpack('<II', struct.pack('<d', x))
    return lo, hi


def setup_clock(emu, ag, grid_flag: int, start: int, phase: float) -> None:
    """A clock for layer 0 with the pattern object ag.OBJ as its one listener."""
    emu.write32(CLOCKS, 1)
    emu.write32(CLOCKS + 4, CLOCK)
    emu.write32(PATTERNS + 4, ag.OBJ)
    emu.write32(CLOCK_ROOT, ROOTOBJ)
    emu.write32(ROOTOBJ + 0x88, ROOTOBJ + 0x100)
    emu.write32(CLOCK + 4, 1)
    emu.write32(CLOCK + 8, ag.OBJ)
    emu.uc.mem_write(CLOCK + 0x1C, b'\1')
    for off, v in ((0x20, start), (0x28, 0)):
        emu.write32(CLOCK + off, v & 0xFFFFFFFF)
        emu.write32(CLOCK + off + 4, v >> 32)
    for off, v in ((0x30, 0.0), (0x38, 0.0), (0x48, phase)):
        lo, hi = d64(v)
        emu.write32(CLOCK + off, lo)
        emu.write32(CLOCK + off + 4, hi)
    emu.write32(CLOCK + 0x40, 0)
    emu.write32(CLOCK + 0x50, 0)
    emu.write32(CLOCK + 0x54, 0)
    emu.write32(ag.OBJ, VTABLE)          # the pattern object: vtable word 1 is the player
    emu.write32(VTABLE + 4, PLAYER)
    emu.write32(ag.OBJ + 0xC, grid_flag)
    emu.write32(GLUE + 0x64, 0)
    emu.write32(GLUE + 0xCC, 0)


def set_now(emu, now: int) -> None:
    emu.write32(COUNTER, now & 0xFFFFFFFF)
    emu.write32(COUNTER + 4, now >> 32)


def rate_update(emu, dial: int) -> None:
    emu.write32(GLUE + 0xC8, dial << 16)
    emu.call(RATE_UPDATE, GLUE)


def zero(emu, at: int, size: int) -> None:
    emu.uc.mem_write(at, bytes(size))


def run_scenario(emu, ag, sc: dict, presets: list[dict], setup=lambda: None,
                 before=lambda _k: None) -> tuple[list[int], list[tuple]]:
    """(integer phase of every call, lo and hi; events (call, on, index, pan, accent)).

    Each scenario starts from zeroed Glue, clock and pattern objects: none reads what another left.
    `setup` adds to them; `before(k)` runs between the previous tick and call k's.
    """
    for at in (GLUE, CLOCK, ag.OBJ):
        zero(emu, at, 0x400)
    pattern = presets[sc['pattern']]
    ag.compile_slots(emu, pattern['gate'], pattern['pan'])   # fills the pattern object's records
    emu.write32(ag.OBJ + 0x04, 0)
    emu.write32(ag.OBJ + 0x14, 0)
    emu.write32(ag.OBJ + 0x28, 0)
    emu.uc.mem_write(ag.OBJ + 0xBC, b'\0')
    emu.write32(ag.OBJ + 0xC0, 1)
    emu.write32(ag.OBJ + 0xC4, LISTENER)
    emu.write32(LISTENER, VTABLE + 0x10)
    emu.write32(VTABLE + 0x10, STUB)
    emu.write32(0x8000C000, 0)
    emu.write32(0xC05613F4, 0x80050000)     # the step display's ring (ns4_arp_player's harness)
    emu.write32(0x80050000 + 0xC, 0xF)
    emu.write32(0x80050000 + 0x10, 0x80051000)
    setup_clock(emu, ag, sc['flag'], sc['start'], sc['phase'])
    setup()
    events: list[tuple] = []
    phases: list[int] = []
    call = [0]

    def on_event(e) -> int:
        ev = e.reg(1)
        events.append((call[0], int(e.read32(ev) == 1), e.read32(ev + 4), e.read32(ev + 0xC),
                       e.read32(ev + 0x14)))
        return 0

    emu.stubs[STUB] = on_event
    changes = dict(sc['dials'])
    for k in range(sc['calls']):
        call[0] = k
        now = sc['start'] + CALL_UNITS * k
        emu.write32(0x80050000, 0)
        emu.write32(0x80050004, 0)
        # the Glue's rate update between the previous tick and this one: at the previous counter
        if k in changes:
            set_now(emu, now - CALL_UNITS)
            rate_update(emu, changes[k])
        before(k)
        set_now(emu, now)
        emu.call(CLOCK_TICK)
        if k < PHASE_CALLS:
            phases += [emu.read32(CLOCK + 0x50), emu.read32(CLOCK + 0x54)]
    return phases, events


def compile_all(emu, ag, presets: list[dict]) -> list[dict]:
    out = []
    for p in presets:
        recs = ag.compile_slots(emu, p['gate'], p['pan'])
        out.append({'records': recs, 'ticks': emu.read32(ag.OBJ + 0xB4),
                    'accent': emu.read32(ag.OBJ + 0xB8), 'slots': len(recs)})
    return out


def range_law(emu) -> list[tuple[int, int]]:
    out = []
    from arm_emu import STACK_TOP
    for v in range(128):
        emu.write32(GLUE + 0x200, v << 16)
        emu.write32(GLUE + 0xA0, ENGINE)
        emu.write32(GLUE + 0x9C, ENGINE)
        emu.write32(ENGINE + 0x848, 0xDEAD)   # both words written for every value, or seen not
        emu.write32(ENGINE + 0x84C, 0xDEAD)
        emu.set_reg(3, GLUE + 0x200)
        emu.set_reg(14, GLUE)
        emu.set_reg(13, STACK_TOP - 0x1000)
        emu.run(RANGE_AT, RANGE_END)
        out.append((emu.read32(ENGINE + 0x848), emu.read32(ENGINE + 0x84C)))
    return out


def glue_walk_fields(emu) -> list[int]:
    """The Glue's cases for Edt_Syn_kArpDir (id 0x110, values 0..3; 0xC011C0A8) and
    Edt_Syn_kArpZigZag (id 0x111, 0..1; 0xC011C530), run through the parameter switch
    0xC011BDB4: the walk object's direction [eng+0x20] for each kArpDir value, then its ZIG ZAG
    word [eng+0x2C] for each kArpZigZag value."""
    out = []
    for pid, values, field in ((0x110, 4, 0x20), (0x111, 2, 0x2C)):
        for v in range(values):
            emu.write32(GLUE + 0xA0, ENGINE)
            emu.write32(ENGINE + field, 0xDEAD)
            emu.write32(GLUE + 0x300, pid)
            emu.call(GLUE_SWITCH, GLUE, 0, GLUE + 0x300, v)
            out.append(emu.read32(ENGINE + field))
    return out


def note_on(emu, mode: int, direction: int, zigzag: int, keys: list[int], octaves: int, partial: int,
            step: int, cap: int) -> list[tuple[int, int]]:
    """The arp engine's note-on for one step: (note, source key) of every voice it lists."""
    zero(emu, ENGINE, 0x900)
    emu.write32(ENGINE + 0x4, ENG_SINK)
    emu.write32(ENG_SINK, ENG_VTABLE)
    emu.write32(ENG_VTABLE + 8, ENG_STUB)
    emu.write32(ENG_VTABLE + 0xC, ENG_STUB)
    emu.write32(ENGINE + 0x10, 0x100)
    emu.write32(ENGINE + 0x18, ENG_LISTS)
    emu.write32(ENGINE + 0x1C, ENG_LISTS + 0x400)
    emu.write32(ENGINE + 0x20, direction)
    emu.write32(ENGINE + 0x28, mode)
    emu.write32(ENGINE + 0x2C, zigzag)
    emu.write32(ENGINE + 0x40, step)
    for i, k in enumerate(keys):
        emu.write32(ENGINE + 0x44 + 16 * i, k)
        emu.write32(ENGINE + 0x48 + 16 * i, 64 + i)
    emu.write32(ENGINE + 0x844, len(keys))
    emu.write32(ENGINE + 0x848, octaves)
    emu.write32(ENGINE + 0x84C, partial)
    emu.call(NOTE_ON, ENGINE, cap, 0, 0, 0)
    n = emu.read32(ENGINE + 0x14)
    return [(emu.read32(ENG_LISTS + 4 * i), emu.read32(ENG_LISTS + 0x400 + 4 * i)) for i in range(n)]


def new_hold(emu, behind: int) -> None:
    """A fresh KB HOLD filter at KP_HOLD, in front of the filter `behind`."""
    zero(emu, KP_HOLD, 0x430)
    emu.write32(KP_HOLD, HOLD_VTABLE)
    emu.write32(KP_HOLD + 4, behind)
    emu.write_bytes(KP_HOLD + 0xC, b'\1\0')
    emu.write32(KP_HOLD + 0x418, KB_HOLD_ID)


def hold_action(emu, kind: int, value: int, velocity: int = 100) -> None:
    """A key-on, a key-off or KB HOLD's switch, sent to the filter at KP_HOLD."""
    def method(word: int) -> int:
        return emu.read32(HOLD_VTABLE + 4 * word)

    if kind == KP_KEY_ON:
        emu.write32(KP_KEY, value)
        emu.write32(KP_KEY + 4, velocity)
        emu.call(method(2), KP_HOLD, 0, KP_KEY, 7, 0, 0)
    elif kind == KP_KEY_OFF:
        emu.write32(KP_LIST, 1)
        emu.write32(KP_LIST + 4, value)
        emu.call(method(3), KP_HOLD, 0, 0, (-64) & 0xFFFFFFFF, KP_LIST, 0)
    else:
        assert kind == KP_HOLD_SET, kind
        emu.write32(KP_KEY, KB_HOLD_ID)
        emu.call(method(5), KP_HOLD, 0, KP_KEY, value, 0, KP_KEY + 0x40)


def run_switch(emu, on: int) -> None:
    """The Glue's RUN (0xC011DD78), but for the engine's part: the clock and its patterns."""
    if not on:
        emu.write_bytes(CLOCK + 0x1C, b'\0')   # 0xC011DE20
        return
    sp = 0x80096000
    emu.set_reg(13, sp)
    emu.set_reg(4, sp + 0x20)   # the event it hands the listeners
    emu.set_reg(5, GLUE)
    emu.run(*RUN_RESTART, 100_000)


def key_paths(emu, scenarios: list[list[tuple]]) -> list[list[tuple]]:
    """Each scenario on a fresh filter and engine: per action, the pool and the sink's events."""
    emu.bump_new(NEW, heap_base=0x90000000)   # the engine's constructor allocates its voice lists
    seen: list[tuple] = []

    def sink(slot: int):
        def f(e) -> int:
            if slot == 0:
                seen.append((0, 0, 0))
            elif slot == 2:   # a key-on: r2 -> (key, velocity)
                seen.append((2, e.read32(e.reg(2)), e.read32(e.reg(2) + 4)))
            elif slot == 3:   # a key-off: [sp] -> its list (count, keys)
                lst = e.read32(e.reg(13))
                seen.extend((3, e.read32(lst + 4 + 4 * i), 0) for i in range(e.read32(lst)))
            else:
                assert slot == 5, slot   # KB HOLD's parameter, passed on
            return 0
        return f

    emu.write32(KP_SINK, KP_VTABLE)
    for s in range(10):
        emu.write32(KP_VTABLE + 4 * s, KP_STUB + 4 * s)
        emu.add_stub(KP_STUB + 4 * s, sink(s))

    runs = []
    for actions in scenarios:
        zero(emu, KP_ENGINE, 0x900)
        emu.call(ENGINE_NEW, KP_ENGINE, 0, 0, 0)   # the synth Glue passes r3 = 0 (0xC01230D8)
        emu.write32(KP_ENGINE + 4, KP_SINK)
        new_hold(emu, KP_ENGINE)
        set_now(emu, 0)
        out = []
        for act in actions:
            seen.clear()
            voices = emu.read32(KP_ENGINE + 0x14)
            kind = act[0]
            if kind == KP_RUN:
                emu.call(RUN_MODE, KP_ENGINE, 0 if act[1] else 1)   # r1 0: RUN on, 1: off
            elif kind != KP_STEP:
                hold_action(emu, *act)
            else:
                emu.write32(KP_ENGINE + 0x40, act[1])
                emu.call(NOTE_ON, KP_ENGINE, 0x80, 0, 0, 0)
                lists = emu.read32(KP_ENGINE + 0x18)
                added = [emu.read32(lists + 4 * i) for i in range(voices, emu.read32(KP_ENGINE + 0x14))]
                vel = {k: v for c, k, v in seen if c == 2}
                seen[:] = [(1, k, vel[k]) for k in added]
            pool = [emu.read32(KP_ENGINE + 0x44 + 16 * i) for i in range(emu.read32(KP_ENGINE + 0x844))]
            out.append((act, pool, list(seen)))
        runs.append(out)
    return runs


def sync_paths(emu, ag, presets: list[dict]) -> list[list[tuple]]:
    """Each scenario's events (call, on, index, pan, accent); a key's own fall before its call's tick."""
    for s in range(10):
        emu.stubs[KP_STUB + 4 * s] = lambda _e: 0   # the sink key_paths has made
    runs = []
    for sc in KEY_SYNC:
        def setup() -> None:
            emu.write32(VTABLE, PATTERN_RELEASE)
            emu.write32(CLOCK, CLOCK_VTABLE)
            emu.write_bytes(CLOCK + 0x1D, bytes([sc['sync']]))   # the Glue's case 0xC011C1EC
            new_hold(emu, KS_GATE)
            zero(emu, KS_GATE, 0xA0)
            emu.write32(KS_GATE, GATE_VTABLE)
            emu.write32(KS_GATE + 4, KP_SINK)
            emu.write_bytes(KS_GATE + 0xC, b'\1')
            emu.write32(KS_GATE + 0x10, KS_LISTENER)
            zero(emu, KS_LISTENER, 0x40)
            emu.write32(KS_LISTENER, GATE_LISTENER_VTABLE)
            emu.write_bytes(KS_LISTENER + 0x2D, bytes([sc['sync']]))   # [glue+0xB5], 0xC011E294
            emu.write32(CLOCK_GROUP, KS_GROUP)
            emu.write32(KS_GROUP + 0x2C, KS_LIST)
            emu.write32(KS_LIST, 1)
            emu.write32(KS_LIST + 4, CLOCK)

        def before(k: int) -> None:
            for call, kind, value in sc['keys']:
                if call == k and kind == KP_RUN:
                    run_switch(emu, value)
                elif call == k:
                    hold_action(emu, kind, value)

        runs.append(run_scenario(emu, ag, sc, presets, setup, before)[1])
    return runs


def words(values: list[int], per_line: int = 8) -> str:
    lines = []
    for i in range(0, len(values), per_line):
        lines.append('    ' + ', '.join(f'0x{v & 0xFFFFFFFF:08x}' for v in values[i:i + per_line]) + ',')
    return '\n'.join(lines)


def patterns_header(presets: list[dict], compiled: list[dict]) -> str:
    """source/synth/arp_patterns.h: the compiled records of PATTERN off and the 28 presets."""
    rows = []
    for p, c in zip(presets, compiled, strict=True):
        recs = c['records']
        assert c['slots'] <= 32 and all(0 <= x < 256 for r in recs for x in r)
        body = ', '.join('{' + ', '.join(map(str, r)) + '}' for r in recs)
        rows.append(f'    {{"{p["name"]}", {c["slots"]}, {c["ticks"]}, {c["accent"]}, {{{body}}}}},')
    return '\n'.join([
        '#pragma once',
        '// GENERATED by tools/ndm1_arp_oracle.py; do not edit. The arpeggiator\'s patterns as the Stage 4',
        '// firmware compiles them (OS v1.66, the pattern compiler 0xC02424DC run on the words the preset',
        '// routine 0xC010FF50 writes; VERIFIED run): 0 is PATTERN off (the Glue\'s all-zero words,',
        '// 0xC011DF58, every step E, 16 steps), 1..28 the factory presets. Each slot (half a step) is a',
        '// record {type, tick, pan, acc}: type 0 / 1 note on (1 after a note-off), 2 hold, 3 note off;',
        '// tick the arp note it plays. `ticks` is [obj+0xB4], `accent` [obj+0xB8].',
        '',
        '#include <cstdint>',
        '',
        'namespace nordvst::synth {',
        '',
        'struct ArpPattern {',
        '    const char* name;',
        '    int slots;',
        '    std::uint32_t ticks;',
        '    std::uint32_t accent;',
        '    std::uint8_t record[32][4];',
        '};',
        '',
        f'inline constexpr int kArpPatterns = {len(rows)};',
        'inline constexpr ArpPattern kArpPattern[kArpPatterns] = {',
        *rows,
        '};',
        '',
        '}  // namespace nordvst::synth',
        '',
    ])


SCENARIOS = [
    # name, dial changes (call, dial), pattern (0 = PATTERN off, else preset), grid flag, start, phase, calls
    {'dials': [(0, 54)], 'pattern': 0, 'flag': 1, 'start': 0x186A0, 'phase': 0.0, 'calls': 3000},
    {'dials': [(0, 127)], 'pattern': 0, 'flag': 1, 'start': 0x186A0, 'phase': 0.0, 'calls': 1500},
    {'dials': [(0, 0)], 'pattern': 0, 'flag': 1, 'start': 0x186A0, 'phase': 0.0, 'calls': 3000},
    {'dials': [(0, 105)], 'pattern': 7, 'flag': 1, 'start': 0x186A0, 'phase': 0.0, 'calls': 3000},
    {'dials': [(0, 90), (700, 30), (1400, 110)], 'pattern': 10, 'flag': 1, 'start': 0x2F0, 'phase': 0.0,
     'calls': 2100},
    {'dials': [(0, 127)], 'pattern': 12, 'flag': 1, 'start': 0x186A0, 'phase': float(2 ** 36 - 2 ** 24),
     'calls': 1500},
    {'dials': [(0, 64)], 'pattern': 22, 'flag': 0, 'start': 0x186A0, 'phase': 0.0, 'calls': 1500},
    {'dials': [(0, 77), (333, 76), (900, 120)], 'pattern': 15, 'flag': 1, 'start': 0x7FFFFFF0, 'phase': 1234567.0,
     'calls': 1800},
]


R, ON, OFF, H, S = KP_RUN, KP_KEY_ON, KP_KEY_OFF, KP_HOLD_SET, KP_STEP
KEY_PATHS = [
    # RUN off: keys pass on; RUN on: keys walked, a step sounds through the last key up, RUN off
    # releases it from its last voice down, then all-notes-off
    [(ON, 60, 90), (ON, 64, 80), (OFF, 60, 0), (OFF, 64, 0), (R, 1, 0), (ON, 60, 90), (ON, 67, 70),
     (S, 0, 0), (S, 1, 0), (OFF, 60, 0), (OFF, 67, 0), (S, 2, 0), (R, 0, 0)],
    # a key held across RUN on and off stays in the pool; its key-up after RUN off passes on
    [(ON, 62, 100), (R, 1, 0), (S, 0, 0), (R, 0, 0), (OFF, 62, 0), (R, 1, 0), (S, 1, 0)],
    # KB HOLD with RUN off: the key-up is swallowed, the voice keeps its key
    [(H, 1, 0), (ON, 60, 100), (OFF, 60, 0)],
    # KB HOLD with RUN on: the released key stays walked
    [(R, 1, 0), (H, 1, 0), (ON, 60, 100), (ON, 72, 40), (OFF, 60, 0), (OFF, 72, 0), (S, 0, 0), (S, 1, 0),
     (R, 0, 0)],
]

# (call, action, key or on/off), before the tick of that call. At dial 100 a half step is 96 calls or so.
# RUN's value is 0 off, 1 ARP, 2 POLY.
KEYS = [(0, R, 1), (150, ON, 60), (190, ON, 64), (260, OFF, 60), (300, ON, 67), (350, OFF, 64), (350, OFF, 67),
        (410, ON, 62), (415, ON, 62), (470, OFF, 62), (505, ON, 65)]
KEY_SYNC = [
    # off, the keys change nothing; on, the first key after all are up restarts the pattern
    {'dials': [(0, 100)], 'pattern': 0, 'flag': 1, 'start': 0x186A0, 'phase': 0.0, 'calls': 900, 'sync': 0, 'keys': KEYS},
    {'dials': [(0, 100)], 'pattern': 0, 'flag': 1, 'start': 0x186A0, 'phase': 0.0, 'calls': 900, 'sync': 1, 'keys': KEYS},
    # a preset, the dial moved while keys are down and at a restart
    {'dials': [(0, 110), (200, 90), (410, 120)], 'pattern': 7, 'flag': 1, 'start': 0x186A0, 'phase': 0.0, 'calls': 900,
     'sync': 1, 'keys': KEYS},
    # a key KB HOLD keeps stays down for KB SYNC too (what frees it is not run: see KB HOLD's release)
    {'dials': [(0, 100)], 'pattern': 0, 'flag': 1, 'start': 0x186A0, 'phase': 0.0, 'calls': 900, 'sync': 1,
     'keys': [(0, R, 1), (100, H, 1), (150, ON, 60), (200, ON, 64), (260, OFF, 60), (333, ON, 67), (500, OFF, 64),
              (500, OFF, 67)]},
    # RUN switched off and on twice, then POLY: each time it is on, the pattern restarts, KB SYNC off.
    # It has run before the key, as the Stage 4's has since its boot: a fresh player skips step 0
    {'dials': [(0, 100)], 'pattern': 0, 'flag': 1, 'start': 0x186A0, 'phase': 0.0, 'calls': 900, 'sync': 0,
     'keys': [(0, R, 1), (90, R, 0), (100, ON, 60), (205, R, 1), (500, R, 0), (640, R, 1), (700, R, 2),
              (760, OFF, 60), (790, ON, 60)]},
]


def main() -> int:
    ap_ = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawTextHelpFormatter)
    ap_.add_argument('tools', type=Path, help="nd-matrix-1's tools directory")
    ap_.add_argument('code', type=Path, help='content/firmware/ns4_bank0_CODE.bin')
    ns = ap_.parse_args()
    sys.dont_write_bytecode = True
    sys.path.insert(0, str(ns.tools))
    import arm_emu
    import ns4_arp_gate as ag
    import ns4_arp_presets as ap

    code = ns.code.read_bytes()
    emu = arm_emu.load_firmware(ns.code)
    emu.add_stub(CLOCK_PRE, lambda _e: 0)
    emu.add_stub(STUB, lambda _e: 0)
    emu.add_stub(ENG_STUB, lambda _e: 0)

    dial = [0]
    emu.add_stub(ap.READ_DIAL, lambda _e: dial[0])
    presets = [{'name': 'OFF', 'gate': 'E' * 16, 'pan': 'C' * 16}]
    for v in range(1, ap.PRESET_COUNT + 1):
        dial[0] = v
        p = ap.emulate_preset(emu, dial, v)
        assert p['acc'] == 0   # no preset has an accent
        s = ap.read_struct(code, v)
        presets.append({'name': s['name'], 'gate': ap.digits(p['gate'], ap.GATE_CHARS, p['steps']),
                        'pan': ap.digits(p['pan'], ap.PAN_CHARS, p['steps'])})
    # PATTERN off: the Glue writes all-zero words (0xC011DF58), every step 'E'; 16 steps
    assert ap.word_from(presets[0]['gate'], ap.GATE_CHARS) == 0
    compiled = compile_all(emu, ag, presets)

    runs = [run_scenario(emu, ag, sc, presets) for sc in SCENARIOS]
    law = range_law(emu)

    walks = []
    chords = [[60], [60, 64, 67], [40, 43, 47, 50], [36, 48, 55, 60, 64], [96, 100, 103]]   # the last folds
    # a spread of the (octaves, partial) pairs RANGE gives: none, a partial octave of one, two
    # and three notes, whole octaves, the top
    ranges = [(0, 0), (0, 1), (0, 3), (1, 0), (1, 2), (2, 3), (3, 0)]
    assert set(ranges) <= set(law)
    # the voice cap the listener passes: 0x80, or 1 in POLY under MONO / LEGATO (0xC0123BB8)
    # the walk codes the Glue writes (0 UP, 1 DOWN, 2 UP/DOWN, 4 RANDOM; 3 DOWN/UP is not
    # reachable), ZIG ZAG on for the three it acts on (RANDOM ignores it)
    walk_modes = [(0, 0), (1, 0), (2, 0), (4, 0), (0, 1), (1, 1), (2, 1)]
    for mode, cap in ((0, 0x80), (1, 0x80), (1, 1)):
        for direction, zigzag in walk_modes:
            for chord, keys in enumerate(chords):
                for (o, p) in ranges:
                    emu.write32(RANDOM_LCG, RANDOM_SEED)
                    emu.write32(RANDOM_LFSR, RANDOM_SEED)
                    for step in list(range(0, 12)) + [0x12345, 0xFFFFFFFF]:
                        notes = note_on(emu, mode, direction, zigzag, keys, o, p, step, cap)
                        walks.append((mode, direction, zigzag, chord, o, p, step, cap, notes))
    glue = glue_walk_fields(emu)
    paths = key_paths(emu, KEY_PATHS)
    syncs = sync_paths(emu, ag, presets)

    out = []
    out.append('// GENERATED by tools/ndm1_arp_oracle.py from the Stage 4 ARM firmware (OS v1.66) run on')
    out.append("// nd-matrix-1's unicorn harness; do not edit. See the tool for what each table is.")
    out.append('#pragma once')
    out.append('#include <cstdint>')
    out.append('')
    out.append('namespace nordvst::golden::synth_arp {')
    out.append('')
    out.append('// RANGE: the stored value v -> (octaves, partial notes), the Glue 0xC011BC50')
    out.append('inline constexpr std::uint32_t kRange[256] = {')
    out.append(words([x for pair in law for x in pair]))
    out.append('};')
    out.append('')
    out.append('// The clock scenarios: changes (call, dial) as pairs, the pattern, the grid flag [obj+0xC],')
    out.append('// the counter at call 0, the double phase [clock+0x48] before the first update, calls.')
    out.append(f'inline constexpr int kScenarioCount = {len(SCENARIOS)};')
    out.append('struct Scenario { int dials[3][2]; int changes; int pattern; int flag; std::uint64_t start;')
    out.append('                  double phase; int calls; const std::uint32_t* phases; const std::uint32_t* events;')
    out.append('                  int eventCount; };')
    for i, (phases, events) in enumerate(runs):
        out.append(f'// scenario {i}: the integer phase [clock+0x50] of the first {PHASE_CALLS} calls, lo and hi')
        out.append(f'inline constexpr std::uint32_t kPhase{i}[{len(phases)}] = {{')
        out.append(words(phases))
        out.append('};')
        out.append(f'// scenario {i}: events (call, on, index, pan, accent)')
        ev = [x for e in events for x in e] or [0]
        out.append(f'inline constexpr std::uint32_t kEvents{i}[{len(ev)}] = {{')
        out.append(words(ev))
        out.append('};')
    out.append('inline constexpr Scenario kScenarios[] = {')
    for i, sc in enumerate(SCENARIOS):
        d = sc['dials'] + [(0, 0)] * (3 - len(sc['dials']))
        dials = ', '.join(f'{{{a}, {b}}}' for a, b in d)
        out.append(f'    {{{{{dials}}}, {len(sc["dials"])}, {sc["pattern"]}, {sc["flag"]}, 0x{sc["start"]:x}ull, '
                   f'{sc["phase"]!r}, {sc["calls"]}, kPhase{i}, kEvents{i}, {len(runs[i][1])}}},')
    out.append('};')
    out.append('')
    out.append('// The Glue (0xC011BDB4): the walk direction [eng+0x20] for Edt_Syn_kArpDir 0..3, then the ZIG ZAG')
    out.append('// word [eng+0x2C] for Edt_Syn_kArpZigZag 0..1.')
    out.append(f'inline constexpr std::uint32_t kGlueWalk[{len(glue)}] = {{')
    out.append(words(glue))
    out.append('};')
    out.append('')
    out.append('// The note-on 0xC01E81DC (walk 0xC01DC280): mode (0 ARP, 1 POLY), direction (0 UP, 1 DOWN,')
    out.append('// 2 UP/DOWN, 4 RANDOM), ZIG ZAG, the chord (its kChords row; a 0 ends a short one), octaves,')
    out.append('// partial, step, the voice cap, voices, then (note, source) a voice. Velocities 64 + key')
    out.append('// position. RANDOM\'s generators start from their boot seeds at each step 0.')
    out.append('inline constexpr int kChords[5][5] = {'
               + ', '.join('{' + ', '.join(map(str, c + [0] * (5 - len(c)))) + '}' for c in chords) + '};')
    flat = []
    for mode, direction, zigzag, chord, o, p, step, cap, notes in walks:
        flat += [mode, direction, zigzag, chord, o, p, step, cap, len(notes)]
        for note, src in notes:
            flat += [note, src]
    out.append(f'inline constexpr int kWalkCount = {len(walks)};')
    out.append(f'inline constexpr std::uint32_t kWalks[{len(flat)}] = {{')
    out.append(words(flat))
    out.append('};')
    out.append('')
    out.append('// The key path: KB HOLD filter -> arp engine -> sink, a fresh pair a scenario. Per scenario its')
    out.append('// action count, then per action: the action (0 RUN on/off, 1 key-on key velocity, 2 key-off key,')
    out.append('// 3 KB HOLD on/off, 4 a step at the arp note index; three words), the pool (count, keys in press')
    out.append('// order), the events (count, then kind, key, velocity each): 0 all-notes-off, 1 a step\'s new')
    out.append('// voice, 2 a key-on passed on, 3 a key-off passed on or a voice released.')
    flat = []
    for run in paths:
        flat.append(len(run))
        for act, pool, events in run:
            flat += list(act) + [len(pool)] + pool + [len(events)] + [x for e in events for x in e]
    out.append(f'inline constexpr int kKeyPathCount = {len(paths)};')
    out.append(f'inline constexpr std::uint32_t kKeyPaths[{len(flat)}] = {{')
    out.append(words(flat))
    out.append('};')
    out.append('')
    out.append('// KB SYNC: KB HOLD filter -> gate filter -> its listener, the clock and the player. KB SYNC on or')
    out.append('// off; the dial changes and pattern as above; the keys: the call they come before, the action (0')
    out.append('// RUN: 0 off, 1 ARP, 2 POLY; 1 key-on, 2 key-off, 3 KB HOLD), the key or on/off; the events as above.')
    out.append('struct KeySync { int sync; int dials[3][2]; int changes; int pattern; int calls; int keys[12][3]; int keyCount;')
    out.append('                 const std::uint32_t* events; int eventCount; };')
    for i, events in enumerate(syncs):
        out.append(f'inline constexpr std::uint32_t kKeySyncEvents{i}[{5 * len(events)}] = {{')
        out.append(words([x for e in events for x in e]))
        out.append('};')
    out.append('inline constexpr KeySync kKeySync[] = {')
    for i, sc in enumerate(KEY_SYNC):
        dials = ', '.join(f'{{{a}, {b}}}' for a, b in sc['dials'] + [(0, 0)] * (3 - len(sc['dials'])))
        keys = ', '.join(f'{{{a}, {b}, {c}}}' for a, b, c in sc['keys'] + [(0, 0, 0)] * (12 - len(sc['keys'])))
        out.append(f'    {{{sc["sync"]}, {{{dials}}}, {len(sc["dials"])}, {sc["pattern"]}, {sc["calls"]},')
        out.append(f'     {{{keys}}}, {len(sc["keys"])}, kKeySyncEvents{i}, {len(syncs[i])}}},')
    out.append('};')
    out.append('')
    out.append('}  // namespace nordvst::golden::synth_arp')
    OUT.write_text('\n'.join(out) + '\n', encoding='utf-8', newline='\n')
    PATTERNS_OUT.write_text(patterns_header(presets, compiled), encoding='utf-8', newline='\n')
    print(f'{OUT}, {PATTERNS_OUT}: {len(presets)} patterns, {len(runs)} scenarios '
          f'({sum(len(e) for _, e in runs)} events), {len(walks)} steps, {len(paths)} key paths, {len(syncs)} KB SYNC')
    for events in syncs:
        print('  KB SYNC', [e[:3] for e in events])
    for run in paths:
        for act, pool, events in run:
            print(f'  {act} pool={pool} events={events}')
    return 0


if __name__ == '__main__':
    sys.exit(main())
