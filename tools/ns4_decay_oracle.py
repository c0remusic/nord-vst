#!/usr/bin/env python3
"""Where the SYNTH envelopes' DECAY ends on the Stage 4, from its firmware (OS v1.66): the ARM's words,
then the voice core's levels on them.

    uv run --with unicorn --with numpy python -B tools/ns4_decay_oracle.py ND_MATRIX_1_TOOLS FW SHARC-SYS \
        PNO_CORE2.bin PROGRAM.ns4p tests/golden/synth_decay_oracle.h

FW holds bank0_CODE.bin, bank0_SRAM.bin (ns4_os_unpack.py) and eeprom.bin, the four 64 KiB EEPROMs of a
factory restore. nd-matrix-1 is only read: its ARM harness (arm_screens, arm_edit_capture), its `sharc-sys`
binary and its `ns4_dsp_ldr.py dsp_image_3_PNO.bin --sram DIR` image. PROGRAM (an ANALOG layer A) is stored
in the EEPROM, so the firmware recalls it itself. "Smooth Lead" (Bank A) has the amp's DECAY at 127.

1. The ARM from reset. The decay's end is a word of its own, beside the rate: DM 0xE02F2 (amp), 0xE02F3
   (filter), 0xE02F6 (oscillator), + 32 per layer: -0.5 for a DECAY of 0..126 and +0.5 at 127. It goes
   out while the machine starts, with the recall's other envelope words, which nd-matrix-1's captures begin
   after; then at each move of DECAY (the oscillator's only when it changes). Checked here for every
   value on layer A, and around 127 on the two others.
2. The core, from its image, on every word the ARM sent it: the key down for HOLD passes, then up. The
   level of each envelope, and the records' thresholds, are read every pass.
"""

import struct
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

sys.dont_write_bytecode = True

NAMES = ("amp", "filter", "osc")
CORE = ("PNO", 2, 2)                        # the voice core: chip, path, core
DECAY_ID = (0x12F, 0x13A, 0x120)            # Edt_Syn_kAmpEnvDcy, kFltEnvDcy, kOscEnvDcy
OSC_ATTACK_ID, OSC_ATTACK = 0x11F, 32       # Edt_Syn_kOscEnvAtk, moved for its envelope to reach its decay
RATE = (0xE001A, 0xE001D, 0xE0020)          # strip 0: attack, decay, release of each envelope
END = (0xE02F2, 0xE02F3, 0xE02F6)           # layer A's common words 10, 11, 14
LAYER = 32                                  # common words a layer
LEVEL = (0xC1174, 0xC1180, 0xC118E)         # slot 0's three chains (nd-matrix-1 synth-adr-and-strip-law.md)
THRESHOLD = (0xC0DCE, 0xC0DE2, 0xC0DEE)     # their decay records' third word
METER = 0xC1DDC                             # the level bytes the ARM reads back (0xC01B1840), slot 0's the lowest
KEY = 60
ON, HOLD, RELEASE = 3000, 24000, 1000       # the words smooth over some 2 600 passes first
FIRST, UP = ON + 1, HOLD - 1                # a key on acts after its pass's step, a key off before (w2_env.h's too)
CASES = ((0, 32, 64), (40, 127, 127), (64, 16, 0))         # DECAY of the three, after the program's own
MOVE = (32, 127, 32), (127, 32, 127)        # DECAY moved under the held key, from and to (printed, not written)
HEAD, STEP = 24, 250                        # the passes kept: the first of each phase, then one in STEP


def f32(u):
    return struct.unpack("<f", struct.pack("<I", u))[0]


def stored_twice(blob, program, name):
    """The EEPROM blob with `program` in both copies of the stored state (arm_program_load.build_image
    writes one, at clusters this restore does not read)."""
    import arm_program_load as apl
    import arm_store as st

    images = [bytearray(i) for i in st.split_image(blob)]
    for base in (0xC0, 0x440):
        old = b"".join(images[0][base + 4 + k * 128:base + (k + 1) * 128] for k in range(7))
        pages = st.pack_clusters(apl.patch_stream(bytes(old), program, name))
        for k in range(7):
            images[0][base + 4 + k * 128:base + (k + 1) * 128] = pages[4 + k * 128:(k + 1) * 128]
    return st.join_image([bytes(i) for i in images])


def core_words(messages):
    """The (address, word) of the messages to the core."""
    return [(m.dm_word, m.word2) for m in messages if (m.chip, m.path, m.core) == CORE]


