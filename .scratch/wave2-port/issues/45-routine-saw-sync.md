# 45 Bank 0 wave 21

Type: task
Status: resolved
Blocked by: 44

## Question

Bank 0 wave 21 (routine `0x1222EB`, edit word `0x8F1222EB`): what does it play, and does a port
hold to goldens?

## Answer

Detail: `docs/research/wave2-firmware.md` 2.2.43 (2026-12-10, listing + run).

- The edit writes the routine word only.
- A saw at `v = 2^(4c)` times the oscillator's frequency, restarted by the oscillator's own phase
  (hard sync): the slave phase is the master phase times `v` (unsigned multiply, `<< 7`). Both
  discontinuities are softened by a squared ramp `(1 - min(1, |q h|))^2`: the slave's wrap
  (located from the master phase shifted by `-1/v` and clipped at `TRUNC(v) 2^25`), and the
  master's reset, weighted by `-(v - TRUNC v)`, the fraction of a slave cycle cut off. Output
  gain the saw's on `inc * v`, negated. At rest `v = 1`: a plain saw; the shape sweeps the synced
  saw up to 16 times the frequency (description inferred from the formula).
- `w2::Oscillator::Routine::SyncSaw`. `osc.json`: 513 cases (40 `wave21,*`), 0 failed, first
  run. Spoils, by a temporary edit:

| Spoil | Cases failed |
  |---|---|
  | no slave wrap correction | 40 |
  | no clip at `n 2^25` | 2 |
  | no master term | 37 |
  | UUF rounded (not truncated) | 40 |
  | fraction not taken (`fr = v`) | 40 |
  | output not negated | 40 |
