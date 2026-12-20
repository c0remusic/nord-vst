# 44 Bank 0 wave 20

Type: task
Status: resolved
Blocked by: 43

## Question

Bank 0 wave 20 (routine `0x121F96`, edit word `0x8E121F96`): what does it play, and does a port
hold to goldens?

## Answer

Detail: `docs/research/wave2-firmware.md` 2.2.42 (2026-12-10, listing + run).

- The edit writes the routine word only.
- Per lane: `v = 2^(4c)` as wave 19's; `c = inc * v`, stored, the saw's gain on it and `0.5 / c`.
  Each oscillator: the triangle's two parabola cores on the phase times `v`, times the
  raised-cosine window `0.5 (1 - sine(phase))`. Then a one-pole DC blocker per lane,
  `y = (x - x') + k y'`, `k = 0x3F7F9DB2` (about 0.998). At rest `v = 1`; with the shape the
  triangle inside the window runs up to 16 times faster (description inferred from the formula).
- Two facts the goldens forced: the key-on routine `0x1206DA` clears the DC blocker's state
  (`DM(-32, I7)`, `DM(-30, I7)`), and the SSFR multiply rounds ties to even (three cases with
  `v` exactly 1 or 16 were 1 ulp off with ties up).
- `w2::Oscillator::Routine::WindowedTriangle`. `osc.json`: 473 cases (40 `wave20,*`), 0 failed.
  Spoils, by a temporary edit:

  | Spoil | Cases failed |
  |---|---|
  | no DC blocker | 40 |
  | DC state kept at key on | 40 |
  | SSFR ties rounded up (not to even) | 3 (`v` exactly 1 or 16) |
  | no window | 40 |
  | phase not scaled by `v` | 40 |
  | `c` reloaded for the second parabola core | 34 |
