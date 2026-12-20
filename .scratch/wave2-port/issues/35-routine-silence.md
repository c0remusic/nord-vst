# 35 Bank 0 wave 6

Type: task
Status: resolved
Blocked by: 34

## Question

Bank 0 wave 6 is type 6, routine `0x1249A2` (shared with types 11, 12, 36 and 47). Which words does
its edit write, and what does the routine play on channel 0?

## Answer

Detail: `docs/research/wave2-firmware.md` 2.2.32 (2026-12-09, run + listing).

- The edit writes the routine word only, `DM(0xC1B0A)` = `0x851249A2`.
- `0x1249A2..0x1249AD` stores `R0 = 0` to the four samples of each lane (`DM(-15 / -13 / -11 / -9,
  I2)`) and returns: no increment, no phase step, no mix. Channel 0's oscillator is silent and its
  phases hold.
- `w2::Oscillator::Routine::Silent`. `w2_osc.py` records the routine's samples as `R0 / S0` four
  times (its R1..R3 are not samples). `osc.json`: 241 cases (34 `wave6,*`), 0 failed; control: the
  saw core on `wave6,default` fails at pass 2496.

Open: where wave 6 sounds from, if it sounds. A silent oscillator routine for five catalog types
suggests their source is another module (sample or wavetable playback) that this channel's routine
does not carry; not read.
