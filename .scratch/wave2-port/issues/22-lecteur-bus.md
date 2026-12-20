# 22 Port the bus reader

Type: task
Status: resolved
Blocked by: 21

## Question

Ticket 21 found that `0x1278C1` reads the voices' bus `DM(0xC11D4)`. What does it do with it, and
can it be ported word for word?

## Answer

**Ported, word for word** (2026-12-09, run). Detail: `docs/research/wave2-firmware.md` 2.2.18.

- `0x1278B5..0x127909` multiplies four buses of eight words by four gains (`DM(0xC19B8)` for the
  first) into a frame at `DM(DM(0xC0204) + 0x50)`, `DM(0xC0050..)` in every pass the oracle runs.
- The first gain is a boot fade written by `0x125533`: 0 to pass 32, then rising as a square to 1
  at pass 250. Past it the frame is the bus.
- `tools/wave2/w2_out.py` now also captures the frame at the end of every pass from 2496, and the
  gain, into `out.json`. `w2::Output::frame` (`source/synth/w2_out.h`). ctest `w2_out`: 21 of 21,
  bus and frame; one negative control and two spoils seen failing; swapped lanes do not show.

Not ported: the fade routine `0x125533` (it does not show in the goldens: the bus is 0 while it
runs), the other three buses, and what reads the frame.
