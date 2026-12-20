# 18 Port the oscillator

Type: task
Status: resolved
Blocked by: 17

## Question

Ticket 17 ported the pitch path up to the oscillator's increment `DM(0xC23A5)`. Can the channel
routine `0x12142D`, which turns that increment into samples, be ported word for word?

## Answer

**Ported, word for word** (2026-12-04, run). Detail: `docs/research/wave2-firmware.md` 2.2.14.

- `tools/wave2/w2_osc.py` captures `osc.json` over the 34 cases of `pitch.json`: the eight
  samples of every pass, read from the trace at the routine's last instruction `0x1214CE`
  (the filter rewrites the stored words in place), and the four phase words.
- `w2::Oscillator` (`source/synth/w2_osc.h`): two lanes of two oscillators; per oscillator four
  phases, a saw with a two-sided parabolic correction at the wrap, a gain that falls to 0 past
  an increment of 0.2304; then the mix and output words of the record, stores keeping a 0's sign.
  The routine skips the key on's pass and starts at pass 17 of the boot words' replay.
- ctest `w2_osc`: 34 of 34 with `AdEnv`, `EnvAmount` and `Pitch` driving it from pass 0; five
  spoils (no wrap correction, no gain, exact division, samples from the old phase, zero sign
  flushed) and three negative controls seen failing. One spoil passes: storing the first mix
  or not gives the same words while oscillator 2 is at 0.

Not ported: the record's other words, the routine's other entry `0x1214CF` (another oscillator
type), the filter `0x124D66` and the routines after it, and the other channels.