def recall(fw, program):
    """The ARM from reset to the recalled `program`, its state kept: (session, its synth layers, the words it sent
    the core, how many of them at boot, play(ticks, midi): the words of those ticks)."""
    import arm_bulk_tables as abt
    import arm_dsp_capture as cap
    import arm_edit_capture as ec
    import arm_keydown as kd
    import arm_pass_script as ps
    import arm_screens as sc
    import arm_steady as st
    import arm_voice_gate as vg

    session = sc.Session(fw / "bank0_CODE.bin", fw / "bank0_SRAM.bin")
    session.load_eeproms(stored_twice((fw / "eeprom.bin").read_bytes(), program.read_bytes(), program.stem[:23]))
    emu = session.emu
    kd.install_board_present(emu)
    abt.real_port_capture(emu)
    assert session.boot() == st.MAIN_LOOP
    load = core_words(emu.messages)
    emu.clear_messages()
    in_boot = len(load)
    rig = kd.Rig(emu, kd.Uart2().install(emu))
    emu.install_dsp_ports()
    cap.install_dsp_ack(emu)
    vg.install_spi_neutral(emu)

    def play(ticks, midi=None):
        rows = map(cap.parse_row, cap.run_phase(rig, ticks, "x", midi and (lambda: rig.send(midi))))
        return [(r["dm"], r["w2"]) for r in rows if (r["chip"], r["path"], r["core"]) == CORE]

    load += play(900)
    ps.ensure_scratch(emu)
    layers = [s for s in ec.first_store_per_layer(ec.find_stores(emu)) if ec.value_cell(emu, s.address, DECAY_ID[0])]
    session.load_state(session.state_bytes())
    return session, layers, load, in_boot, play


def arm(fw, program):
    """(stored DECAYs, the words from reset to the recalled program, {(envelope, value): words}, key words)."""
    import arm_dsp_capture as cap
    import arm_edit_capture as ec
    import arm_keydown as kd

    session, layers, load, in_boot, play = recall(fw, program)
    emu = session.emu
    stored = [emu.read32(ec.value_cell(emu, layers[0].address, i)) for i in DECAY_ID]

    last = dict(load)
    for n, (end, rate, v) in enumerate(zip(END, RATE, stored)):
        assert last[end] == end_word(v) and last[rate + 1] == rate_word(v), (NAMES[n], v, hex(last[end]))
        sent = [w for a, w in load[:in_boot] if a == end]
        print(f"{NAMES[n]}: DECAY {v} stored, the recall's end word {f32(last[end]):+g} (the start's, in order: "
              f"{', '.join('%+.4f' % f32(w) for w in sent)})")
    key = play(40, kd.note_on(KEY, cap.VELOCITY)), play(40, kd.note_off(KEY))
    session.reset()

    edits = {}
    for n, (end, edit) in enumerate(zip(END, DECAY_ID)):
        for k, layer in enumerate(layers):
            now = last[end + LAYER * k]
            for v in range(128) if k == 0 else (0, 126, 127, 126):
                during, after, err = ec.apply_value(emu, layer.address, edit, v << 16)   # dispatched as the panel's knob is
                words = core_words(during + after)
                now = dict(words).get(end + LAYER * k, now)
                assert not err and now == end_word(v), (NAMES[n], k, v, hex(now), err)
                if k == 0:
                    edits[n, v] = words
    during, _, _ = ec.apply_value(emu, layers[0].address, OSC_ATTACK_ID, OSC_ATTACK << 16)
    load += core_words(during)
    print(f"every DECAY 0..126 ends at -0.5, 127 at +0.5: the three envelopes, {len(layers)} layers")
    return stored, load, edits, key


def end_word(v):
    return 0x3F000000 if v == 127 else 0xBF000000


def rate_word(v):
    return (v - 64) << 24 & 0xFFFFFFFF


def core(exe, image, load, key, moves=(), passes=ON + HOLD + RELEASE):
    """Every pass's levels, thresholds (3 + 3 words) and slot 0's level byte; `moves` are (pass, words)."""
    import numpy as np

    taps = (*LEVEL, *THRESHOLD, METER)
    events = [(ON, key[0]), (ON + HOLD, key[1]), *moves]
    with tempfile.TemporaryDirectory() as tmp:
        flat, at, out = (Path(tmp) / n for n in ("load", "at", "tap"))
        flat.write_text("".join(f"0 {a:#x} {w:#010x}\n" for a, w in load))
        at.write_text("".join(f"{p} {a:#x} {w:#010x}\n" for p, ws in sorted(events, key=lambda e: e[0]) for a, w in ws))
        cmd = [exe, image, "--passes", str(passes), "--warmup", "0", "--epdma", "--script-flat", str(flat),
               "--script-at", f"0:{at}"]
        for a in taps:
            cmd += ["--tap", f"{a:#x}:1"]
        r = subprocess.run([*cmd, "--tap-out", str(out)], capture_output=True, text=True, check=False)
        assert "tap:" in r.stdout, r.stdout[-600:] + r.stderr[-600:]
        return np.fromfile(out, dtype="<u4").reshape(-1, len(taps))


