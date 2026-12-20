# 21 Port the output block

Type: task
Status: resolved
Blocked by: 20

## Question

Ticket 19 found that `0x126ED6` reads the filter's samples next. What does it do with them, and
can it be ported word for word?

## Answer

**Ported, word for word** (2026-12-05, run). Detail: `docs/research/wave2-firmware.md` 2.2.17.

- It is channel 0's output block (`0x126EBB..0x126F51`), one of sixteen that add their channel to
  a bus `DM(0xC11D4..0xC11DB)` zeroed earlier in the pass and read by `0x1278C1`: the filter's
  samples times the amp level (and 0.5), through a shaper table (in the default program -1, 0,
  1: a quantization to 2^-31), times a gate (and 2), added to the bus.
- `tools/wave2/w2_out.py` captures `out.json`: ticket 19's 19 cases and two amp envelope cases;
  the bus at the end of every pass from 2496, and the shaper table.
- `w2::Output` (`source/synth/w2_out.h`). ctest `w2_out`: 21 of 21 with the whole channel 0
  ported from pass 0; five spoils and two negative controls seen failing.

Not ported: the other channels' blocks, other programs' shaper tables, the words behind the 0.5
and the 2, the gate's velocity, and what reads the bus.
