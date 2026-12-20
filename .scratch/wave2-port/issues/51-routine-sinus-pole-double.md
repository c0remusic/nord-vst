# 51 Bank 0 wave 29

Type: task
Status: resolved
Blocked by: 50

## Question

Bank 0 wave 29 (routine `0x122998`, edit word `0x97122998`): what does it play, and does a port
hold to goldens?

## Answer

Detail: `docs/research/wave2-firmware.md` 2.2.49 (2026-12-10, listing diff + run).

- The edit writes the routine word only.
- Wave 28's routine with four changes: `a = 0.98 - 8 inc`, the level gain `1 - 0.7 b`, `b^2` and
  `2 b` from the register (not the store), and the denominator's sine on twice the phase:
  `cos / (1 + b^2 + 2 b sin 2x)`, an octave of the pole against the fundamental (description
  inferred from the formula).
- `w2::Oscillator::Routine::PoleSineDouble`, wave 28's block with the four switches.
  `osc.json`: 761 cases (40 `wave29,*`), 0 failed, first run. Spoils, by a temporary edit:

| Spoil | Cases failed |
  |---|---|
  | sine on the phase, not twice it | 39 |
  | `b^2` and `2 b` from the store | 2 |
  | 0.987, wave 28's | 39 |
  | slope 4, wave 28's | 39 |
  | gain `1 - 0.85 b`, wave 28's | 39 |
