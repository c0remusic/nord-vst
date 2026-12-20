# 07 A panel parameter reaches the DSP through the ARM

Type: task
Status: resolved
Blocked by: 05

## Question

Ticket 05 played a note but swept only the key: the two MIDI CCs it sent made the ARM write
nothing. Find a route by which a panel parameter edit reaches the voice core as ARM-written words
in the emulation, and sweep one parameter of the amp envelope (sustain, as ticket 05 asked) in the
oracle. Done when the oracle output changes with the swept value and every word replayed was
written by the ARM.

## Answer

**Done: MIDI CCs are the route, and the amp envelope sustain sweeps linearly** (2026-12-04, run).
Detail: `docs/research/wave2-firmware.md`, section 2.2.4.

- All 120 CCs sent one by one after a note on: 90 make the ARM write to a DSP port, 45 to the
  voice core. 73, 74 and 75 (the two ticket 05 tried) are among those that write nothing.
- CC 82 / 83 / 84 / 85, 52 / 53 / 54 / 55 and 42 / 43 / 60 / 48 each write one word, in three
  groups of four read as the three envelopes' attack, decay, sustain, release (inferred). CC 84 writes `DM(0xC1CF6)`
  (message `0x14`) = `v / 127 - 0.5`; the boot leaves it at 127, the default of `kAmpEnvSus`.
- Oracle, ARM words only (boot words, decay CC 83 = 17, sustain CC 84 = v, key word): steady peak
  0.000 / 0.064 / 0.127 / 0.190 / 0.252 for v = 0 / 32 / 64 / 96 / 127, linear in v. That message
  `0x14` is the amp envelope's sustain is inferred (default, effect on level, two neighbour words
  that do not do it).
- Still open: parameters without a CC (wavetable position, sample filter and sample vibrato ids,
  if they have none) need the edit framework or a direct call of the message switch `0xC0009FD0`.
