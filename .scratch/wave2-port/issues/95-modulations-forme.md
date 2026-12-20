# 95 The osc envelope and the LFO on the W2 shape

Type: task
Status: resolved (2026-12-19)
Blocked by: 38, 85, 93

Under OSC TYPE W2 only OSC CTRL (CC 38's base, `w2::Control`) moved the shape: the osc envelope and
the LFO, which on the Wave 2 reach the control block's `DM(0xC2A26)` side and a second shape word
(ticket 85), were left out of the voice.

## What to build

- Read the control block's PEx half to the end: which words its modulation term reads, which it
  writes, which routine reads which.
- Goldens with the third envelope on the control target and with an LFO value; port the term into
  `w2::Control`, each routine fed the words it reads; wire the voice's osc envelope and LFO.

## Acceptance criteria

- [x] The block's three words equal the oracle at every pass with the envelope and the LFO on, with
  controls that fail.
- [x] Through the voice, every W2 ANALOG wave equals `w2::Oscillator` fed the same words, with the
  modulations moving; leaving them out shows.

## Answer

**The block (listing `0x125E28..0x125E5E`, channel 0).** F0 = `DM(0xC1B12)` + `DM(0xC2A26)`;
F8 = (`DM(0xC1B14)` + `DM(0xC2A28)`) * `DM(0xC2282)` + `DM(0xC1B16)` * `DM(0xC17B2)`. Every word comes
from PEx; the swaps hand PEy the PEx values, so both lanes store the same:
`DM(0xC23BB)` = clip(F0 + F8, +-0.5) + 0.5, `DM(0xC23CB)` = clip(F0, +-0.5) + 0.5,
`DM(0xC23CD)` = clip(F8, +-1). `DM(0xC1B14)` and `DM(0xC1B16)` are elements 2 and 4 of the smoothing
loop (`DM(0xC1CF2)`, `DM(0xC1CF4)`), from 0 (run). Routines `0x121105` and `0x1215CC` read
`DM(0xC23CB)` and `DM(0xC23CD)`; every other routine that reads a shape word reads `DM(0xC23BB)`.

**The inputs (run).** `DM(0xC17B2)` is the third envelope's amount stage (ticket 15), read as the
pass before left it. `DM(0xC2282)` is written once a pass at `0x1266B8` from
`DM(DM(0xC0205) + 0x40)`, the exchange block (`0xC0140` in the oracle; `DM(0xC2284)` gets its
FIX BY 30, the pitch's LFO term). No core-1 code writes the block: the LFO runs outside the voice
core. The load comes after the control block in the pass, so the block reads the pass before's.

**Goldens.** `w2_osc.py`, 11 cases in `osc.json`: waves 7, 8, 9 with the envelope at CC 45 = 127
and 32 (CC 44 = 64's words: depth 1, offset depths 0 / -1), with an LFO value fed through the
exchange block at depth 0.5 (0.5, then -0.8 at pass 3000), wave 7 held, wave 8 with a base, the
envelope and the LFO at once.

**Port.** `w2::Control::setDepths` and `step(lfo, env)` (`control()`, `shape()`, `second()`);
`w2::Oscillator::setControl` feeds each routine its words. ctest `w2_osc` 1270 of 1270. Seen
failing: the LFO of the same pass (4 cases at pass 3000), the envelope depth not smoothed (8
cases); controls: no modulation (wave 7, 8, 9), wave 8 on `DM(0xC23CB)`, wave 7 without the
second word.

**The voice (`AnalogVoices::processW2`).** F8's envelope term: the osc envelope's level this call
(the Stage 4's ADR or the Wave 2's AD / AR) through a `w2::EnvAmount` at ENV AMT / 60, offset depths
0 / -1, at depth 1 (0 under ENV TO PITCH); its smoothed amount starts at the boot's settled 0, so a
group's first note carries no boot transient. The LFO term: the Stage 4 LFO's OSC CTRL offset at
depth 1. `analog_section`: 41 W2 ANALOG waves, 0 words off with ENV AMT 20 and the LFO moving;
leaving the modulations out moves the 35 waves that read a shape word (seen failing before the
reference took them: 606446 words off).

Open, not invented:

- The Wave 2's LFO itself (generator, rate, waves): outside the voice core; the Stage 4's stands in.
- `DM(0xC2A26..0xC2A29)`: 0 in every capture, no writer read.
- ENV AMT's whole steps on the ARM's bits (`kAmount3Bits`) rather than k / 60: differ in the low bits.
- The PEy half's F8 (`DM(0xC1B15)`, `DM(0xC1B17)`), which would move the filter's position; no
  captured CC writes its depths.
