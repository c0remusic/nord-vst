# 10 Why the amp envelope overshoots to 4.0 with decay 0

Type: task
Status: resolved
Blocked by: 09

## Question

In the ticket 09 goldens, decay 0 (CC 83 = 0) makes the attack climb to 4.0 instead of
stopping at 1.0. Firmware behaviour, or an oracle fault? Decide before the envelope code is
ported against those goldens.

## Answer

**Firmware behaviour: a hold built into short envelopes** (2026-12-04, run + listing). Detail:
`docs/research/wave2-firmware.md` 2.2.6.

- The attack's ceiling `DM(0xC178E)` is set at the key on by `0x120300` (store `0x1205D2`) from
  a table in the DSP image at `0xC0B78`: index `clip(attack + decay - 8, -8, 8)` (CC values, plus
  a modulation term not read), entries 4.0 down to 1.2 by 0.2, then 1.0. Above 1 only when
  attack + decay < 15.
- The gain the voice applies, `DM(0xC1794)`, is the level clipped to 1 (`0x12675E`): above 1
  the level is a hold at full gain (decay 0: ~50 passes) before the decay back to the sustain.
- Not an oracle fault: the table, the clip and the integer adds are in the image. Remaining
  assumption: the oracle's SIMD load at `0x1205B8` fills S3 with the decay word as the hardware
  does (both words seen loaded there).
- `tools/wave2/w2_env.py` now also records the applied gain `DM(0xC1794)` per pass; the goldens
  were recaptured, and level, stage and frames came out identical to the first capture.
- For the port: the envelope state is the unclipped level; the ceiling table and its index
  formula belong to the key-on code (`0x120300`), not to the per-pass step.
