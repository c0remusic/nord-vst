"""Capture the Wave 2 oscillator goldens in the SHARC oracle (wave2-port ticket 18).

The channel routine 0x12142D (channel 0, I2 = 0xC23C2) turns the pitch increment DM(0xC23A5) into
four samples per lane and pass: two oscillators (0x12474C, a phase-accumulator saw with a
two-sided parabolic correction at the wrap), each lane mixed with the other lane's, then scaled
(docs/research/wave2-firmware.md 2.2.14). Later routines of the same pass rewrite its output
words in place (DM(0xC23B3..0xC23BA)), so the output is read from the routine itself: a trace of
its last instruction (0x1214CE, after its four stores), R0..R3 and S0..S3 of the PEx and PEy lanes.

The cases are those of `w2_pitch.py` (same words, same key on / off). Per pass from 2496 to 4499
it records the eight output words (lane 0 samples 0..3, then lane 1) and the oscillators'
phases DM(0xC23AB..0xC23AE) (oscillator 1 lanes 0 / 1, oscillator 2 lanes 0 / 1).

    py -3.13 -I tools/wave2/w2_osc.py SHARC_ORG_EXE W2_VOICE_CORE_SRAM --json OUT
    py -3.13 -I tools/wave2/w2_osc.py SHARC_ORG_EXE W2_VOICE_CORE_SRAM --check GOLDEN [--case NAME]
"""

from __future__ import annotations

import argparse
import csv
import hashlib
import json
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
from w2_pitch import (AMOUNT, AMOUNT_WORDS, BOOT, CHANGE_PASS, FIRST, HOLD, KEY, KEY_OFF, OFF_PASS,  # noqa: E402
                      ON_PASS, ORACLE, PASSES, PITCH_DEPTH, ROUTE, key_on)
from w2_pitch import cases as pitch_cases  # noqa: E402

CHANNEL = 0xC23C2  # I2 of channel 0
PHASES = 0xC23AB
# Channel 0's oscillator word and the last instruction of each routine it can hold (ticket 31).
OSC_WORD = 0xC1B0A
LAST = {0x12142D: 0x1214CE, 0x120B1D: 0x120BF7, 0x120FB5: 0x121104, 0x1216B0: 0x12176A, 0x1249A2: 0x1249AD,
        0x121105: 0x12128F, 0x1214CF: 0x1215CB, 0x1215CC: 0x1216AF,
        0x122B5E: 0x122CDF, 0x121E16: 0x121F95,
        0x121F96: 0x12214A, 0x1222EB: 0x122514, 0x122515: 0x1227D7, 0x123277: 0x123534, 0x123535: 0x1238A1, 0x1238A2: 0x123B21, 0x1227D8: 0x122997, 0x122998: 0x122B5D, 0x122CE0: 0x122E81, 0x122E82: 0x123035, 0x123036: 0x123276, 0x120BF8: 0x120D86, 0x120D87: 0x120FB4, 0x121290: 0x12142C, 0x121CD0: 0x121E15, 0x121AEF: 0x121B46, 0x121B47: 0x121C67, 0x12176B: 0x121883, 0x121884: 0x1219B3, 0x1219B4: 0x121AEE, 0x121C68: 0x121CCF, 0x123B22: 0x123DF7, 0x123DF8: 0x12406E}
# 0x121105 reads two words the modulation routine 0x125E59 stores each pass, DM(0xC23CB..0xC23CE)
# (ticket 37): their values at the end of each pass are recorded as "shape".
# 0x1214CF reads DM(0xC23BB + lane) (ticket 40), recorded the same way, two words.
SHAPED = {0x121105: (0xC23CB, 4), 0x1214CF: (0xC23BB, 2), 0x1215CC: (0xC23CB, 4), 0x122B5E: (0xC23BB, 2), 0x121E16: (0xC23BB, 2), 0x121F96: (0xC23BB, 2), 0x1222EB: (0xC23BB, 2), 0x122515: (0xC23BB, 2), 0x123277: (0xC23BB, 2), 0x123535: (0xC23BB, 2), 0x1238A2: (0xC23BB, 2), 0x1227D8: (0xC23BB, 2), 0x122998: (0xC23BB, 2), 0x122CE0: (0xC23BB, 2), 0x122E82: (0xC23BB, 2), 0x123036: (0xC23BB, 2), 0x120BF8: (0xC23BB, 2), 0x120D87: (0xC23BB, 2), 0x121290: (0xC23BB, 2), 0x121CD0: (0xC23BB, 2), 0x12176B: (0xC23BB, 2), 0x121884: (0xC23BB, 2), 0x1219B4: (0xC23BB, 2), 0x123B22: (0xC23BB, 2), 0x123DF8: (0xC23BB, 2)}
# 0x1249A2 stores R0 = 0 to the four samples of each lane and leaves R1..R3 as they were: its
# samples are R0 / S0, four times (ticket 35).
STORES_R0 = {0x1249A2}
# The noise routines draw from one LCG state for all channels, DM(0xC3A6A..0xC3A6B): steps per call
# (ticket 59). The case records the state channel 0's call finds: the end of the pass before,
# advanced by the calls traced before it in this pass.
NOISY = {0x121AEF: 4, 0x121B47: 8, 0x121C68: 4}
# 0x121C68 smooths its draws through DM(-5 + l, I2), DM(0xC23BD..0xC23BE) for channel 0: recorded at
# the end of pass FIRST - 1 (ticket 94).
SMOOTH = 0xC23BD
# 0x121B47's rows (channel 0: DM(DM(0xC121F) - 32), 10 x 2) and counter DM(0xC23C7..0xC23C8), at the
# end of pass FIRST - 1, with the DC blocker's state, which the unseeded passes before set: the
# test starts from them (ticket 60).
PINK_ROWS, PINK_COUNT, PINK_DC = 0xC28E2, 0xC23C7, 0xC2682  # and its DC blocker's x, y
NOISE, NOISE_MUL, NOISE_ADD = 0xC3A6A, 0x0BB38435, 0x3619636B
# The stacked routines keep their phases in a table of their own, DM(DM(0xC121E) - 32 + 2o + l),
# 0xC26E2.. for channel 0, which starts at the image's values; recorded at the end of pass
# FIRST - 1 and of the last pass (ticket 61).
STACK, STACKED = 0xC26E2, {0x12176B, 0x121884, 0x1219B4}
# 0x121F96 ends on a DC blocker whose four samples are R6..R9 / S6..S9 (ticket 44).
FIRST_REG = {0x121F96: 6, 0x122515: 6, 0x120BF8: 6}
# The words a bank 0 wave 0 panel edit changes against the boot (ticket 30): the routine word
# (count 5) and four key-on start-level flags.
WAVE0 = {OSC_WORD: 0x85120B1D, 0xC20AA: 1, 0xC20AB: 1, 0xC20BA: 1, 0xC20BB: 1}
# A bank 0 wave 1 edit changes the routine word only (ticket 32).
WAVE1 = {OSC_WORD: 0x85120FB5}
# Bank 0 wave 2 writes the boot's routine with another count byte; wave 3 writes its routine, the
# pulse width word and the output gain of channels 0..2 (ticket 33).
WAVE2 = {OSC_WORD: 0x8512142D}
# Dual modes 1..3 (CC 39; mode 0 is the boot's record): channel 0's ratios DM(0xC1D8A..0xC1D8D),
# mix DM(0xC1D9A..0xC1DA1) and output gain DM(0xC1DBA..0xC1DBB) after a bank 0 dual edit, as the
# ARM writes them (run, ticket 80); banks 1 and 2 the same for the modes run, banks 3 and 4 none.
_DUAL_MIX = {0xC1D9A: 0x3F6C835E, 0xC1D9B: 0x3F6C835E, 0xC1D9C: 0x3EC3EF15, 0xC1D9D: 0x3EC3EF15}
_DUAL_MIX4 = _DUAL_MIX | {0xC1D9E: 0x3F6C835E, 0xC1D9F: 0x3F6C835E, 0xC1DA0: 0x3EC3EF15, 0xC1DA1: 0x3EC3EF15,
                          0xC1DBA: 0x3E3504F3, 0xC1DBB: 0x3E3504F3}
DUAL = {1: {0xC1D8A: 0x3F8025E1, 0xC1D8B: 0x3F7FB44E} | _DUAL_MIX,
        2: {0xC1D8A: 0x3F804BCB, 0xC1D8B: 0x3F7F68BE, 0xC1D8C: 0x3F7FCDEE, 0xC1D8D: 0x3F80193B} | _DUAL_MIX4,
        3: {0xC1D8A: 0x3F8071C5, 0xC1D8B: 0x3F7F1D3F, 0xC1D8C: 0x3F7FB44E, 0xC1D8D: 0x3F8025E1} | _DUAL_MIX4}
WAVE3 = {OSC_WORD: 0x861216B0, 0xC1D46: 0x40000000, 0xC1DBA: 0x3E333333, 0xC1DBB: 0x3E333333,
         0xC1DEC: 0x3E333333, 0xC1DED: 0x3E333333, 0xC1E1E: 0x3E333333, 0xC1E1F: 0x3E333333}
