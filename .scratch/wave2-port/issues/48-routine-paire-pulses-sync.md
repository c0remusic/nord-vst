# 48 Bank 0 wave 26

Type: task
Status: resolved
Blocked by: 47

## Question

Bank 0 wave 26 (routine `0x123535`, edit word `0x94123535`): what does it play, and does a port
hold to goldens?

## Answer

Detail: `docs/research/wave2-firmware.md` 2.2.46 (2026-12-10, listing + run).

- The edit writes the routine word only.
- Wave 25's routine with two synced soft pulses multiplied: one at `2v` (`v = 2^(4c)`), one at
  `v / 2` a quarter period on, each scaled by the saw's gain on its own rate and lifted by 1;
  the master's fade `0.25 soft + 0.25`; times the oscillator's saw, plus `1 - a2 / (2 (1 - a2))`.
  The constant pool at `I0 = 0xC2264` supplies 0.5, 1, the shift 25 and -31 (read from the image).
- `w2::Oscillator::Routine::SyncPulsePairSaw`. `osc.json`: 641 cases (40 `wave26,*`), 0 failed,
  first run. Spoils, by a temporary edit:

| Spoil | Cases failed |
  |---|---|
  | no second pulse | 40 |
  | second pulse not a quarter on | 40 |
  | second pulse at `2v`, not `v / 2` | 40 |
  | master fade `0.5 soft + 0.5` (wave 25's) | 40 |
  | `v` not doubled | 39 |
  | the constant as wave 25's (`1 - 0.5 a2 / (1 - a2)`) | 0: survives, doubling the divisor is exact |
