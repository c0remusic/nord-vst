# 38 The shape control of wave 7

Type: task
Status: resolved
Blocked by: 37

## Question

The parabolic routine (ticket 37) reads two shape words the control block `0x125E59` stores each
pass; the port took them as inputs. Port the block's half that makes them, held to the recorded
words, so wave 7 plays from the voice's own state.

## Answer

Detail: `docs/research/wave2-firmware.md` 2.2.36 (2026-12-09, listing + run).

- The block stores `DM(0xC23CB)` = `clip(y0 + DM(0xC2A26), +-0.5) + 0.5`, `y0` the smoothed base
  `DM(0xC1CF0)` (`y = y * 0.995 + x * 0.005` from 0, as the resonance's of ticket 20). The PEy lane
  stores the same sum (an `R12 <-> S0` swap hands it the PEx value): `DM(0xC23CC)` equals it.
- The second word `DM(0xC23CD/CE)` = `clip((DM(0xC2A28) + y2) * DM(0xC2283) + y4 * DM(0xC17B2),
  +-1)` (listing), 0 in every capture; not modelled, nor `DM(0xC2A26)` (0 in every capture).
- `w2::Control::setBase`, `shape()`. `w2_osc_test` now runs the control block from pass 0 and
  feeds its shape word to the oscillator, and compares it with the recorded words at every pass:
  279 cases (one more, the base at 0.8, past the clip), 0 failed. Spoils seen failing: the shape
  word left at 0 (control); by a temporary edit, the base not smoothed (37 cases), the smoothing
  from -0.5 instead of 0 (37), no clip (1).

Not done: which panel control writes `DM(0xC1CF0)`; the modulation terms that were 0 here.
