# 58 Bank 0 wave 37

Type: task
Status: resolved
Blocked by: 57

## Question

Bank 0 wave 37 (routine `0x121CD0`, edit word `0x9F121CD0`): what does it play, and does a port
hold to goldens?

## Answer

Detail: `docs/research/wave2-firmware.md` 2.2.56 (2026-12-10, listing + run).

- The edit writes the routine word only.
- A sine gated by a second sine. Oscillator 2 runs at the pitch times `r = 2^(4c) / 2` (wave 19's
  table, `c` the shape word) and gives a window `y^3 g2 + (1 - g2) / 4`, `y` its sine raised to
  0..1, `g2` the saw's gain at its own pitch (the window flattens to 1/4 as it rises); oscillator
  1 plays the sine at the pitch, times the window, times `1.5 g`. A DC blocker follows, then a mix
  of its own: one source per lane, direct plus cross, times out (description inferred from the
  formula).
- `w2::Oscillator::Routine::GatedSine`. `osc.json`: 1041 cases (40 `wave37,*`), 0 failed, first
  run. Spoils, by a temporary edit:

| Spoil | Cases failed |
  |---|---|
  | no window | 40 |
  | window `y^2`, not `y^3` | 40 |
  | gain `1 g`, not `1.5 g` | 40 |
  | no DC blocker | 40 |
  | no clip at 0.5 | 0: survives, `inc r` stays under 0.5 in these cases |
  | the mix's sum stored before `out`, as the common mix | 0: survives, the sum keeps within 24 bits here |
