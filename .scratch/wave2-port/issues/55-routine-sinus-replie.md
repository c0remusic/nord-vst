# 55 Bank 0 wave 34

Type: task
Status: resolved
Blocked by: 54

## Question

Bank 0 wave 34 (routine `0x120BF8`, edit word `0x9C120BF8`): what does it play, and does a port
hold to goldens?

## Answer

Detail: `docs/research/wave2-firmware.md` 2.2.53 (2026-12-10, listing + run).

- The edit writes the routine word only. `0x120BF8` is the entry the header of `w2_osc.h` had
  listed as not ported ("another oscillator type"); it is bank 0 wave 34.
- A folded sine: `|sine (1 + c) + 1 - c|`, `c` the shape word. At `c = 0` a rectified sine (twice
  the pitch); toward `c = 1` the plain sine lifted; toward `c = -1` flat. A cubic bump
  `(1 - min(1, a / (2 pi inc)))^3 (2 / 3) pi inc` rounds the fold's corner; a quartic `P(c)` is
  taken off as DC, and 0x121F96's DC blocker follows (description inferred from the formula).
- `w2::Oscillator::Routine::FoldedSine`. `osc.json`: 921 cases (40 `wave34,*`), 0 failed, first
  run. Spoils, by a temporary edit:

| Spoil | Cases failed |
  |---|---|
  | no fold (no `ABS`) | 39 |
  | no bump | 40 |
  | no `P(c)` offset | 40 |
  | no DC blocker | 40 |
  | bump squared, not cubed | 40 |
