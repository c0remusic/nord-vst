# 16 Where the second and third envelopes' outputs go

Type: task
Status: resolved
Blocked by: 15

## Question

Ticket 15 ported the amount stage of the second and third envelopes (`DM(0xC17A2)`,
`DM(0xC17B2)`). What reads those outputs, and what do they move in the sound?

## Answer

**Found, two confirmed by run, one inferred** (2026-12-04). Detail:
`docs/research/wave2-firmware.md` 2.2.12.

- Each output is read by two SIMD blocks, PEx for the third envelope and PEy for the second, each
  times a smoothed depth word: a fixed-point pitch block (`0x1257A6`, table lookup) and a float
  control block (`0x125E28`, `clip(.., +-0.5) + 0.5`). Both run before the envelope steps.
- **Third envelope, CC 44 picks the target**: low values none, middle values the control block
  (unipolar offset depths), high values pitch (`DM(0xC1CEE)` = `0x30000000`). Run: at full amount
  the output period goes from 331.6 to 20.73 samples, four octaves.
- **Control target**: the word changes (`DM(0xC23BB)` 0 to 1) but the default oscillator routine
  `0x12142D` does not read it; 26 loads of the same record offset sit in other routines. Read as
  the shape control of other oscillator types (inferred; the type CC is not found).
- **Second envelope: filter cutoff**, fixed depth 0.99 on the cutoff's base word
  `DM(0xC1CEB)` (no CC found). Run: the default base sits on the clip, so the envelope is
  inaudible there; base `0x20000000` darkens the output 4x in first-difference RMS, and the
  envelope at amount 0.5 or 1 brings it back to the default's, bit for bit.

Nothing ported: the pitch and cutoff paths go through tables and channel routines
(`0x12142D`, `0x124D66`) not read yet. Open: the CC 44 split points, the cutoff CC, the
oscillator-type CC, and the offset depths' dependence on target and mode.
