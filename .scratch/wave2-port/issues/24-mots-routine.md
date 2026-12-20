# 24 Who writes the routine words

Type: decision
Status: resolved
Blocked by: 23

## Question

Ticket 23 ported the fade, which watches channel 0's routine words `DM(0xC1B0A)` /
`DM(0xC1B0B)`. What writes them, and can it be ported?

## Answer so far

Detail: `docs/research/wave2-firmware.md` 2.2.20 (2026-12-09, run, from the CC sweep logs).

- The ARM writes them; the voice core never stores there.
- Four records `DM(0xC1B0A)`, `DM(0xC1B46)`, `DM(0xC1B82)`, `DM(0xC1BBE)`, one per fade instance.
- The top byte is a per-lane rebuild count: CC 39 / 40 / 44 / 46 / 47 rebuild the oscillator
  word, CC 58 / 61 / 65 the filter word, each time writing the old word with the top bit clear,
  then the next count with it set. The fade therefore crossfades every rebuild.
- The routine follows the CC value: filter `0x124D66`, `0x125360` or `0x1251D4`.
- Not found: which record a rebuild picks (the first in two runs, the third and fourth in two
  others).

## Decision

The user chose to port the ARM writers (2026-12-09).

## Port

**Ported** (run). Detail: `docs/research/wave2-firmware.md` 2.2.21.

- New oscillator word `0xC0123088` (count `[0xC0420B30]` + 1, routine from the module catalog,
  66 types read from a snapshot after the boot), old word `0xC0118600`; filter words
  `0xC010F490` / `0xC0121048` (count `[0xC041FE38]`, routine `0xC01DEB70[type]`).
- `tools/wave2/w2_routine.py` captures `routine.json` from the booted ARM (four runs, the hand
  CCs and the three sweeps). `w2::RoutineWords` (`source/synth/w2_routine.h`). ctest
  `w2_routine`: 4 of 4, the boot's 20 writes and 29 rebuilds; a negative control and five spoils
  seen failing.

Not seen: an oscillator type change. Not ported: what picks the slot and the types.
