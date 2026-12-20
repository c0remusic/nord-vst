# 52 Bank 0 wave 30

Type: task
Status: resolved
Blocked by: 51

## Question

Bank 0 wave 30 (routine `0x122CE0`, edit word `0x98122CE0`): what does it play, and does a port
hold to goldens?

## Answer

Detail: `docs/research/wave2-firmware.md` 2.2.50 (2026-12-10, listing + run).

- The edit writes the routine word only.
- A sine on a bent phase (phase distortion): the phase, as `x` in -1..1, runs through the sine's
  first part at speed `1 / (1 - w)` and the rest at `1 / (1 + w)`, `w = (1 - (1 - c)^2)` times
  `1 - min(1, 5.5 inc)`. At rest `w = 0`, a plain sine; the shape leans it toward a saw-like
  sweep, less so at high pitch (description inferred from the formula).
- `w2::Oscillator::Routine::WarpedSine`. `osc.json`: 801 cases (40 `wave30,*`), 0 failed,
  first run. Spoils, by a temporary edit:

| Spoil | Cases failed |
  |---|---|
  | no bend (`y = x`) | 40 |
  | shape not squared (`e = c`) | 37 |
  | no pitch limit | 39 |
  | `FIX` truncating | 38 |
  | switch on `> 1`, not `>= 1` | 0: survives, `lo` never lands on exactly 1 here |