# Waves 4 and 5: the same routine, another width and gain (ticket 34).
WAVE4 = {OSC_WORD: 0x851216B0, 0xC1D46: 0x2AAAAAC0, 0xC1DBA: 0x3E4CCCCD, 0xC1DBB: 0x3E4CCCCD,
         0xC1DEC: 0x3E4CCCCD, 0xC1DED: 0x3E4CCCCD, 0xC1E1E: 0x3E4CCCCD, 0xC1E1F: 0x3E4CCCCD}
WAVE5 = {OSC_WORD: 0x861216B0, 0xC1D46: 0x0CCCCCD0}
# Wave 6 writes the routine word only (ticket 35).
WAVE6 = {OSC_WORD: 0x851249A2}
# Wave 7 writes the routine word only (ticket 37).
WAVE7 = {OSC_WORD: 0x87121105}
# Wave 8 writes the routine word only (ticket 40).
WAVE8 = {OSC_WORD: 0x851214CF}
# Wave 9 writes the routine word only (ticket 41).
WAVE9 = {OSC_WORD: 0x851215CC}
# Wave 10 writes the routine word only (ticket 42).
WAVE10 = {OSC_WORD: 0x85122B5E}
# Wave 19 writes the routine word only (ticket 42's sweep).
WAVE19 = {OSC_WORD: 0x8D121E16}
WAVE20 = {OSC_WORD: 0x8E121F96}
WAVE21 = {OSC_WORD: 0x8F1222EB}
# Waves 22..24: one routine, three widths (and wave 22's, 23's output gains).
WAVE22 = {OSC_WORD: 0x90122515, 0xC1D46: 0x40000000, 0xC1DBA: 0x3E333333, 0xC1DBB: 0x3E333333,
          0xC1DEC: 0x3E333333, 0xC1DED: 0x3E333333, 0xC1E1E: 0x3E333333, 0xC1E1F: 0x3E333333}
WAVE23 = {OSC_WORD: 0x91122515, 0xC1D46: 0x55555580, 0xC1DBA: 0x3E4CCCCD, 0xC1DBB: 0x3E4CCCCD,
          0xC1DEC: 0x3E4CCCCD, 0xC1DED: 0x3E4CCCCD, 0xC1E1E: 0x3E4CCCCD, 0xC1E1F: 0x3E4CCCCD}
WAVE24 = {OSC_WORD: 0x92122515, 0xC1D46: 0x73333300}
WAVE25 = {OSC_WORD: 0x93123277}
WAVE26 = {OSC_WORD: 0x94123535}
WAVE27 = {OSC_WORD: 0x951238A2}
WAVE28 = {OSC_WORD: 0x961227D8}
WAVE29 = {OSC_WORD: 0x97122998}
WAVE30 = {OSC_WORD: 0x98122CE0}
WAVE31 = {OSC_WORD: 0x99122E82}
WAVE33 = {OSC_WORD: 0x9B123036}
WAVE34 = {OSC_WORD: 0x9C120BF8}
WAVE35 = {OSC_WORD: 0x9D120D87}
WAVE36 = {OSC_WORD: 0x9E121290}
WAVE37 = {OSC_WORD: 0x9F121CD0}
WAVE38 = {OSC_WORD: 0xA0121AEF}
WAVE39 = {OSC_WORD: 0xA1121B47}
# The control block's modulation words (ticket 95): the third envelope's depth DM(0xC1CF4) and its
# offset depths DM(0xC1B1E) / DM(0xC1B20) as CC 44 = 64 leaves them (ticket 16); the LFO's depth
# DM(0xC1CF2), CC 78's word at CC 109 = 50 (2.2.63); the LFO's value, which 0x1266B3 loads from the
# exchange block, DM(DM(0xC0205) + 0x40) (0xC0100 in the oracle), into DM(0xC2282).
CTRL_ENV = {0xC1CF4: 0x3F800000, 0xC1B1E: 0x00000000, 0xC1B20: 0xBF800000}
LFO_DEPTH, LFO_IN = 0xC1CF2, 0xC0140
# Wave 43 writes the routine word only (ticket 94's run).
WAVE43 = {OSC_WORD: 0x86121C68}
# Bank 1 (FM, ticket 96): each wave's words from w2_fm_words.py's run of the ARM, those that differ
# from the boot's. Their phases live at DM(0xC26F2..0xC2701) (DM(-22, I3) - 16 for channel 0).
FM_WORDS = HERE.parents[1] / "docs/research/data/wave2/fm-words.json"
FM_PHASES, FM_ROUTINES = 0xC26F2, {0x123B22, 0x123DF8}


def fm_wave(wave: int) -> dict[int, int]:
    data = json.loads(FM_WORDS.read_text())
    words = {int(a, 16): int(v, 16) for a, v in (data["common"] | data["waves"][str(wave)]).items()}
    boot = {int(t[1], 16): int(t[2], 16) for t in (line.split() for line in BOOT.read_text().splitlines()) if len(t) == 3}
    return {a: v for a, v in sorted(words.items()) if boot.get(a) != v}
