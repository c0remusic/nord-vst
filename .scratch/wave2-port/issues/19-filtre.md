# 19 Port the filter

Type: task
Status: resolved
Blocked by: 18

## Question

Ticket 18 found that the routine `0x124D66` rewrites the oscillator's samples in place on the same
pass. Can it be ported word for word?

## Answer

**Ported, word for word** (2026-12-04, run). Detail: `docs/research/wave2-firmware.md` 2.2.15.

- `tools/wave2/w2_filter.py` captures `filter.json`: 18 cases (five of the pitch cases, CC 60's
  word at five values, three cutoff base words, low cutoff with resonance or the second
  envelope, two changes with the key held); the eight samples per pass from 2496, the filter's
  four input words per pass from 0, and its two tables.
- `w2::Filter` (`source/synth/w2_filter.h`): per lane two cascaded state-variable stages with
  averaged input and output, clipped band state; coefficients from a gain table, a damping
  table and `1 / sqrt(1 + c k + c^2)` by `RSQRTS` (seed table read from the oracle's build) and
  two Newton steps. The key on's pass zeroes the states.
- ctest `w2_filter`: 18 of 18 with the envelope, pitch and oscillator ports driving it from pass
  0; seven spoils and three negative controls seen failing. Two spoils pass: the clip is never
  reached in these cases, and the sign of a register value flushed to 0 does not show.
- Corrected in 2.2.14: in the default program both lanes play lane 0's oscillator 1 (lane 1 is not
  silent).

Not ported: the producers of the four words (the pitch block's PEy half for the cutoff, the
control block `0x125E28` for the table position), the routine's other entry `0x124EB2`, the
routines after it (`0x126ED6` reads the samples next), and the other channels.
