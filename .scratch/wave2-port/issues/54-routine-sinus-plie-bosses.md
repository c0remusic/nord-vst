# 54 Bank 0 wave 33

Type: task
Status: resolved
Blocked by: 53

## Question

Bank 0 wave 33 (routine `0x123036`, edit word `0x9B123036`): what does it play, and does a port
hold to goldens?

## Answer

Detail: `docs/research/wave2-firmware.md` 2.2.52 (2026-12-10, listing + run).

- The edit writes the routine word only.
- Wave 30's bent phase, taken on the pitch increment, read as a cosine (a quarter on) and lifted
  by `(2 / pi) w`; plus two cubic bumps `(1 - min(1, |x| / (2 inc)))^3` scaled by
  `(2 / 3) pi (1 / (1 - w) - 1 / (1 + w)) inc`, one where the phase is at a half, one at `w`: they
  round the corners the bend makes (description inferred from the formula). Output the saw's
  gain.
- `w2::Oscillator::Routine::BumpedWarpedSine`. `osc.json`: 881 cases (40 `wave33,*`), 0 failed,
  first run. Spoils, by a temporary edit:

| Spoil | Cases failed |
  |---|---|
  | no bump at the half | 35 |
  | no bump at `w` | 39 |
  | no `(2 / pi) w` offset | 39 |
  | bent sine not a quarter on | 40 |
  | bump squared, not cubed | 39 |
