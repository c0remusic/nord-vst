# 50 Bank 0 wave 28

Type: task
Status: resolved
Blocked by: 49

## Question

Bank 0 wave 28 (routine `0x1227D8`, edit word `0x961227D8`): what does it play, and does a port
hold to goldens?

## Answer

Detail: `docs/research/wave2-firmware.md` 2.2.48 (2026-12-10, listing + run).

- The edit writes the routine word only.
- A sine through one pole: each sample `cos / (1 + b^2 + 2 b sin)`, `cos` and `sin` the sine core
  a quarter period apart, `b = (0.987 - 4 inc) c` (0 when the bracket is negative), `c` the
  shape word. At rest (`c = 0`) a plain sine; the shape adds harmonics, fewer at high pitch;
  the gain `1 - 0.85 b` holds the level (description inferred from the formula).
- `w2::Oscillator::Routine::PoleSine`. `osc.json`: 721 cases (40 `wave28,*`), 0 failed, first
  run. Spoils, by a temporary edit:

| Spoil | Cases failed |
  |---|---|
  | `a` not floored at 0 | 1 (note 96) |
  | `b^2` from the register, not the store | 1 |
  | no pole (denominator 1) | 40 |
  | numerator not a quarter on | 40 |
  | no `1 - 0.85 b` gain | 39 |
  | that gain on the stored `b` | 3 |
