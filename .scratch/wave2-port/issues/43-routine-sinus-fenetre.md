# 43 Bank 0 wave 19

Type: task
Status: resolved
Blocked by: 42

## Question

Bank 0 wave 19 (routine `0x121E16`, the edit word of ticket 42's sweep): what does it play, and
does a port hold to goldens? (Waves 11, 12 hold the ported silent routine; 13..18 write many
record words and are left for their own ticket.)

## Answer

Detail: `docs/research/wave2-firmware.md` 2.2.41 (2026-12-10, listing + run).

- The edit writes the routine word only, `0x8D121E16`.
- Per lane: `v = 2^(4c)` read from a 130-word table `DM(0xC086A)` with linear interpolation, `c`
  the shape word (CC 38); each sample is a sine on the phase times `v`, times the raised-cosine
  window `0.5 (1 - sine(phase))`, plus a constant bias `s / d`; output gain the saw's taken on
  `inc * v`. At rest `v = 1`; with the shape, the sine inside the window runs up to 16 times
  faster: a resonant, formant-like sweep (description inferred from the formula).
- `w2::Oscillator::Routine::WindowedSine`, the table `kSqueezeBits`. `osc.json`: 433 cases (40
  `wave19,*`), 0 failed. Spoils, by a temporary edit:

| Edit | Cases failing |
  |---|---|
  | no interpolation | 37 |
  | no bias | 38 |
  | no window | 40 |
  | phase not squeezed | 39 |
  | gain on `inc` alone (not `inc * v`) | 1 (note 96, `v = 16`) |
  | no zero guard | 1 (base -0.8, `d = 0`) |
  | `v` unstored | 37 |
  | mix not into cleared words | 0: survives, it changes only a `-0` sum, never met here |
