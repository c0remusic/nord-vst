# 37 Bank 0 wave 7

Type: task
Status: resolved
Blocked by: 36

## Question

Bank 0 wave 7 is type 7, routine `0x121105` (Parabolic by the name strings of ticket 36). What does it
play, which inputs does it read, and does a port hold to goldens?

## Answer

Detail: `docs/research/wave2-firmware.md` 2.2.35 (2026-12-09, run + listing).

- The edit writes the routine word only (`0x87121105`, ticket 32's run).
- `0x121105..0x12128F`: the triangle's two parabola cores (`0x124901`, ticket 32) with a moving
  offset. Per lane, from oscillator 1's fixed increment: the saw's gain; a shape
  `sh = clip(m1 + m2, +-1) * (1 - clip(1.5 inc, +-1))`, with `m1`, `m2` the words
  `DM(0xC23CB + l)` / `DM(0xC23CD + l)` the control block `0x125E59` stores each pass (before the
  oscillator runs); the core offset `2 * FIX(sh - 1 BY 30)` (half a cycle at `sh = 0`: the
  triangle); the output gain times `1 / (1 - sh^2)`.
- `m1` is `clip(base + modulation, +-0.5) + 0.5` with `base` the smoothed `DM(0xC1CF0)` (boot -0.5,
  so 0 at rest); the oscillator port takes `m1`, `m2` as inputs (`setShapeInputs`), and
  `w2_osc.py` records them per pass for this routine.
- `w2::Oscillator::Routine::Parabolic`. `osc.json`: 278 cases (34 `wave7,*` and three with the base
  at 0.25, -0.3 and moved to 0.4 at pass 3000), 0 failed. Spoils seen failing: the saw core on
  `wave7,default` (control); by a temporary edit, the previous pass's shape words (1 case), no
  shape (37), no `1 / (1 - sh^2)` (3), the offset from the unstored shape (6), the `1.5 inc` term
  dropped (37).

Not done: the control block's PEx half (what makes `m1`, `m2`), so the plugin cannot drive the shape
yet; which panel control moves `DM(0xC1CF0)`.
