# 17 Port the oscillator pitch path

Type: task
Status: resolved
Blocked by: 16

## Question

Ticket 16 found that the third envelope reaches the oscillator pitch through the voice core's
pitch block (`0x1257A6`) when CC 44 routes it there. Can that block, from the key and the
envelope to the oscillator's increment `DM(0xC23A5)`, be ported word for word?

## Answer

**Ported, word for word** (2026-12-04, run). Detail: `docs/research/wave2-firmware.md` 2.2.13.

- `tools/wave2/w2_pitch.py` captures `pitch.json`: the clipped sum `DM(0xC23A3)` and the
  increment `DM(0xC23A5)` of every pass, 34 cases (notes, pitch routing at five amounts, times,
  hold, both clip ends, tune words, changes with the key held), and the image's pitch table.
- `w2::Pitch` (`source/synth/w2_pitch.h`): fixed-point smoothing of the tune and depth words,
  `sum = tune + key + 2 * SSF(depth, FIX(previous pass's env3 output, 30))`, clip 88 semitones,
  table read at half-semitone steps with 40-bit interpolation. The table is embedded as read.
- ctest `w2_pitch`: 34 of 34 with `AdEnv` and `EnvAmount` driving it from pass 0; six spoils
  (FIX truncating, SSF rounded, double interpolation, no depth smoothing, no tune smoothing, no
  key offset) and two negative controls seen failing.

Not ported: three modulation terms that are 0 in every capture, the cutoff half (PEy), the other
channels, the tune CCs' maps, the key offset's origin, and the oscillator that reads the
increment.
