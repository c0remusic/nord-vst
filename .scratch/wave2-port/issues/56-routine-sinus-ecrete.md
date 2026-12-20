# 56 Bank 0 wave 35

Type: task
Status: resolved
Blocked by: 55

## Question

Bank 0 wave 35 (routine `0x120D87`, edit word `0x9D120D87`): what does it play, and does a port
hold to goldens?

## Answer

Detail: `docs/research/wave2-firmware.md` 2.2.54 (2026-12-10, listing + run).

- The edit writes the routine word only.
- The sine of a clipped ramp: the phase, as `x` in -1..1, times `m`, clipped to +-1, read as a
  quarter-cycle sine: a rounded square whose edges take `1 / m` of the period. `m = min(max(0.182
  / inc, 2), 2 + 14 c^2)`: the shape word sharpens the edges, the pitch keeps them at least a few
  samples long. Two cubic bumps at the edges, `(2 / pi) / m` as DC, output `-2` times the saw's
  gain (description inferred from the formula).
- `w2::Oscillator::Routine::ClippedSine`. `osc.json`: 961 cases (40 `wave35,*`), 0 failed, first
  run. Spoils, by a temporary edit:

| Spoil | Cases failed |
  |---|---|
  | no clip at 1 | 38 |
  | no cap `2 + 14 c^2` | 40 |
  | no floor 2 | 8 (the high notes, where `0.182 / inc` falls under 2) |
  | no bumps | 38 |
  | gain without `-2` | 40 |
