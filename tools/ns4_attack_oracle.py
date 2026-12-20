#!/usr/bin/env python3
"""Whether the key's velocity slows the amp's ATTACK in SYNTH ANALOG on the Stage 4, from its firmware (OS v1.66).

    uv run --with unicorn --with numpy python -B tools/ns4_attack_oracle.py ND_MATRIX_1_TOOLS FW SHARC-SYS \
        PNO_CORE2.bin PROGRAM.ns4p tests/golden/synth_attack_oracle.h

The arguments are ns4_decay_oracle.py's, whose harness this is.

1. The ARM from reset. The voice core reads, at each note, a word of a table of 129 the ARM fills per layer
   slot (0xC01BBE4C): its bits 16..23 are the attack index of velocity 0. An ANALOG wave sets it to -64, the
   fastest, whatever the wave (0xC00171F4..0xC00173C0, a constant). Checked here: the three layers' tables
   after the recall, and that no edit the layers' stores hold, tried once at its ends and middle on the first
   layer that takes it, writes another word there. The menus' two velocity curves (MIDI, aux keyboard) are
   in none of those stores.
2. The core, on every word the ARM sent it and its own words for the key at each velocity: the first
   level of the amp envelope, which is its attack's step, for each ATTACK and each VELOCITY of the envelope.
   With the table at 0, as the image has it before the ARM writes, the velocity does scale the attack.
"""

import csv
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

sys.dont_write_bytecode = True

import ns4_decay_oracle as base

TABLE, ENTRIES = 0xB16C2, 129               # slot 0's; a slot after the other
SLOTS = (0, 2, 4)                           # layers A, B, C
UNSCALED = 0x00C00000                       # -64 in bits 16..23, 0 in the release's 8..15
ATTACK_ID, VELOCITY_ID = 0x12E, 0x131       # Edt_Syn_kAmpEnvAtk, kAmpEnvVel
ATTACKS, VELOCITIES, SETTINGS = (0, 22, 45, 63, 100), (1, 40, 64, 100, 127), (0, 1, 2, 3)


def arm(tools, fw, program):
    """(the words to the recalled program, {(edit, value): words}, {velocity: the key's words})."""
    import arm_edit_capture as ec
    import arm_keydown as kd

    session, layers, load, _, play = base.recall(fw, program)
    emu, layer = session.emu, layers[0].address
    last = dict(load)
    for s in range(6):
        words = {last.get(TABLE + s * ENTRIES + i) for i in range(ENTRIES)}
        print(f"slot {s}: {' '.join(map(hex, words))}")
        assert s not in SLOTS or words == {UNSCALED}

    def edit(i, v, store=layer):
        during, after, err = ec.apply_value(emu, store, i, v << 16 & 0xFFFFFFFF)
        assert not err, (hex(i), v, err)
        return base.core_words(during + after)

    stores = ec.first_store_per_layer(ec.find_stores(emu))
    with open(Path(tools).parent / "docs/research/arm-edit-params.csv", encoding="utf-8") as f:
        params = [(int(r["id"], 16), r["name"], max(int(r["min"]), -1000), min(int(r["max"]), 1000)) for r in csv.DictReader(f)]
    swept = set()
    for s in stores:
        for i, name, lo, hi in params:
            if name in swept or not ec.value_cell(emu, s.address, i):
                continue
            swept.add(name)
            for v in (lo, (lo + hi) // 2, hi):
                bad = [(hex(a), hex(w)) for a, w in edit(i, v, s.address)
                       if TABLE <= a < TABLE + ENTRIES * 6 and w != UNSCALED]
                assert not bad, (s.kind, s.layer, name, v, bad[:3])
            session.reset()
    print(f"the three layers' tables hold {UNSCALED:#010x}; {len(swept)} edits leave them so:")
    print("  " + " ".join(sorted(swept)))

    edits = {(i, v): edit(i, v) for i, values in ((ATTACK_ID, ATTACKS), (VELOCITY_ID, SETTINGS)) for v in values}
    keys = {}
    for v in VELOCITIES:
        session.reset()
        keys[v] = play(40, kd.note_on(base.KEY, v))
    return load, edits, keys


def main(tools, fw, exe, image, program, out):
    sys.path.insert(0, tools)
    program = Path(program)
    load, edits, keys = arm(tools, Path(fw), program)
    scaled = [(TABLE + i, 0) for i in range(ENTRIES)]
    jobs = {(s, a, v): load + edits[VELOCITY_ID, s] + edits[ATTACK_ID, a]
            for s in SETTINGS for a in ATTACKS for v in VELOCITIES}
    jobs |= {("table at 0", a, v): load + edits[ATTACK_ID, a] + scaled for a in ATTACKS for v in VELOCITIES}
    with ThreadPoolExecutor(3) as pool:
        first = dict(zip(jobs, pool.map(
            lambda j: int(base.core(exe, image, j[1], (keys[j[0][2]], []), passes=base.FIRST + 1)[base.FIRST, 0]), jobs.items())))
    print("ATTACK by velocity", VELOCITIES)
    for s in (*SETTINGS, "table at 0"):
        for a in ATTACKS:
            print(f"  {s} ATTACK {a}:", " ".join(f"{base.f32(first[s, a, v]):.6g}" for v in VELOCITIES))
    assert all(first[s, a, v] == first[0, a, 127] for s in SETTINGS for a in ATTACKS for v in VELOCITIES)
    assert any(first["table at 0", a, v] != first[0, a, 127] for a in ATTACKS for v in VELOCITIES)

    grid = lambda s: "".join("    {" + ", ".join(f"0x{first[s, a, v]:08X}" for v in VELOCITIES) + "},\n" for a in ATTACKS)
    with open(out, "w", encoding="utf-8", newline="\n") as f:
        f.write("// Generated by tools/ns4_attack_oracle.py from the Nord Stage 4 OS v1.66: its ARM's words for the\n"
                f"// program \"{program.stem}\", for ATTACK moved and for the key at each velocity, then PNO core 2's first\n"
                "// amp envelope level on them. Do not edit.\n"
                "#pragma once\n\n#include <cstdint>\n\nnamespace golden::attack {\n\n"
                f"inline constexpr int kAttacks = {len(ATTACKS)}, kVelocities = {len(VELOCITIES)};\n"
                f"inline constexpr int kAttack[kAttacks] = {{{', '.join(map(str, ATTACKS))}}};\n"
                f"inline constexpr int kVelocity[kVelocities] = {{{', '.join(map(str, VELOCITIES))}}};\n"
                "// [ATTACK][velocity]: the first level's word, the same at the envelope's VELOCITY 0 to 3.\n"
                f"inline constexpr std::uint32_t kFirst[kAttacks][kVelocities] = {{\n{grid(0)}}};\n"
                "// The same with the core's table at 0, its image's, before the ARM writes it.\n"
                f"inline constexpr std::uint32_t kTableAtZero[kAttacks][kVelocities] = {{\n{grid('table at 0')}}};\n"
                "\n}  // namespace golden::attack\n")


if __name__ == "__main__":
    main(*sys.argv[1:])
