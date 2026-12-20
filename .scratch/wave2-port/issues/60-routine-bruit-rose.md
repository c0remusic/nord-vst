# 60 Bank 0 wave 39

Type: task
Status: resolved
Blocked by: 59

## Question

Bank 0 wave 39 (routine `0x121B47`, edit word `0xA1121B47`): what does it play, and does a port
hold to goldens?

## Answer

Detail: `docs/research/wave2-firmware.md` 2.2.58 (2026-12-10, listing + run).

- The edit writes the routine word only.
- Pink noise by Voss's rows: ten held white values, one refreshed per even sample (the row of
  the counter's trailing zeros), summed with a fresh white value, times 0.2; wave 38's LCG; the DC
  blocker and wave 37's mix after.
- State: the shared LCG (as wave 38), a counter per lane `DM(5, I2)` the key on clears, the rows
  per channel (`DM(DM(0xC121F) - 32)`, `0xC28E2` for channel 0) the key on keeps. The rows and the
  DC blocker hold history from passes before the goldens, so the case records them, with the
  counter, at the end of pass 2495, and the test starts from them.
- `w2::Oscillator::Routine::PinkNoise`. `osc.json`: 1109 cases (34 `wave39,*`), 0 failed. A first
  capture without the DC blocker's state failed all 34 at pass 2496; with it, 0. Spoils, by a
  temporary edit:

| Spoil | Cases failed |
  |---|---|
  | rows never updated | 34 |
  | every matching row updated, no break | 34 |
  | no second draw | 34 |
  | scale 0.25, not 0.2 | 34 |
  | counter kept at key on | 34 |
  | no DC blocker | 34 |