def kept():
    """The passes kept, from FIRST: the first HEAD of the note and of the release, and one in STEP."""
    n = HOLD + RELEASE - 1
    return [p for p in range(n) if p < HEAD or p % STEP == 0 or 0 <= p - UP < HEAD]


def main(tools, fw, exe, image, program, out):
    sys.path.insert(0, tools)
    program = Path(program)
    stored, load, edits, key = arm(Path(fw), program)
    last = dict(load)
    knob = lambda a: ((last[a] + 0x40000000) & 0xFFFFFFFF) >> 24
    attack, release = [knob(a) for a in RATE], [knob(a + 2) for a in RATE]
    decays = [tuple(stored), *CASES]

    def moved(decay):
        return [w for n, v in enumerate(decay) for w in edits[n, v]]

    half = ON + HOLD // 4
    jobs = [(load, ()), *((load + moved(d), ()) for d in CASES), (load + moved(MOVE[0]), [(half, moved(MOVE[1]))])]
    with ThreadPoolExecutor(3) as pool:
        runs = list(pool.map(lambda j: core(exe, image, j[0], key, j[1]), jobs))

    ends = set()
    for decay, t in zip(decays, runs):
        for n, v in enumerate(decay):
            y = [f32(int(u)) for u in t[:, n]]
            thr = t[ON - 1:, 3 + n]
            assert (thr == thr[0]).all()    # smoothed by then, and still at the end
            ends.add((v == 127, int(thr[0])))
            top = y.index(max(y))
            assert all(b <= a for a, b in zip(y[top:], y[top + 1:]))   # it never rises again
            print(f"{NAMES[n]} DECAY {v}: peak {max(y):.7f} at pass {top - ON}, held to {y[ON + HOLD - 1]:.7g}, "
                  f"the slot's level byte then {int(t[ON + HOLD - 1, 6]) & 0xFF}")
    assert len(ends) == 2, ends
    ends = dict(ends)
    print(f"the thresholds: {f32(ends[False]):.7g} for a DECAY of 0..126, {f32(ends[True]):.7g} at 127")
    t = runs[-1]
    for n, (a, b) in enumerate(zip(*MOVE)):
        print(f"{NAMES[n]} DECAY {a} moved to {b} under the key: " +
              ", ".join(f"{p - half:+d} {f32(int(t[p, n])):.4g}" for p in (half - 1, half + 100, half + 500, half + 2500, ON + HOLD - 1)))

    passes = kept()
    with open(out, "w", encoding="utf-8", newline="\n") as f:
        f.write("// Generated by tools/ns4_decay_oracle.py from the Nord Stage 4 OS v1.66: its ARM's words for the\n"
                f"// program \"{program.stem}\" and for DECAY moved, then PNO core 2's levels on them. Do not edit. The\n"
                "// firmware itself is not here: only the words its envelopes compute.\n"
                "#pragma once\n\n#include <cstdint>\n\nnamespace golden::decay {\n\n"
                "// The decay record's threshold, settled: of a DECAY of 0..126, and of 127.\n"
                f"inline constexpr std::uint32_t kEnd = 0x{ends[False]:08X}, kHoldEnd = 0x{ends[True]:08X};\n\n"
                f"inline constexpr int kHold = {UP};   // passes, then the key is up\n"
                "// Per envelope: amp, filter, oscillator.\n"
                f"inline constexpr int kAttack[3] = {{{', '.join(map(str, attack))}}}, "
                f"kRelease[3] = {{{', '.join(map(str, release))}}};\n"
                f"inline constexpr int kCases = {len(decays)}, kKept = {len(passes)};\n"
                f"inline constexpr int kDecay[kCases][3] = {{{', '.join('{%d, %d, %d}' % d for d in decays)}}};\n"
                "// The passes kept, from the note's first.\n"
                f"inline constexpr int kPass[kKept] = {{\n{rows(passes, '%d', 18)}}};\n"
                "// [case][envelope][kept pass]: the level's word.\n"
                "inline constexpr std::uint32_t kLevel[kCases][3][kKept] = {\n")
        assert all(int(t[FIRST - 1, n]) == 0 != int(t[FIRST, n]) for t in runs for n in range(3))
        for t in runs[:len(decays)]:
            f.write("    {\n" + "".join("    {\n" + rows([int(t[FIRST + p, n]) for p in passes], "0x%08X", 10)
                                        + "    },\n" for n in range(3)) + "    },\n")
        f.write("};\n\n}  // namespace golden::decay\n")


def rows(values, fmt, width):
    cells = [fmt % v for v in values]
    return "".join("        " + ", ".join(cells[i:i + width]) + ",\n" for i in range(0, len(cells), width))


if __name__ == "__main__":
    main(*sys.argv[1:])
