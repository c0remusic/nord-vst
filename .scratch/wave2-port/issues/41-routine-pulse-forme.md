# 41 Bank 0 wave 9

Type: task
Status: resolved
Blocked by: 40

## Question

Bank 0 wave 9: what does the edit write, what does its routine play, and does a port hold to goldens?

## Answer

Detail: `docs/research/wave2-firmware.md` 2.2.39 (2026-12-09, run + listing).

- The edit writes the routine word only, `0x851215CC` (run, CC 12 = 9 after a note on).
- `0x1215CC..0x1216AF`: the pulse core `0x1247F6` of ticket 33 at gain 0.7, its width set by the
  shape words: per lane `L = 1 - clip(5.5 inc, +-1)`, `x = clip(clip(m1, +-L) + m2, +-1)`,
  `w = 2 * FIX(x BY 30) - 0x80000000`; output gain `-DM(0xC1DBA + l)`. At rest (`m1` ~ 0) the
  width is half a cycle, a square; `m1` toward 1 narrows it toward 0 (silence); `L` limits the
  width at high pitch (`5.5 inc` reaches 1 at an increment of 0.18).
- `w2::Oscillator::Routine::ShapedPulse`; `pulse()` takes the gain scale. `osc.json`: 355 cases (34
  `wave9,*` and four moving the base), 0 failed; the shape words equal `w2::Control`'s every pass.
  Spoils seen failing: the saw core, the shape word left at 0 (controls); by a temporary edit, no
  pitch limit (1 case), the limit without 5.5 (1), full gain (38), the output not negated (38), no
  half-cycle bias (38). `m2` ignored survives: it is 0 in every capture (ticket 38).

Not read: the wave's display name; a case where the pitch limit bites more than once.