# Waves 13..17: the routine 0x12176B with three frequency multiples DM(0xC1D32..0xC1D34), the ratios
# of its oscillators 2 and 3, the mix and the output gain of channels 0..2 (ticket 61; the words that
# differ from the boot's, read from one run of edits).
WAVE13 = {0xC1B0A: 0x8712176B, 0xC1D32: 0x3F800000, 0xC1D33: 0x40000000, 0xC1D34: 0x3DCCCCCD, 0xC1D8C: 0x3F811D26, 0xC1D8D: 0x3F7DCAA0, 0xC1D8E: 0x3F811D26, 0xC1D8F: 0x3F7DCAA0, 0xC1D9E: 0x3F59999A, 0xC1DA0: 0x3F59999A, 0xC1DA2: 0x00000000, 0xC1DA3: 0x00000000, 0xC1DA4: 0x00000000, 0xC1DA5: 0x00000000, 0xC1DBA: 0x3E3504F3, 0xC1DBB: 0x3E3504F3, 0xC1DBE: 0x3F811D26, 0xC1DBF: 0x3F7DCAA0, 0xC1DC0: 0x3F811D26, 0xC1DC1: 0x3F7DCAA0, 0xC1DD0: 0x3F59999A, 0xC1DD4: 0x00000000, 0xC1DD5: 0x00000000, 0xC1DD6: 0x00000000, 0xC1DD7: 0x00000000, 0xC1DEC: 0x3E3504F3, 0xC1DED: 0x3E3504F3, 0xC1DF0: 0x3F811D26, 0xC1DF1: 0x3F7DCAA0, 0xC1DF2: 0x3F811D26, 0xC1DF3: 0x3F7DCAA0, 0xC1E03: 0x3F59999A, 0xC1E06: 0x00000000, 0xC1E07: 0x00000000, 0xC1E08: 0x00000000, 0xC1E09: 0x00000000, 0xC1E1E: 0x3E3504F3, 0xC1E1F: 0x3E3504F3}
WAVE14 = {0xC1B0A: 0x8812176B, 0xC1D32: 0x3F800000, 0xC1D33: 0x40000000, 0xC1D34: 0x3F000000, 0xC1D8C: 0x3F811D26, 0xC1D8D: 0x3F7DCAA0, 0xC1D8E: 0x3F811D26, 0xC1D8F: 0x3F7DCAA0, 0xC1D9A: 0x3F666666, 0xC1D9C: 0x3F666666, 0xC1D9E: 0x3F59999A, 0xC1DA0: 0x3F59999A, 0xC1DA2: 0x00000000, 0xC1DA3: 0x3F800000, 0xC1DA4: 0x00000000, 0xC1DA5: 0x3F800000, 0xC1DBA: 0x3E13CD3A, 0xC1DBB: 0x3E13CD3A, 0xC1DBE: 0x3F811D26, 0xC1DBF: 0x3F7DCAA0, 0xC1DC0: 0x3F811D26, 0xC1DC1: 0x3F7DCAA0, 0xC1DCC: 0x3F666666, 0xC1DD0: 0x3F59999A, 0xC1DD4: 0x00000000, 0xC1DD5: 0x00000000, 0xC1DD6: 0x00000000, 0xC1DD7: 0x3F800000, 0xC1DEC: 0x3E13CD3A, 0xC1DED: 0x3E13CD3A, 0xC1DF0: 0x3F811D26, 0xC1DF1: 0x3F7DCAA0, 0xC1DF2: 0x3F811D26, 0xC1DF3: 0x3F7DCAA0, 0xC1DFF: 0x3F666666, 0xC1E03: 0x3F59999A, 0xC1E06: 0x00000000, 0xC1E07: 0x00000000, 0xC1E08: 0x3F800000, 0xC1E09: 0x00000000, 0xC1E1E: 0x3E13CD3A, 0xC1E1F: 0x3E13CD3A}
WAVE15 = {0xC1B0A: 0x8912176B, 0xC1D32: 0x3F800000, 0xC1D33: 0x3FC00000, 0xC1D34: 0x3DCCCCCD, 0xC1D8C: 0x3F811D26, 0xC1D8D: 0x3F7DCAA0, 0xC1D8E: 0x3F811D26, 0xC1D8F: 0x3F7DCAA0, 0xC1D9E: 0x3F59999A, 0xC1DA0: 0x3F59999A, 0xC1DA2: 0x00000000, 0xC1DA3: 0x00000000, 0xC1DA4: 0x00000000, 0xC1DA5: 0x00000000, 0xC1DBA: 0x3E3504F3, 0xC1DBB: 0x3E3504F3, 0xC1DBE: 0x3F811D26, 0xC1DBF: 0x3F7DCAA0, 0xC1DC0: 0x3F811D26, 0xC1DC1: 0x3F7DCAA0, 0xC1DD0: 0x3F59999A, 0xC1DD4: 0x00000000, 0xC1DD5: 0x00000000, 0xC1DD6: 0x00000000, 0xC1DD7: 0x00000000, 0xC1DEC: 0x3E3504F3, 0xC1DED: 0x3E3504F3, 0xC1DF0: 0x3F811D26, 0xC1DF1: 0x3F7DCAA0, 0xC1DF2: 0x3F811D26, 0xC1DF3: 0x3F7DCAA0, 0xC1E03: 0x3F59999A, 0xC1E06: 0x00000000, 0xC1E07: 0x00000000, 0xC1E08: 0x00000000, 0xC1E09: 0x00000000, 0xC1E1E: 0x3E3504F3, 0xC1E1F: 0x3E3504F3}
WAVE16 = {0xC1B0A: 0x8A12176B, 0xC1D32: 0x3F800000, 0xC1D33: 0x40400000, 0xC1D34: 0x3DCCCCCD, 0xC1D8C: 0x3F811D26, 0xC1D8D: 0x3F7DCAA0, 0xC1D8E: 0x3F811D26, 0xC1D8F: 0x3F7DCAA0, 0xC1D9E: 0x3F59999A, 0xC1DA0: 0x3F59999A, 0xC1DA2: 0x00000000, 0xC1DA3: 0x00000000, 0xC1DA4: 0x00000000, 0xC1DA5: 0x00000000, 0xC1DBA: 0x3E3504F3, 0xC1DBB: 0x3E3504F3, 0xC1DBE: 0x3F811D26, 0xC1DBF: 0x3F7DCAA0, 0xC1DC0: 0x3F811D26, 0xC1DC1: 0x3F7DCAA0, 0xC1DD0: 0x3F59999A, 0xC1DD4: 0x00000000, 0xC1DD5: 0x00000000, 0xC1DD6: 0x00000000, 0xC1DD7: 0x00000000, 0xC1DEC: 0x3E3504F3, 0xC1DED: 0x3E3504F3, 0xC1DF0: 0x3F811D26, 0xC1DF1: 0x3F7DCAA0, 0xC1DF2: 0x3F811D26, 0xC1DF3: 0x3F7DCAA0, 0xC1E03: 0x3F59999A, 0xC1E06: 0x00000000, 0xC1E07: 0x00000000, 0xC1E08: 0x00000000, 0xC1E09: 0x00000000, 0xC1E1E: 0x3E3504F3, 0xC1E1F: 0x3E3504F3}
WAVE17 = {0xC1B0A: 0x8B12176B, 0xC1D32: 0x3F800000, 0xC1D33: 0x40400000, 0xC1D34: 0x3F000000, 0xC1D8C: 0x3F811D26, 0xC1D8D: 0x3F7DCAA0, 0xC1D8E: 0x3F811D26, 0xC1D8F: 0x3F7DCAA0, 0xC1D9A: 0x3F666666, 0xC1D9C: 0x3F666666, 0xC1D9E: 0x3F59999A, 0xC1DA0: 0x3F59999A, 0xC1DA2: 0x00000000, 0xC1DA3: 0x3F800000, 0xC1DA4: 0x00000000, 0xC1DA5: 0x3F800000, 0xC1DBA: 0x3E13CD3A, 0xC1DBB: 0x3E13CD3A, 0xC1DBE: 0x3F811D26, 0xC1DBF: 0x3F7DCAA0, 0xC1DC0: 0x3F811D26, 0xC1DC1: 0x3F7DCAA0, 0xC1DCC: 0x3F666666, 0xC1DD0: 0x3F59999A, 0xC1DD4: 0x00000000, 0xC1DD5: 0x00000000, 0xC1DD6: 0x00000000, 0xC1DD7: 0x3F800000, 0xC1DEC: 0x3E13CD3A, 0xC1DED: 0x3E13CD3A, 0xC1DF0: 0x3F811D26, 0xC1DF1: 0x3F7DCAA0, 0xC1DF2: 0x3F811D26, 0xC1DF3: 0x3F7DCAA0, 0xC1DFF: 0x3F666666, 0xC1E03: 0x3F59999A, 0xC1E06: 0x00000000, 0xC1E07: 0x00000000, 0xC1E08: 0x3F800000, 0xC1E09: 0x00000000, 0xC1E1E: 0x3E13CD3A, 0xC1E1F: 0x3E13CD3A}
# Wave 18: the routine 0x121884, a ratio table for eight oscillators, the mix at 0.707 and the output
# gain (ticket 62).
WAVE18 = {0xC1B0A: 0x8C121884, 0xC1D8A: 0x3F7F42FF, 0xC1D8B: 0x3F805EC6, 0xC1D8C: 0x3F811D26, 0xC1D8D: 0x3F7DCAA0, 0xC1D8E: 0x3F7C546C, 0xC1D8F: 0x3F81DC8E, 0xC1D90: 0x3F829D35, 0xC1D91: 0x3F7AE060, 0xC1D92: 0x3F796E78, 0xC1D93: 0x3F835EE8, 0xC1D94: 0x3F8421BA, 0xC1D95: 0x3F77FEB2, 0xC1D96: 0x3F76910A, 0xC1D97: 0x3F84E5AD, 0xC1D98: 0x3F85AAC3, 0xC1D99: 0x3F75257D, 0xC1D9A: 0x3F3504F3, 0xC1D9B: 0x3F3504F3, 0xC1D9C: 0x3F3504F3, 0xC1D9D: 0x3F3504F3, 0xC1D9E: 0x3F3504F3, 0xC1D9F: 0x3F3504F3, 0xC1DA0: 0x3F3504F3, 0xC1DA1: 0x3F3504F3, 0xC1DA2: 0x3F3504F3, 0xC1DA3: 0x3F3504F3, 0xC1DA4: 0x3F3504F3, 0xC1DA5: 0x3F3504F3, 0xC1DA6: 0x3F3504F3, 0xC1DA7: 0x3F3504F3, 0xC1DA8: 0x3F3504F3, 0xC1DA9: 0x3F3504F3, 0xC1DAA: 0x3F3504F3, 0xC1DAB: 0x3F3504F3, 0xC1DAC: 0x3F3504F3, 0xC1DAD: 0x3F3504F3, 0xC1DAE: 0x3F3504F3, 0xC1DAF: 0x3F3504F3, 0xC1DB0: 0x3F3504F3, 0xC1DB1: 0x3F3504F3, 0xC1DB2: 0x3F3504F3, 0xC1DB3: 0x3F3504F3, 0xC1DB4: 0x3F3504F3, 0xC1DB5: 0x3F3504F3, 0xC1DB6: 0x3F3504F3, 0xC1DB7: 0x3F3504F3, 0xC1DB8: 0x3F3504F3, 0xC1DB9: 0x3F3504F3, 0xC1DBA: 0x3DB504F3, 0xC1DBB: 0x3DB504F3, 0xC1DBC: 0x3F7F42FF, 0xC1DBD: 0x3F805EC6, 0xC1DBE: 0x3F811D26, 0xC1DBF: 0x3F7DCAA0, 0xC1DC0: 0x3F7C546C, 0xC1DC1: 0x3F81DC8E, 0xC1DC2: 0x3F829D35, 0xC1DC3: 0x3F7AE060, 0xC1DC4: 0x3F796E78, 0xC1DC5: 0x3F835EE8, 0xC1DC6: 0x3F8421BA, 0xC1DC7: 0x3F77FEB2, 0xC1DC8: 0x3F76910A, 0xC1DC9: 0x3F84E5AD, 0xC1DCA: 0x3F85AAC3, 0xC1DCB: 0x3F75257D, 0xC1DCC: 0x3F3504F3, 0xC1DCF: 0x3F3504F3, 0xC1DD0: 0x3F3504F3, 0xC1DD3: 0x3F3504F3, 0xC1DD4: 0x3F3504F3, 0xC1DD5: 0x00000000, 0xC1DD6: 0x00000000, 0xC1DD7: 0x3F3504F3, 0xC1DD8: 0x3F3504F3, 0xC1DD9: 0x00000000, 0xC1DDA: 0x00000000, 0xC1DDB: 0x3F3504F3, 0xC1DDC: 0x3F3504F3, 0xC1DDD: 0x00000000, 0xC1DDE: 0x00000000, 0xC1DDF: 0x3F3504F3, 0xC1DE0: 0x3F3504F3, 0xC1DE1: 0x00000000, 0xC1DE2: 0x00000000, 0xC1DE3: 0x3F3504F3, 0xC1DE4: 0x3F3504F3, 0xC1DE5: 0x00000000, 0xC1DE6: 0x00000000, 0xC1DE7: 0x3F3504F3, 0xC1DE8: 0x3F3504F3, 0xC1DE9: 0x00000000, 0xC1DEA: 0x00000000, 0xC1DEB: 0x3F3504F3, 0xC1DEC: 0x3DB504F3, 0xC1DED: 0x3DB504F3, 0xC1DEE: 0x3F7F42FF, 0xC1DEF: 0x3F805EC6, 0xC1DF0: 0x3F811D26, 0xC1DF1: 0x3F7DCAA0, 0xC1DF2: 0x3F7C546C, 0xC1DF3: 0x3F81DC8E, 0xC1DF4: 0x3F829D35, 0xC1DF5: 0x3F7AE060, 0xC1DF6: 0x3F796E78, 0xC1DF7: 0x3F835EE8, 0xC1DF8: 0x3F8421BA, 0xC1DF9: 0x3F77FEB2, 0xC1DFA: 0x3F76910A, 0xC1DFB: 0x3F84E5AD, 0xC1DFC: 0x3F85AAC3, 0xC1DFD: 0x3F75257D, 0xC1DFF: 0x3F3504F3, 0xC1E00: 0x3F3504F3, 0xC1E03: 0x3F3504F3, 0xC1E04: 0x3F3504F3, 0xC1E06: 0x00000000, 0xC1E07: 0x3F3504F3, 0xC1E08: 0x3F3504F3, 0xC1E09: 0x00000000, 0xC1E0A: 0x00000000, 0xC1E0B: 0x3F3504F3, 0xC1E0C: 0x3F3504F3, 0xC1E0D: 0x00000000, 0xC1E0E: 0x00000000, 0xC1E0F: 0x3F3504F3, 0xC1E10: 0x3F3504F3, 0xC1E11: 0x00000000, 0xC1E12: 0x00000000, 0xC1E13: 0x3F3504F3, 0xC1E14: 0x3F3504F3, 0xC1E15: 0x00000000, 0xC1E16: 0x00000000, 0xC1E17: 0x3F3504F3, 0xC1E18: 0x3F3504F3, 0xC1E19: 0x00000000, 0xC1E1A: 0x00000000, 0xC1E1B: 0x3F3504F3, 0xC1E1C: 0x3F3504F3, 0xC1E1D: 0x00000000, 0xC1E1E: 0x3DB504F3, 0xC1E1F: 0x3DB504F3}
# Wave 40: the routine 0x1219B4 with wave 18's ratios, mix and output gain (ticket 63).
WAVE40 = {0xC1B0A: 0xA21219B4, 0xC1D8A: 0x3F7F42FF, 0xC1D8B: 0x3F805EC6, 0xC1D8C: 0x3F811D26, 0xC1D8D: 0x3F7DCAA0, 0xC1D8E: 0x3F7C546C, 0xC1D8F: 0x3F81DC8E, 0xC1D90: 0x3F829D35, 0xC1D91: 0x3F7AE060, 0xC1D92: 0x3F796E78, 0xC1D93: 0x3F835EE8, 0xC1D94: 0x3F8421BA, 0xC1D95: 0x3F77FEB2, 0xC1D96: 0x3F76910A, 0xC1D97: 0x3F84E5AD, 0xC1D98: 0x3F85AAC3, 0xC1D99: 0x3F75257D, 0xC1D9A: 0x3F3504F3, 0xC1D9B: 0x3F3504F3, 0xC1D9C: 0x3F3504F3, 0xC1D9D: 0x3F3504F3, 0xC1D9E: 0x3F3504F3, 0xC1D9F: 0x3F3504F3, 0xC1DA0: 0x3F3504F3, 0xC1DA1: 0x3F3504F3, 0xC1DA2: 0x3F3504F3, 0xC1DA3: 0x3F3504F3, 0xC1DA4: 0x3F3504F3, 0xC1DA5: 0x3F3504F3, 0xC1DA6: 0x3F3504F3, 0xC1DA7: 0x3F3504F3, 0xC1DA8: 0x3F3504F3, 0xC1DA9: 0x3F3504F3, 0xC1DAA: 0x3F3504F3, 0xC1DAB: 0x3F3504F3, 0xC1DAC: 0x3F3504F3, 0xC1DAD: 0x3F3504F3, 0xC1DAE: 0x3F3504F3, 0xC1DAF: 0x3F3504F3, 0xC1DB0: 0x3F3504F3, 0xC1DB1: 0x3F3504F3, 0xC1DB2: 0x3F3504F3, 0xC1DB3: 0x3F3504F3, 0xC1DB4: 0x3F3504F3, 0xC1DB5: 0x3F3504F3, 0xC1DB6: 0x3F3504F3, 0xC1DB7: 0x3F3504F3, 0xC1DB8: 0x3F3504F3, 0xC1DB9: 0x3F3504F3, 0xC1DBA: 0x3D877664, 0xC1DBB: 0x3D877664, 0xC1DBC: 0x3F7F42FF, 0xC1DBD: 0x3F805EC6, 0xC1DBE: 0x3F811D26, 0xC1DBF: 0x3F7DCAA0, 0xC1DC0: 0x3F7C546C, 0xC1DC1: 0x3F81DC8E, 0xC1DC2: 0x3F829D35, 0xC1DC3: 0x3F7AE060, 0xC1DC4: 0x3F796E78, 0xC1DC5: 0x3F835EE8, 0xC1DC6: 0x3F8421BA, 0xC1DC7: 0x3F77FEB2, 0xC1DC8: 0x3F76910A, 0xC1DC9: 0x3F84E5AD, 0xC1DCA: 0x3F85AAC3, 0xC1DCB: 0x3F75257D, 0xC1DCC: 0x3F3504F3, 0xC1DCF: 0x3F3504F3, 0xC1DD0: 0x3F3504F3, 0xC1DD3: 0x3F3504F3, 0xC1DD4: 0x3F3504F3, 0xC1DD5: 0x00000000, 0xC1DD6: 0x00000000, 0xC1DD7: 0x3F3504F3, 0xC1DD8: 0x3F3504F3, 0xC1DD9: 0x00000000, 0xC1DDA: 0x00000000, 0xC1DDB: 0x3F3504F3, 0xC1DDC: 0x3F3504F3, 0xC1DDD: 0x00000000, 0xC1DDE: 0x00000000, 0xC1DDF: 0x3F3504F3, 0xC1DE0: 0x3F3504F3, 0xC1DE1: 0x00000000, 0xC1DE2: 0x00000000, 0xC1DE3: 0x3F3504F3, 0xC1DE4: 0x3F3504F3, 0xC1DE5: 0x00000000, 0xC1DE6: 0x00000000, 0xC1DE7: 0x3F3504F3, 0xC1DE8: 0x3F3504F3, 0xC1DE9: 0x00000000, 0xC1DEA: 0x00000000, 0xC1DEB: 0x3F3504F3, 0xC1DEC: 0x3D877664, 0xC1DED: 0x3D877664, 0xC1DEE: 0x3F7F42FF, 0xC1DEF: 0x3F805EC6, 0xC1DF0: 0x3F811D26, 0xC1DF1: 0x3F7DCAA0, 0xC1DF2: 0x3F7C546C, 0xC1DF3: 0x3F81DC8E, 0xC1DF4: 0x3F829D35, 0xC1DF5: 0x3F7AE060, 0xC1DF6: 0x3F796E78, 0xC1DF7: 0x3F835EE8, 0xC1DF8: 0x3F8421BA, 0xC1DF9: 0x3F77FEB2, 0xC1DFA: 0x3F76910A, 0xC1DFB: 0x3F84E5AD, 0xC1DFC: 0x3F85AAC3, 0xC1DFD: 0x3F75257D, 0xC1DFF: 0x3F3504F3, 0xC1E00: 0x3F3504F3, 0xC1E03: 0x3F3504F3, 0xC1E04: 0x3F3504F3, 0xC1E06: 0x00000000, 0xC1E07: 0x3F3504F3, 0xC1E08: 0x3F3504F3, 0xC1E09: 0x00000000, 0xC1E0A: 0x00000000, 0xC1E0B: 0x3F3504F3, 0xC1E0C: 0x3F3504F3, 0xC1E0D: 0x00000000, 0xC1E0E: 0x00000000, 0xC1E0F: 0x3F3504F3, 0xC1E10: 0x3F3504F3, 0xC1E11: 0x00000000, 0xC1E12: 0x00000000, 0xC1E13: 0x3F3504F3, 0xC1E14: 0x3F3504F3, 0xC1E15: 0x00000000, 0xC1E16: 0x00000000, 0xC1E17: 0x3F3504F3, 0xC1E18: 0x3F3504F3, 0xC1E19: 0x00000000, 0xC1E1A: 0x00000000, 0xC1E1B: 0x3F3504F3, 0xC1E1C: 0x3F3504F3, 0xC1E1D: 0x00000000, 0xC1E1E: 0x3D877664, 0xC1E1F: 0x3D877664}


