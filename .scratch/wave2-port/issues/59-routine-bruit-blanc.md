# 59 Bank 0 wave 38

Type: task
Status: resolved
Blocked by: 58

## Question

Bank 0 wave 38 (routine `0x121AEF`, edit word `0xA0121AEF`): what does it play, and does a port
hold to goldens?

## Answer

Detail: `docs/research/wave2-firmware.md` 2.2.57 (2026-12-10, listing + run).

- The edit writes the routine word only.
- White noise: an LCG `x = x * 0x0BB38435 + 0x3619636B` per lane, `x / 2^31` as the sample; no
  phase, no pitch, no shape. Wave 37's own mix follows.
- The state `DM(0xC3A6A..0xC3A6B)` (the image's 1 and 2) is one for all sixteen channels: each pass
  every channel running the routine draws four steps in turn (64 steps a pass, run; 60 on the key
  on's pass, where channel 0 runs another routine). The port keeps the state per oscillator
  (`setNoise`); the goldens record the state channel 0's call finds, and the test seeds it each
  pass. Sharing one state across voices, as the firmware does, is the engine's business, open.
- `w2::Oscillator::Routine::WhiteNoise`. `osc.json`: 1075 cases (34 `wave38,*`), 0 failed, first
  run. Spoils, by a temporary edit:

| Spoil | Cases failed |
  |---|---|
  | Numerical Recipes' LCG (1664525, 1013904223) | 34 |
  | `FLOAT` unsigned | 34 |
  | lane 1 drawn on lane 0's state | 0: survives, the boot's mix words weigh lane 1's samples 0 (both output lanes carry lane 0's) |
  | the common mix in place of `0x121CD0`'s | 0: survives for the same reason; the listing, not the goldens, picks the mix |
