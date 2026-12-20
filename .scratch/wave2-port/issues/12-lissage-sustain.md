# 12 Port the amp envelope's sustain smoothing

Type: task
Status: resolved
Blocked by: 11

## Question

Ticket 11 fed the decay record's threshold as an input (the value the core settles on for each
sustain word). How does the core get from the ARM's sustain word to that threshold, pass by
pass, and does the port follow it word for word, also when the sustain moves with the key held?

## Answer

**A one-pole smoother, then a clip: ported, 45 of 45 cases word for word** (2026-12-04, run +
listing). Detail: `docs/research/wave2-firmware.md` 2.2.8.

- Smoothing (`0x125662`, found by `--watch 0xc1b18:1`): a loop over the words
  `DM(0xC1CF0..)` the ARM writes, into `DM(0xC1B12..)`: `y = y * 0.995 + x * 0.005`
  (`0x3F7EB852`, `0x3BA3D70A`), 40-bit register, truncating store. The sustain is element 6:
  `DM(0xC1CF6)` into `DM(0xC1B18)`. `y` is 0 at boot.
- Threshold (`0x1262B1..0x1262FB`): `DM(0xC147A) = clip(DM(0xC1B18) + DM(0xC2A2A), -0.5, 0.5)
  + 0.5`, written when `DM(0xC1998) > 0`. `DM(0xC2A2A)` (a modulation term) was 0 and the flag
  1 at every pass captured.
- A Python model matched `DM(0xC1B18)` and `DM(0xC147A)` at every pass 0..2599 for the five
  sustain words (plain float32 arithmetic misses within 6 passes).
- Order in a pass: smoothing, threshold, then the envelope step.
- Goldens: `w2_env.py` gained three cases that change the sustain at pass 3000 with the key held
  (127 to 0, 0 to 127, 127 to 64); the 42 earlier cases came out identical on recapture.
- Port: `AmpEnvSettings::sustain` is now a CC value; `AmpEnv::step()` smooths and computes the
  threshold before its step. The test runs every case from the boot's first pass.
- Seen failing: one ulp on 0.005, 30 cases; no smoothing, 31 cases; the threshold taken before
  the smoothing of its pass, the three change cases (from pass 3000).

## Not ported

- The modulation term `DM(0xC2A2A)` and the flag `DM(0xC1998)`: who writes them is not read.
- The other elements of the smoothing loop (`DM(0xC1CF0..)` other than the sustain) belong to
  other parameters; not identified.