def cases():
    out = list(pitch_cases())
    out += [(f"wave0,{name}", note, WAVE0 | over, late) for name, note, over, late in pitch_cases()]
    out += [(f"wave1,{name}", note, WAVE1 | over, late) for name, note, over, late in pitch_cases()]
    out += [("wave2,default", 60, WAVE2, {})]
    out += [(f"wave3,{name}", note, WAVE3 | over, late) for name, note, over, late in pitch_cases()]
    out += [(f"wave4,{name}", note, WAVE4 | over, late) for name, note, over, late in pitch_cases()]
    out += [(f"wave5,{name}", note, WAVE5 | over, late) for name, note, over, late in pitch_cases()]
    out += [(f"wave6,{name}", note, WAVE6 | over, late) for name, note, over, late in pitch_cases()]
    out += [(f"wave7,{name}", note, WAVE7 | over, late) for name, note, over, late in pitch_cases()]
    # The shape words move with the control block's base DM(0xC1CF0) (boot -0.5, shape 0).
    out += [("wave7,base=0.25", 60, WAVE7 | {0xC1CF0: 0x3E800000}, {}),
            ("wave7,base=-0.3", 60, WAVE7 | {0xC1CF0: 0xBE99999A}, {}),
            ("wave7,base>0.4", 60, WAVE7, {0xC1CF0: 0x3ECCCCCD}),
            ("wave7,base=0.8", 60, WAVE7 | {0xC1CF0: 0x3F4CCCCD}, {})]  # past the clip (ticket 38)
    out += [(f"wave8,{name}", note, WAVE8 | over, late) for name, note, over, late in pitch_cases()]
    out += [("wave8,base=0.25", 60, WAVE8 | {0xC1CF0: 0x3E800000}, {}),
            ("wave8,base=-0.3", 60, WAVE8 | {0xC1CF0: 0xBE99999A}, {}),
            ("wave8,base>0.4", 60, WAVE8, {0xC1CF0: 0x3ECCCCCD}),
            ("wave8,base=0.8", 60, WAVE8 | {0xC1CF0: 0x3F4CCCCD}, {})]
    out += [(f"wave9,{name}", note, WAVE9 | over, late) for name, note, over, late in pitch_cases()]
    out += [("wave9,base=0.25", 60, WAVE9 | {0xC1CF0: 0x3E800000}, {}),
            ("wave9,base=-0.3", 60, WAVE9 | {0xC1CF0: 0xBE99999A}, {}),
            ("wave9,base>0.4", 60, WAVE9, {0xC1CF0: 0x3ECCCCCD}),
            ("wave9,base=0.8", 60, WAVE9 | {0xC1CF0: 0x3F4CCCCD}, {})]
    out += [(f"wave10,{name}", note, WAVE10 | over, late) for name, note, over, late in pitch_cases()]
    out += [("wave10,base=0.25", 60, WAVE10 | {0xC1CF0: 0x3E800000}, {}),
            ("wave10,base=-0.3", 60, WAVE10 | {0xC1CF0: 0xBE99999A}, {}),
            ("wave10,base>0.4", 60, WAVE10, {0xC1CF0: 0x3ECCCCCD}),
            ("wave10,base=0.8", 60, WAVE10 | {0xC1CF0: 0x3F4CCCCD}, {})]
    out += [(f"wave19,{name}", note, WAVE19 | over, late) for name, note, over, late in pitch_cases()]
    out += [("wave19,base=0.25", 60, WAVE19 | {0xC1CF0: 0x3E800000}, {}),
            ("wave19,base=-0.3", 60, WAVE19 | {0xC1CF0: 0xBE99999A}, {}),
            ("wave19,base>0.4", 60, WAVE19, {0xC1CF0: 0x3ECCCCCD}),
            ("wave19,base=0.8", 60, WAVE19 | {0xC1CF0: 0x3F4CCCCD}, {}),
            # the shape word at exactly 0 (v = 1, d = 0: the guard), and a high note with v = 16
            ("wave19,base=-0.8", 60, WAVE19 | {0xC1CF0: 0xBF4CCCCD}, {}),
            ("wave19,base=0.8,note=96", 96, WAVE19 | {0xC1CF0: 0x3F4CCCCD}, {})]
    out += [(f"wave20,{name}", note, WAVE20 | over, late) for name, note, over, late in pitch_cases()]
    out += [("wave20,base=0.25", 60, WAVE20 | {0xC1CF0: 0x3E800000}, {}),
            ("wave20,base=-0.3", 60, WAVE20 | {0xC1CF0: 0xBE99999A}, {}),
            ("wave20,base>0.4", 60, WAVE20, {0xC1CF0: 0x3ECCCCCD}),
            ("wave20,base=0.8", 60, WAVE20 | {0xC1CF0: 0x3F4CCCCD}, {}),
            ("wave20,base=-0.8", 60, WAVE20 | {0xC1CF0: 0xBF4CCCCD}, {}),
            ("wave20,base=0.8,note=96", 96, WAVE20 | {0xC1CF0: 0x3F4CCCCD}, {})]
    out += [(f"wave21,{name}", note, WAVE21 | over, late) for name, note, over, late in pitch_cases()]
    out += [("wave21,base=0.25", 60, WAVE21 | {0xC1CF0: 0x3E800000}, {}),
            ("wave21,base=-0.3", 60, WAVE21 | {0xC1CF0: 0xBE99999A}, {}),
            ("wave21,base>0.4", 60, WAVE21, {0xC1CF0: 0x3ECCCCCD}),
            ("wave21,base=0.8", 60, WAVE21 | {0xC1CF0: 0x3F4CCCCD}, {}),
            ("wave21,base=-0.8", 60, WAVE21 | {0xC1CF0: 0xBF4CCCCD}, {}),
            ("wave21,base=0.8,note=96", 96, WAVE21 | {0xC1CF0: 0x3F4CCCCD}, {})]
    out += [(f"wave22,{name}", note, WAVE22 | over, late) for name, note, over, late in pitch_cases()]
    out += [("wave22,base=0.25", 60, WAVE22 | {0xC1CF0: 0x3E800000}, {}),
            ("wave22,base=-0.3", 60, WAVE22 | {0xC1CF0: 0xBE99999A}, {}),
            ("wave22,base>0.4", 60, WAVE22, {0xC1CF0: 0x3ECCCCCD}),
            ("wave22,base=0.8", 60, WAVE22 | {0xC1CF0: 0x3F4CCCCD}, {}),
            ("wave22,base=-0.8", 60, WAVE22 | {0xC1CF0: 0xBF4CCCCD}, {}),
            ("wave22,base=0.8,note=96", 96, WAVE22 | {0xC1CF0: 0x3F4CCCCD}, {})]
    for n, words in ((23, WAVE23), (24, WAVE24)):
        out += [(f"wave{n},default", 60, words, {}),
                (f"wave{n},base=0.8", 60, words | {0xC1CF0: 0x3F4CCCCD}, {}),
                (f"wave{n},base=-0.8", 60, words | {0xC1CF0: 0xBF4CCCCD}, {}),
                (f"wave{n},base=0.8,note=96", 96, words | {0xC1CF0: 0x3F4CCCCD}, {})]
    out += [(f"wave25,{name}", note, WAVE25 | over, late) for name, note, over, late in pitch_cases()]
    out += [("wave25,base=0.25", 60, WAVE25 | {0xC1CF0: 0x3E800000}, {}),
            ("wave25,base=-0.3", 60, WAVE25 | {0xC1CF0: 0xBE99999A}, {}),
            ("wave25,base>0.4", 60, WAVE25, {0xC1CF0: 0x3ECCCCCD}),
            ("wave25,base=0.8", 60, WAVE25 | {0xC1CF0: 0x3F4CCCCD}, {}),
            ("wave25,base=-0.8", 60, WAVE25 | {0xC1CF0: 0xBF4CCCCD}, {}),
            ("wave25,base=0.8,note=96", 96, WAVE25 | {0xC1CF0: 0x3F4CCCCD}, {})]
    out += [(f"wave26,{name}", note, WAVE26 | over, late) for name, note, over, late in pitch_cases()]
    out += [("wave26,base=0.25", 60, WAVE26 | {0xC1CF0: 0x3E800000}, {}),
            ("wave26,base=-0.3", 60, WAVE26 | {0xC1CF0: 0xBE99999A}, {}),
            ("wave26,base>0.4", 60, WAVE26, {0xC1CF0: 0x3ECCCCCD}),
            ("wave26,base=0.8", 60, WAVE26 | {0xC1CF0: 0x3F4CCCCD}, {}),
            ("wave26,base=-0.8", 60, WAVE26 | {0xC1CF0: 0xBF4CCCCD}, {}),
            ("wave26,base=0.8,note=96", 96, WAVE26 | {0xC1CF0: 0x3F4CCCCD}, {})]
    out += [(f"wave27,{name}", note, WAVE27 | over, late) for name, note, over, late in pitch_cases()]
    out += [("wave27,base=0.25", 60, WAVE27 | {0xC1CF0: 0x3E800000}, {}),
            ("wave27,base=-0.3", 60, WAVE27 | {0xC1CF0: 0xBE99999A}, {}),
            ("wave27,base>0.4", 60, WAVE27, {0xC1CF0: 0x3ECCCCCD}),
            ("wave27,base=0.8", 60, WAVE27 | {0xC1CF0: 0x3F4CCCCD}, {}),
            ("wave27,base=-0.8", 60, WAVE27 | {0xC1CF0: 0xBF4CCCCD}, {}),
            ("wave27,base=0.8,note=96", 96, WAVE27 | {0xC1CF0: 0x3F4CCCCD}, {})]
    out += [(f"wave28,{name}", note, WAVE28 | over, late) for name, note, over, late in pitch_cases()]
    out += [("wave28,base=0.25", 60, WAVE28 | {0xC1CF0: 0x3E800000}, {}),
            ("wave28,base=-0.3", 60, WAVE28 | {0xC1CF0: 0xBE99999A}, {}),
            ("wave28,base>0.4", 60, WAVE28, {0xC1CF0: 0x3ECCCCCD}),
            ("wave28,base=0.8", 60, WAVE28 | {0xC1CF0: 0x3F4CCCCD}, {}),
            ("wave28,base=-0.8", 60, WAVE28 | {0xC1CF0: 0xBF4CCCCD}, {}),
            ("wave28,base=0.8,note=96", 96, WAVE28 | {0xC1CF0: 0x3F4CCCCD}, {})]
    out += [(f"wave29,{name}", note, WAVE29 | over, late) for name, note, over, late in pitch_cases()]
    out += [("wave29,base=0.25", 60, WAVE29 | {0xC1CF0: 0x3E800000}, {}),
            ("wave29,base=-0.3", 60, WAVE29 | {0xC1CF0: 0xBE99999A}, {}),
            ("wave29,base>0.4", 60, WAVE29, {0xC1CF0: 0x3ECCCCCD}),
            ("wave29,base=0.8", 60, WAVE29 | {0xC1CF0: 0x3F4CCCCD}, {}),
            ("wave29,base=-0.8", 60, WAVE29 | {0xC1CF0: 0xBF4CCCCD}, {}),
            ("wave29,base=0.8,note=96", 96, WAVE29 | {0xC1CF0: 0x3F4CCCCD}, {})]
    out += [(f"wave30,{name}", note, WAVE30 | over, late) for name, note, over, late in pitch_cases()]
    out += [("wave30,base=0.25", 60, WAVE30 | {0xC1CF0: 0x3E800000}, {}),
            ("wave30,base=-0.3", 60, WAVE30 | {0xC1CF0: 0xBE99999A}, {}),
            ("wave30,base>0.4", 60, WAVE30, {0xC1CF0: 0x3ECCCCCD}),
            ("wave30,base=0.8", 60, WAVE30 | {0xC1CF0: 0x3F4CCCCD}, {}),
            ("wave30,base=-0.8", 60, WAVE30 | {0xC1CF0: 0xBF4CCCCD}, {}),
            ("wave30,base=0.8,note=96", 96, WAVE30 | {0xC1CF0: 0x3F4CCCCD}, {})]
    out += [(f"wave31,{name}", note, WAVE31 | over, late) for name, note, over, late in pitch_cases()]
    out += [("wave31,base=0.25", 60, WAVE31 | {0xC1CF0: 0x3E800000}, {}),
            ("wave31,base=-0.3", 60, WAVE31 | {0xC1CF0: 0xBE99999A}, {}),
            ("wave31,base>0.4", 60, WAVE31, {0xC1CF0: 0x3ECCCCCD}),
            ("wave31,base=0.8", 60, WAVE31 | {0xC1CF0: 0x3F4CCCCD}, {}),
            ("wave31,base=-0.8", 60, WAVE31 | {0xC1CF0: 0xBF4CCCCD}, {}),
            ("wave31,base=0.8,note=96", 96, WAVE31 | {0xC1CF0: 0x3F4CCCCD}, {})]
    out += [(f"wave33,{name}", note, WAVE33 | over, late) for name, note, over, late in pitch_cases()]
    out += [("wave33,base=0.25", 60, WAVE33 | {0xC1CF0: 0x3E800000}, {}),
            ("wave33,base=-0.3", 60, WAVE33 | {0xC1CF0: 0xBE99999A}, {}),
            ("wave33,base>0.4", 60, WAVE33, {0xC1CF0: 0x3ECCCCCD}),
            ("wave33,base=0.8", 60, WAVE33 | {0xC1CF0: 0x3F4CCCCD}, {}),
            ("wave33,base=-0.8", 60, WAVE33 | {0xC1CF0: 0xBF4CCCCD}, {}),
            ("wave33,base=0.8,note=96", 96, WAVE33 | {0xC1CF0: 0x3F4CCCCD}, {})]
    out += [(f"wave34,{name}", note, WAVE34 | over, late) for name, note, over, late in pitch_cases()]
    out += [("wave34,base=0.25", 60, WAVE34 | {0xC1CF0: 0x3E800000}, {}),
            ("wave34,base=-0.3", 60, WAVE34 | {0xC1CF0: 0xBE99999A}, {}),
            ("wave34,base>0.4", 60, WAVE34, {0xC1CF0: 0x3ECCCCCD}),
            ("wave34,base=0.8", 60, WAVE34 | {0xC1CF0: 0x3F4CCCCD}, {}),
            ("wave34,base=-0.8", 60, WAVE34 | {0xC1CF0: 0xBF4CCCCD}, {}),
            ("wave34,base=0.8,note=96", 96, WAVE34 | {0xC1CF0: 0x3F4CCCCD}, {})]
    out += [(f"wave35,{name}", note, WAVE35 | over, late) for name, note, over, late in pitch_cases()]
    out += [("wave35,base=0.25", 60, WAVE35 | {0xC1CF0: 0x3E800000}, {}),
            ("wave35,base=-0.3", 60, WAVE35 | {0xC1CF0: 0xBE99999A}, {}),
            ("wave35,base>0.4", 60, WAVE35, {0xC1CF0: 0x3ECCCCCD}),
            ("wave35,base=0.8", 60, WAVE35 | {0xC1CF0: 0x3F4CCCCD}, {}),
            ("wave35,base=-0.8", 60, WAVE35 | {0xC1CF0: 0xBF4CCCCD}, {}),
            ("wave35,base=0.8,note=96", 96, WAVE35 | {0xC1CF0: 0x3F4CCCCD}, {})]
    out += [(f"wave36,{name}", note, WAVE36 | over, late) for name, note, over, late in pitch_cases()]
    out += [("wave36,base=0.25", 60, WAVE36 | {0xC1CF0: 0x3E800000}, {}),
            ("wave36,base=-0.3", 60, WAVE36 | {0xC1CF0: 0xBE99999A}, {}),
            ("wave36,base>0.4", 60, WAVE36, {0xC1CF0: 0x3ECCCCCD}),
            ("wave36,base=0.8", 60, WAVE36 | {0xC1CF0: 0x3F4CCCCD}, {}),
            ("wave36,base=-0.8", 60, WAVE36 | {0xC1CF0: 0xBF4CCCCD}, {}),
            ("wave36,base=0.8,note=96", 96, WAVE36 | {0xC1CF0: 0x3F4CCCCD}, {})]
    out += [(f"wave37,{name}", note, WAVE37 | over, late) for name, note, over, late in pitch_cases()]
    out += [("wave37,base=0.25", 60, WAVE37 | {0xC1CF0: 0x3E800000}, {}),
            ("wave37,base=-0.3", 60, WAVE37 | {0xC1CF0: 0xBE99999A}, {}),
            ("wave37,base>0.4", 60, WAVE37, {0xC1CF0: 0x3ECCCCCD}),
            ("wave37,base=0.8", 60, WAVE37 | {0xC1CF0: 0x3F4CCCCD}, {}),
            ("wave37,base=-0.8", 60, WAVE37 | {0xC1CF0: 0xBF4CCCCD}, {}),
            ("wave37,base=0.8,note=96", 96, WAVE37 | {0xC1CF0: 0x3F4CCCCD}, {})]
    out += [(f"wave38,{name}", note, WAVE38 | over, late) for name, note, over, late in pitch_cases()]
    out += [(f"wave39,{name}", note, WAVE39 | over, late) for name, note, over, late in pitch_cases()]
    out += [(f"wave43,{name}", note, WAVE43 | over, late) for name, note, over, late in pitch_cases()[:5]]
    out += [(f"wave13,{name}", note, WAVE13 | over, late) for name, note, over, late in pitch_cases()]
    out += [("wave13,base=0.25", 60, WAVE13 | {0xC1CF0: 0x3E800000}, {}),
            ("wave13,base=-0.3", 60, WAVE13 | {0xC1CF0: 0xBE99999A}, {}),
            ("wave13,base>0.4", 60, WAVE13, {0xC1CF0: 0x3ECCCCCD}),
            ("wave13,base=0.8", 60, WAVE13 | {0xC1CF0: 0x3F4CCCCD}, {}),
            ("wave13,base=-0.8", 60, WAVE13 | {0xC1CF0: 0xBF4CCCCD}, {}),
            ("wave13,base=0.8,note=96", 96, WAVE13 | {0xC1CF0: 0x3F4CCCCD}, {})]
    for n, words in ((14, WAVE14), (15, WAVE15), (16, WAVE16), (17, WAVE17)):
        out += [(f"wave{n},default", 60, words, {}),
                (f"wave{n},base=0.8", 60, words | {0xC1CF0: 0x3F4CCCCD}, {}),
                (f"wave{n},base=-0.8", 60, words | {0xC1CF0: 0xBF4CCCCD}, {}),
                (f"wave{n},base=0.8,note=96", 96, words | {0xC1CF0: 0x3F4CCCCD}, {})]
    # Oscillator 3 at three times the pitch past the gain's knee, and oscillator 1's ratio moved
    # (the edits leave it at 1): the two parts of 0x12176B the other cases do not reach.
    out += [("wave16,note=108", 108, WAVE16, {}),
            ("wave13,ratio1", 60, WAVE13 | {0xC1D8A: 0x3F811D26, 0xC1D8B: 0x3F7DCAA0}, {})]
    out += [(f"wave18,{name}", note, WAVE18 | over, late) for name, note, over, late in pitch_cases()]
    out += [("wave18,base=0.25", 60, WAVE18 | {0xC1CF0: 0x3E800000}, {}),
            ("wave18,base=-0.3", 60, WAVE18 | {0xC1CF0: 0xBE99999A}, {}),
            ("wave18,base>0.4", 60, WAVE18, {0xC1CF0: 0x3ECCCCCD}),
            ("wave18,base=0.8", 60, WAVE18 | {0xC1CF0: 0x3F4CCCCD}, {}),
            ("wave18,base=-0.8", 60, WAVE18 | {0xC1CF0: 0xBF4CCCCD}, {}),
            ("wave18,base=0.8,note=96", 96, WAVE18 | {0xC1CF0: 0x3F4CCCCD}, {}),
            # uneven weights: direct from cross, one oscillator from another, lane from lane
            ("wave18,mix", 60, WAVE18 | {0xC1D9A: 0x3F800000, 0xC1D9D: 0x00000000, 0xC1DB6: 0x3E800000}, {})]
    out += [(f"wave40,{name}", note, WAVE40 | over, late) for name, note, over, late in pitch_cases()]
    out += [("wave40,base=0.25", 60, WAVE40 | {0xC1CF0: 0x3E800000}, {}),
            ("wave40,base=-0.3", 60, WAVE40 | {0xC1CF0: 0xBE99999A}, {}),
            ("wave40,base>0.4", 60, WAVE40, {0xC1CF0: 0x3ECCCCCD}),
            ("wave40,base=0.8", 60, WAVE40 | {0xC1CF0: 0x3F4CCCCD}, {}),
            ("wave40,base=-0.8", 60, WAVE40 | {0xC1CF0: 0xBF4CCCCD}, {}),
            ("wave40,base=0.8,note=96", 96, WAVE40 | {0xC1CF0: 0x3F4CCCCD}, {}),
            ("wave40,mix", 60, WAVE40 | {0xC1D9A: 0x3F800000, 0xC1D9D: 0x00000000, 0xC1DB2: 0x3E800000}, {})]
    # One key-on reset flag at a time, on the saw: which phase each one zeroes (ticket 31).
    out += [("reset,lane0", 60, {0xC20AA: 1}, {}), ("reset,lane1", 60, {0xC20AB: 1}, {})]
    # The dual mode on the boot's saw: channel 0's record words a bank 0 dual edit writes (ticket 80).
    out += [(f"dual{m},default", 60, DUAL[m], {}) for m in (1, 2, 3)]
    out += [(f"dual{m},note=96", 96, DUAL[m], {}) for m in (1, 3)]
    # The control block's modulation terms (ticket 95): the third envelope on the control target
    # (CTRL_ENV, the words CC 44 = 64 writes) at CC 45's amount, and the LFO's value fed through the
    # exchange block (LFO_IN, as the sample stream is) at the depth CC 78 writes with CC 109 = 50.
    for n, words in ((7, WAVE7), (8, WAVE8), (9, WAVE9)):
        out += [(f"wave{n},env=127", 60, words | CTRL_ENV | {AMOUNT: AMOUNT_WORDS[127]}, {}),
                (f"wave{n},env=32", 60, words | CTRL_ENV | {AMOUNT: AMOUNT_WORDS[32]}, {}),
                (f"wave{n},lfo", 60, words | {LFO_DEPTH: 0x3F000000, LFO_IN: 0x3F000000}, {LFO_IN: 0xBF4CCCCD})]
    out += [("wave7,env=127,hold", 60, WAVE7 | CTRL_ENV | {AMOUNT: AMOUNT_WORDS[127], HOLD: 1}, {}),
            ("wave8,base=0.25,env=96,lfo", 60,
             WAVE8 | CTRL_ENV | {0xC1CF0: 0x3E800000, AMOUNT: AMOUNT_WORDS[96], LFO_DEPTH: 0x3E800000, LFO_IN: 0x3F400000},
             {LFO_IN: 0xBF800000, AMOUNT: AMOUNT_WORDS[0]})]
    # Bank 1, FM (ticket 96): 0x123B22 (waves 0, 63 of variant 0, 300 of variant 4) and 0x123DF8
    # (wave 70, variant 1); five keys, the control word moving the indices, the pitch sweeping the key.
    for n in (0, 63, 300, 70):
        words = fm_wave(n)
        out += [(f"fm{n},{name}", note, words | over, late) for name, note, over, late in pitch_cases()[:5]]
        out += [(f"fm{n},base=0.8", 60, words | {0xC1CF0: 0x3F4CCCCD}, {}),
                (f"fm{n},base>0.4", 60, words, {0xC1CF0: 0x3ECCCCCD}),
                (f"fm{n},pitch,hold,amount=127", 60, words | {ROUTE: PITCH_DEPTH, HOLD: 1, AMOUNT: AMOUNT_WORDS[127]}, {})]
    out += [("fm70,dual1", 60, fm_wave(70) | DUAL[1], {}), ("fm0,dual1", 60, fm_wave(0) | DUAL[1], {})]
    # One wave of each of bank 1's ten objects (the W2 FM categories), none of the above: the capture's
    # words held on every object, at the default key and with the control word moving the indices.
    for n in (13, 77, 141, 205, 269, 357, 421, 485, 549, 613):
        words = fm_wave(n)
        out += [(f"fm{n},default", 60, words, {}), (f"fm{n},base=0.8,note=84", 84, words | {0xC1CF0: 0x3F4CCCCD}, {})]
    return out


