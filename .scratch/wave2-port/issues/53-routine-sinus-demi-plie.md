# 53 Bank 0 wave 31

Type: task
Status: resolved
Blocked by: 52

## Question

Bank 0 wave 31 (routine `0x122E82`, edit word `0x99122E82`): what does it play, and does a port
hold to goldens?

## Answer

Detail: `docs/research/wave2-firmware.md` 2.2.51 (2026-12-10, listing diff + run).

- The edit writes the routine word only.
- Wave 30's `w`; each half period on its own: the half's phase runs through its half of the sine
  at speed `1 / (1 - w)`, then holds at the half's end until the next half. At rest a plain
  sine; with the shape each half is squeezed and followed by a flat run (a pulse-like sine;
  description inferred from the formula).
- `w2::Oscillator::Routine::HalfWarpedSine`, wave 30's block with a switch. `osc.json`: 841
  cases (40 `wave31,*`), 0 failed, first run. Spoils, by a temporary edit:

| Spoil | Cases failed |
  |---|---|
  | second half not shifted | 40 |
  | no hold at 1 (no `CLIP`) | 5 (the cases where `w` is large) |
  | top bit kept | 40 |
