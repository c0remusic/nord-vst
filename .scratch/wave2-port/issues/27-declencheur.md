# 27 What triggers a rebuild

Type: task
Status: resolved
Blocked by: 26

## Question

Tickets 25 and 26 predict a rebuild's slot and types, but which MIDI events rebuild was still read
from the ARM: CC 58 = 64 rebuilt in the sweep at 64 with the enable already 1.

## Answer

Detail: `docs/research/wave2-firmware.md` 2.2.24 (2026-12-09, run).

- Each rebuilding CC (39, 40, 44, 46, 47 oscillator; 58, 61, 65 filter) is scaled
  (`value * (n + 1) >> 7`, `n` 3 1 2 1 1 1 3 5) and stored in the focused slot; a change of the
  stored value rebuilds the lane.
- Values start unset (`-1`) per slot: a slot's first CC of a parameter always rebuilds. Focus
  changes keep them. The filter type reads the slot's own enable and type.
- `RoutineWords::cc` (`source/synth/w2_routine.h`); `w2_routine` predicts every write from the MIDI:
  new cases `first` and `osc`. Spoils: values starting at 1 instead of unset fail three cases, rebuilding on every CC three, the filter type read from slot 0 four, CC 61 with two values one; each wrong oscillator maximum (CC 39 at 3 values, 40 at 3, 44 at 4, 46 at 3, 47 at 1) fails the `osc` case, which crosses every boundary of 2, 3 and 4 values on CC 39 / 40 / 44 / 46 / 47 (9 of 9 cases, 76 rebuilds).

Not ported: the parameter ids behind CC 39 / 40 / 44 / 46 / 47 / 61, and the oscillator type.