def run(exe: str, sram: str, note: int, overrides: dict[int, int], late: dict[int, int]) -> dict:
    routine = overrides.get(OSC_WORD, 0x12142D) & 0xFFFFFF
    rts = LAST[routine]
    with tempfile.TemporaryDirectory() as tmp:
        script = Path(tmp) / "msgs.txt"
        lines = BOOT.read_text().splitlines()
        lines += [f"0 {a:#x} {v:#x}" for a, v in overrides.items()]
        lines += [f"{CHANGE_PASS} {a:#x} {v:#x}" for a, v in late.items()]
        lines += [f"{ON_PASS} {KEY:#x} {key_on(note):#x}", f"{OFF_PASS} {KEY:#x} {KEY_OFF:#x}"]
        script.write_text("\n".join(lines) + "\n", newline="\n")
        csv_path = Path(tmp) / "out.csv"
        proc = subprocess.Popen([sys.executable, "-I", str(ORACLE), exe, sram, "--passes", str(PASSES),
                                 "--msg-base", "0", "--msg-script", str(script), "--buf", f"{PHASES:#x}:4",
                                 *(["--buf", "{:#x}:{}".format(*SHAPED[routine])] if routine in SHAPED else []),
                                 *(["--buf", f"{NOISE:#x}:2"] if routine in NOISY else []),
                                 *(["--buf", f"{STACK:#x}:16"] if routine in STACKED else []),
                                 *(["--buf", f"{PINK_ROWS:#x}:20", "--buf", f"{PINK_COUNT:#x}:2", "--buf", f"{PINK_DC:#x}:4"] if routine == 0x121B47 else []),
                                 *(["--buf", f"{SMOOTH:#x}:2"] if routine == 0x121C68 else []),
                                 *(["--buf", f"{FM_PHASES:#x}:16"] if routine in FM_ROUTINES else []),
                                 "--csv", str(csv_path), "--trace", f"{rts:#x}:{rts + 1:#x}"],
                                stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, text=True)
        out = [""] * (PASSES - FIRST)
        before = [0] * PASSES  # other channels' calls traced before channel 0's, per pass
        seen = [False] * PASSES
        # Each pass's summary line follows its trace lines; the lines before the first summary
        # are the boot's run. So a trace line belongs to pass (summaries seen so far) - 1.
        done = 0
        assert proc.stdout is not None
        for line in proc.stdout:
            if line.startswith("pass "):
                done += 1
            elif "trace pc" in line and FIRST - 1 <= done - 1 < PASSES:
                t = line.split()
                i = t[t.index("I") + 1:t.index("I") + 17]
                if int(i[2], 16) != CHANNEL:
                    if not seen[done - 1]:
                        before[done - 1] += 1
                    continue
                seen[done - 1] = True
                if done - 1 < FIRST:
                    continue
                k = FIRST_REG.get(routine, 0)
                r = t[t.index("R") + 1 + k:t.index("R") + 5 + k]
                s = t[t.index("S") + 1 + k:t.index("S") + 5 + k]
                if routine in STORES_R0:
                    r, s = r[:1] * 4, s[:1] * 4
                out[done - 1 - FIRST] = "".join(f"{int(x, 16):08x}" for x in r + s)
        if proc.wait() != 0:
            raise RuntimeError("the oracle failed")
        phases = [""] * (PASSES - FIRST)
        shape = [""] * (PASSES - FIRST)
        ends: dict[int, list[int]] = {}
        pink: dict[int, int] = {}
        smooth: dict[int, int] = {}
        fm = [""] * (PASSES - FIRST)
        stack: dict[tuple[int, int], int] = {}
        for row in csv.DictReader(csv_path.open()):
            p = int(row["pass"])
            if NOISE <= int(row["address"], 16) < NOISE + 2:
                ends.setdefault(p, []).append(int(row["raw"], 16))
                continue
            a = int(row["address"], 16)
            if routine in STACKED and STACK <= a < STACK + 16:
                if p in (FIRST - 1, PASSES - 1):
                    stack[p, a - STACK] = int(row["raw"], 16)
                continue
            if routine in FM_ROUTINES and FM_PHASES <= a < FM_PHASES + 16:
                if p >= FIRST:
                    fm[p - FIRST] += row["raw"][2:]
                continue
            if routine == 0x121C68 and SMOOTH <= a < SMOOTH + 2:
                if p == FIRST - 1:
                    smooth[a - SMOOTH] = int(row["raw"], 16)
                continue
            if routine == 0x121B47 and (PINK_ROWS <= a < PINK_ROWS + 20 or PINK_COUNT <= a < PINK_COUNT + 2 or PINK_DC <= a < PINK_DC + 4):
                if p == FIRST - 1:
                    pink[a] = int(row["raw"], 16)
                continue
            if p >= FIRST:
                into = shape if int(row["address"], 16) >= PHASES + 4 else phases
                into[p - FIRST] += row["raw"][2:]
    # The key on's pass runs another routine on the channel (run): no output there, "-" x 64.
    missing = [FIRST + i for i, x in enumerate(out) if not x]
    if missing != [ON_PASS] or any(len(x) != 32 for x in phases):
        raise RuntimeError(f"passes without output {missing[:5]}, or the oracle stopped before pass {PASSES}")
    out[ON_PASS - FIRST] = "-" * 64
    r = {"out": "".join(out), "phase": "".join(phases)}
    if routine in SHAPED:
        r["shape"] = "".join(shape)
    if routine in NOISY:
        noise = []
        for p in range(FIRST, PASSES):
            s = list(ends[p - 1])
            for _ in range(NOISY[routine] * before[p]):
                s = [(x * NOISE_MUL + NOISE_ADD) & 0xFFFFFFFF for x in s]
            noise.append(f"{s[0]:08x}{s[1]:08x}")
        r["noise"] = "".join(noise)
    if routine in STACKED:
        r["stack"] = "".join(f"{stack[p, i]:08x}" for p in (FIRST - 1, PASSES - 1) for i in range(16))
    if routine == 0x121C68:
        r["smooth"] = "".join(f"{smooth[i]:08x}" for i in range(2))
    if routine in FM_ROUTINES:
        r["fm"] = "".join(fm)
    if routine == 0x121B47:
        words = [pink[PINK_ROWS + i] for i in range(20)] + [pink[PINK_COUNT], pink[PINK_COUNT + 1]] + [pink[PINK_DC + i] for i in range(4)]
        r["pink"] = "".join(f"{w:08x}" for w in words)
    return r


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawTextHelpFormatter)
    ap.add_argument("exe")
    ap.add_argument("sram")
    ap.add_argument("--json", type=Path, help="write the goldens here")
    ap.add_argument("--check", type=Path, help="rerun the cases of this golden file and compare")
    ap.add_argument("--case", action="append", default=[], help="only these cases (names)")
    ap.add_argument("--jobs", type=int, default=6, help="oracle runs at once")
    ns = ap.parse_args(argv)
    boot_sha = hashlib.sha256("".join(f"{x}\n" for x in BOOT.read_text().splitlines()).encode()).hexdigest()
    selected = [c for c in cases() if not ns.case or c[0] in ns.case]
    with ThreadPoolExecutor(ns.jobs) as pool:
        results = list(pool.map(lambda c: run(ns.exe, ns.sram, c[1], c[2], c[3]), selected))
    if ns.check:
        golden = json.loads(ns.check.read_text())
        if golden["boot_words_sha256"] != boot_sha:
            print("boot words differ from the golden's")
            return 1
        bad = 0
        for (name, *_), got in zip(selected, results, strict=True):
            want = golden["cases"][name]
            diff = [k for k in got if got[k] != want.get(k)]
            print(f"{name:40s} {'ok' if not diff else 'DIFFERS ' + ' '.join(diff)}")
            bad += bool(diff)
        print(f"{len(selected) - bad} of {len(selected)} cases equal")
        return 1 if bad else 0
    out = {"source": "w2_osc.py: Wave 2 OS v1.24 voice core (image 1 core 1) in sharc-org",
           "boot_words_sha256": boot_sha, "key": [KEY, KEY_OFF], "passes": PASSES,
           "on_pass": ON_PASS, "change_pass": CHANGE_PASS, "off_pass": OFF_PASS,
           "capture": {"out": f"R0..R3, S0..S3 at the routine's last instruction (saw 0x1214ce, sine 0x120bf7, triangle 0x121104, pulse 0x12176a, silent 0x1249ad: R0 / S0 four times, parabolic 0x12128f, saw pair 0x1215cb, shaped pulse 0x1216af, squeezed sine 0x122cdf, windowed sine 0x121f95, windowed triangle 0x12214a: R6..R9 / S6..S9, sync saw 0x122514, sync pulse 0x1227d7: R6..R9 / S6..S9, sync pulse saw 0x123534, sync pulse pair 0x1238a1, sync pulse fade 0x123b21, pole sine 0x122997, pole sine double 0x122b5d, warped sine 0x122e81, half warped sine 0x123035, bumped warped sine 0x123276, folded sine 0x120d86: R6..R9 / S6..S9, clipped sine 0x120fb4, parabola sum 0x12142c, gated sine 0x121e15, white noise 0x121b46, pink noise 0x121c67, saw trio 0x121883, saw ensemble 0x1219b3, square ensemble 0x121aee, fm 0x123df7, fm chain 0x12406e) for I2 = {CHANNEL:#x}, 8 x 8 hex digits per pass from {FIRST}",
                       "phase": f"DM({PHASES:#x}..+4) raw, 4 x 8 hex digits per pass from {FIRST}",
                       "noise": f"0x121aef and 0x121b47 cases: DM({NOISE:#x}..+2) as channel 0's call finds it (the end of the pass before, advanced 4 or 8 LCG steps per call traced before channel 0's), 2 x 8 hex digits per pass from {FIRST}",
                       "stack": f"0x12176b, 0x121884 and 0x1219b4 cases: DM({STACK:#x}..+16) raw at the end of pass {FIRST - 1} and of pass {PASSES - 1}, 32 x 8 hex digits",
                       "fm": f"0x123b22 and 0x123df8 cases: DM({FM_PHASES:#x}..+16) raw, 16 x 8 hex digits per pass from {FIRST}",
                       "pink": f"0x121b47 cases: DM({PINK_ROWS:#x}..+20) and DM({PINK_COUNT:#x}..+2), DM({PINK_DC:#x}..+4) raw at the end of pass {FIRST - 1}, 26 x 8 hex digits",
                       "shape": f"0x121105 and 0x1215cc cases: DM(0xc23cb..+4), 4 x 8 hex digits; 0x1214cf, 0x122b5e, 0x121e16, 0x121f96, 0x1222eb, 0x122515, 0x123277, 0x123535, 0x1238a2, 0x1227d8, 0x122998, 0x122ce0, 0x122e82, 0x123036, 0x120bf8, 0x120d87, 0x121290, 0x121cd0, 0x12176b, 0x121884, 0x1219b4, 0x123b22 and 0x123df8 cases: DM(0xc23bb..+2), 2 x 8; raw at the end of each pass from {FIRST}"},
           "cases": {}}
    for (name, note, overrides, late), r in zip(selected, results, strict=True):
        r["note"] = note
        r["overrides"] = {f"{a:#x}": f"{v:#010x}" for a, v in overrides.items()}
        r["late"] = {f"{a:#x}": f"{v:#010x}" for a, v in late.items()}
        out["cases"][name] = r
        print(f"{name:40s} last out {r['out'][-64:-56]}")
    if ns.json:
        ns.json.write_text(json.dumps(out, indent=1), newline="\n")
    return 0


if __name__ == "__main__":
    sys.exit(main())
