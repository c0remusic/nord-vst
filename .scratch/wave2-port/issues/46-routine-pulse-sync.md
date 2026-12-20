# 46 Bank 0 waves 22..24

Type: task
Status: resolved
Blocked by: 45

## Question

Bank 0 waves 22..24 (routine `0x122515`; edit words `0x90..0x92122515`, with the width word
`DM(0xC1D46)` at `0x40000000`, `0x55555580`, `0x73333300`, and output gains for 22, 23): what do they
play, and does a port hold to goldens?

## Answer

Detail: `docs/research/wave2-firmware.md` 2.2.44 (2026-12-10, listing + traces + run).

- One routine, three widths. A soft-edged pulse on a slave phase at `v = 2^(4c)` times the
  frequency (the master phase times `v`, plus the width word), its duty set by the width, faded
  at each master period by a soft pulse of the master phase (a hard sync), plus the clipped
  width as an offset; then wave 20's DC blocker. Gains: the saw's on `inc` and on `inc * v`, and
  `(1 - |w|) / (1 - |wc|)`. Wave 22 (`w = 0`) is a square at rest; 23, 24 narrower pulses
  (description inferred from the formula).
- The width is read through `I1` (`DM(-12, I1)`), which is 0 until the first key on binds it to
  the channel record (`0xC1D52`, traced): before it the word is 0, so `w = -1` and the gain
  `(1 - |w|) / ...` is 0; the goldens are silent until the key on. Both lanes read the same word.
- `c = inc * v` is taken from the registers (the `FLOAT` and the interpolated `v`), not from their
  stores; a port on the stored values is 1 to 2 ulp off on fast pitch moves (22 cases), found by
  tracing the routine's registers against a 40-bit model.
- `w2::Oscillator::Routine::SyncPulse`; the soft pulse `softPulse` and the DC blocker `dcBlock`
  shared. `osc.json`: 561 cases (40 `wave22,*`, 4 each for 23 and 24), 0 failed. Spoils, by a
  temporary edit:

| Spoil | Cases failed |
  |---|---|
  | width read before the first key on | 48 |
  | `c` from the stored `fi` and `v` | 22 |
  | no DC blocker | 48 |
  | no master fade | 45 |
  | no width offset (`+ wc`) | 6 (waves 23, 24; wave 22's `wc` is 0) |
  | width not added to the slave phase | 45 |
  | no `(1 - |w|) / (1 - |wc|)` gain | 48 |
  | width not clipped | 48 |
