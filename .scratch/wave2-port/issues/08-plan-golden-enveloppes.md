# 08 Golden plan: envelopes

Type: plan
Status: resolved
Blocked by: 07

## Question

Envelopes come first in the port order. Before any port ticket: what is swept in the oracle,
which DSP code the envelope ends up as, what a golden holds, and what the port is held to
(exact goldens from the Wave 2 firmware, or nothing).

## Answer

Plan settled 2026-12-04 from runs; the facts are in `docs/research/wave2-firmware.md` 2.2.5.

**Where the envelope is.** In the voice core's pass body, not in a channel routine: the amp
level is stored at `0x126764` into `DM(0xC1790)` once per pass (slot 0), and a stage pointer
`DM(0xC1792)` walks per-slot records at `0xC1474 + 0x24 k`, the Stage 4's record-chain design,
whose decay threshold is the smoothed sustain (`0xC147A + 0x24 k`). One level per pass = one per
4 frames. A second envelope (`DM(0xC179E)`, stored at `0x12678B`) answers the CC 52..55 group;
the third group's level word is not found.

**Inputs, all written by the ARM.** The boot words (`w2_ports.py`), the key word (MIDI note on
/ off, `w2_midi.py`), and per control the word its CC writes: attack / decay / release
`(v - 64) << 24`, sustain `v / 127 - 0.5`, at `DM(0xC1B22..0xC1B24)` / `DM(0xC1CF6)` (amp).

**Goldens.** For each control, v in 0, 16, ..., 112, 127 with the others at the boot's values
(plus sustain 0 / 64 / 127 crossed with decay 0 / 64 / 127): note on before pass 4, note off at a
fixed pass after the level settles, and per pass, until the level is 0 or 2,000 passes:
`DM(0xC1790)` raw word, `DM(0xC1792)`, and the 4 frames at words 80..87 of `0xC0000` as the
end-to-end check. Stored as JSON under `docs/research/data/wave2/` by a capture tool (replay
script included, so each golden can be rerun).

**What the port is held to.** A C++ envelope that runs the pass body's instructions from the
record fetch to the store at `0x126764`, in their order, at one step per 4 frames; equal to the
raw words of the goldens (bit for bit, if the core's 40-bit float registers are not involved:
to check in MODE1 before porting). The ARM side is the two value formulas above and nothing more.

**Order of the port tickets.**
1. Capture tool and amp envelope goldens (the sweeps above).
2. Read the pass-body envelope code (`0x126600..0x126790`) and the record chain; port the amp
   envelope; test against 1.
3. Tell the second envelope (and find the third's word) apart as filter or mod by what they
   move (the filter's cutoff word or the oscillator's), then the same goldens and port.
4. The envelope functions with no CC found yet (fast attack `0xB0`, filter env invert `0xC1`,
   mod env mode `0xA3`, velocity to envelope): a door to send them (the 45 unnamed CCs first,
   then the edit framework or the message switch), then their goldens.

Not decided here: the plugin's controls for these (a host parameter or a panel addition; the
map defers that to the end of the route).
