# 42 Bank 0 wave 10, and the edit words of waves 11..40

Type: task
Status: resolved
Blocked by: 41

## Question

Bank 0 wave 10: what does the edit write, what does its routine play, does a port hold to goldens?
And, to chain the next waves, what does each edit of waves 11..40 write?

## Answer

Detail: `docs/research/wave2-firmware.md` 2.2.40 (2026-12-10, run + listing).

- Wave 10 writes the routine word only, `0x85122B5E`.
- `0x122B5E..0x122CDF`: the sine core `0x12495B` on a squeezed phase. Per lane: `K = 1 + 15 c^2`
  (`c` the shape word `DM(0xC23BB)`), `k = min(max(0.182 / inc, 1), K)`; each sample is the core on
  `2 * FIX(clip(p / 2^31 * k, +-1) BY 30)` minus `1 - 1 / k`; output gain `-g * out`, `g` the
  sine's. At rest `k = 1`: a sine. With the shape, one cycle of sine squeezed into `1 / k` of the
  period and held at its ends; `0.182 / inc` caps `k` as the pitch rises (`k = 1` from
  `inc` = 0.182; inferred from the formula).
- `w2::Oscillator::Routine::SqueezedSine`; the sine core split out (`sineCore`). `osc.json`: 393
  cases (38 `wave10,*`), 0 failed. Spoils seen failing: the saw core, the shape word at 0
  (controls); by a temporary edit, no `15 c^2` (4 cases), no `0.182 / inc` floor (4), no bias (4),
  the gain not negated (38), no clip (4). `k` taken unstored survives (the floor's 40-bit value
  rounds the same in these cases).
- **Edit words of waves 11..40** (run: one ARM run, note on, then CC 12 = 11..40, each event's
  core-1 words against the boot), in `wave2-firmware.md` 2.2.40: waves 11, 12, 32 hold the silent
  routine; 13..17 `0x12176B` with oscillator-record words; 18 and 40 `0x121884` and `0x1219B4`
  with a ratio table; 22..24 `0x122515` with a width word; the others one routine word each.

Not read: the wave's display name.
