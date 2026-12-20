# 57 Bank 0 wave 36

Type: task
Status: resolved
Blocked by: 56

## Question

Bank 0 wave 36 (routine `0x121290`, edit word `0x9E121290`): what does it play, and does a port
hold to goldens?

## Answer

Detail: `docs/research/wave2-firmware.md` 2.2.55 (2026-12-10, listing diff + run).

- The edit writes the routine word only.
- Wave 7's two parabola cores (`0x124901`), summed instead of differenced and offset by
  `c 2^31` (`c` the shape word): at `c = 0` twice one parabola, a saw-like wave; at `c = 1` the
  parabolas half a cycle apart, a sum that flattens. A DC term `(2 / 3)(inc^2 - 1)` and the gain
  `2 / (1 + (1 - c)^2 - c^2 / 2)` hold the level (description inferred from the formula).
- `w2::Oscillator::Routine::ParabolaSum`. `osc.json`: 1001 cases (40 `wave36,*`), 0 failed,
  first run. Spoils, by a temporary edit:

| Spoil | Cases failed |
  |---|---|
  | difference, wave 7's | 40 |
  | `c` not reloaded for the second core, wave 7's | 40 |
  | no `(2 / 3)(inc^2 - 1)` | 40 |
  | no offset (`c 2^31`) | 39 |
  | gain numerator 1, not 2 | 40 |
