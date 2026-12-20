# 47 Bank 0 wave 25

Type: task
Status: resolved
Blocked by: 46

## Question

Bank 0 wave 25 (routine `0x123277`, edit word `0x93123277`): what does it play, and does a port
hold to goldens?

## Answer

Detail: `docs/research/wave2-firmware.md` 2.2.45 (2026-12-10, listing + run).

- The edit writes the routine word only.
- Wave 22's soft pulse on the slave phase (`v = 2^(4c)` times the frequency, edge 0.5, no width
  word), scaled by the saw's gain on `inc * v` and lifted by 1, faded by the master's soft pulse,
  times the master's saw (scaled by the saw's gain on `inc`) minus 1, plus a constant
  `1 - 0.5 a2 / (1 - a2)`; output `-0.5 g(inc) out`. A synced pulse ring-modulating the
  oscillator's own saw (description inferred from the formula).
- `w2::Oscillator::Routine::SyncPulseSaw`, sharing `softPulse`. `osc.json`: 601 cases (40
  `wave25,*`), 0 failed, first run. Spoils, by a temporary edit:

| Spoil | Cases failed |
  |---|---|
  | `c` from the stored `fi` and `v` | 21 |
  | the stored `a2` in `a2 / (1 - a2)` | 0: survives, `a2` loses no bits in its store here |
  | no master fade | 40 |
  | no constant `1 - 0.5 a2 / (1 - a2)` | 40 |
  | no master saw | 40 |
  | slave pulse not scaled by `g(c)` | 40 |
  | output not negated | 40 |
