# 61 Bank 0 waves 13..17

Type: task
Status: resolved
Blocked by: 60

## Question

Bank 0 waves 13..17 (routine `0x12176B`, edit words `0x87..0x8B12176B`): what do they play, what
do their record words do, and does a port hold to goldens?

## Answer

Detail: `docs/research/wave2-firmware.md` 2.2.59 (2026-12-11, listing + run).

- Each edit writes the routine word, three frequency multiples `DM(0xC1D32..0xC1D34)` (1, 2 / 1.5 /
  3, 0.1 / 0.5), the ratios of oscillators 2 and 3 (1.0087 / 0.9914, a detune), the mix of three
  oscillators and the output gain, for channels 0..2. Read from the edit run's port writes, against
  the boot words.
- Three saws per lane: oscillator 1 at `m0` times the pitch, 2 and 3 at `(r c + 1 - c) m` times it,
  `c` the shape word (it moves 2 and 3 from their multiple to their detuned ratio). Each saw keeps
  its phase in a table of its own (`DM(0xC26E2 + 2o + l)`, the image's start values), its own
  `0.5 / inc` and gain; summed through the record's mix, out times `DM(0xC1DBA + l)`.
- The multiples are read through `I1` (broadcast to both lanes), 0 before the first key on: every
  increment is 0, `0.5 / 0` is a NaN, and the output words are all ones until the key on (run).
- `w2::Oscillator::Routine::SawTrio`; `OscRecord` holds eight oscillators' ratios and mix weights.
  `osc.json`: 1167 cases (40 `wave13,*` and `wave13,ratio1`, 4 each for waves 14..17 and `wave16,note=108`), 0 failed; the stack phases are
  recorded at the end of passes 2495 and 4499. Spoils, by a temporary edit:

| Spoil | Cases failed |
  |---|---|
  | multiples read before the first key on | 56 |
  | no shape blend (`r m` for oscillators 2, 3) | 46 |
  | one 0.5 / inc (oscillator 1's) for all three | 53 |
  | stack phases from 0, not the image's | 56 |
  | falling saw (the saw core's sign) | 56 |
  | a NaN clipped to 1 | 56 |
  | a NaN stored as the host's, not all ones | 56 |
  | two saws, not three | 56 |
  | oscillator 1 without its ratio | 1 (`wave13,ratio1`; waves 13..17 leave `DM(0xC1D8A..0xC1D8B)` at 1, so it survived the first 1165 cases) |
  | the saw's gain on the pitch increment, not the oscillator's | 1 (`wave16,note=108`, oscillator 3 at 3 times the pitch past the knee 0.2304; it survived the first 1165 cases) |
  | the cross weight with the other lane's gain | 1 (`wave16,note=108`, the same reason) |
