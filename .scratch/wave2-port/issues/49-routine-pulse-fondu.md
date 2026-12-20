# 49 Bank 0 wave 27

Type: task
Status: resolved
Blocked by: 48

## Question

Bank 0 wave 27 (routine `0x1238A2`, edit word `0x951238A2`): what does it play, and does a port
hold to goldens?

## Answer

Detail: `docs/research/wave2-firmware.md` 2.2.47 (2026-12-10, listing + run).

- The edit writes the routine word only.
- Wave 25's synced soft pulse with `v` read at `0.75 c` and doubled (`2^(3c + 1)`), faded by a
  soft pulse of the master phase a quarter period on (less two increments), with the edge fixed
  at 0.5; minus `1 - 0.5 a2 / (1 - a2)`; no saw; output `g(inc) out`. A synced pulse gated by a
  square at the oscillator's own frequency (description inferred from the formula).
- `w2::Oscillator::Routine::SyncPulseFade`; `squeezeFactor` now takes the register's double.
  `osc.json`: 681 cases (40 `wave27,*`), 0 failed, first run. Spoils, by a temporary edit:

| Spoil | Cases failed |
  |---|---|
  | `v` read at `c`, not `0.75 c` | 36 |
  | master phase not shifted | 40 |
  | shifted a quarter only (no `- 2 inc`) | 40 |
  | no constant | 40 |
  | output as wave 25's (`-0.5 g(fi)`) | 40 |
  | `a2` as wave 25's (`CLIP -1`) | 40 |
