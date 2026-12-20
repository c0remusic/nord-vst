# 25 Which slot a rebuild picks

Type: task
Status: resolved
Blocked by: 24

## Question

Ticket 24 saw rebuilds land in slot 0 in two runs and slots 2 and 3 in two others. What picks the
slot?

## Answer

**The panel's focused slot, set by CC 9** (2026-12-09, run + listing). Detail:
`docs/research/wave2-firmware.md` 2.2.22.

- Bisected over ARM runs: of CCs 0..38 at 127, only CC 9 moves a CC 39 rebuild.
- Slot = `value * 4 >> 7`, the generic CC-to-parameter scaling `0xC009D76C` with the parameter's
  maximum 3; checked at 0, 1..4, 31, 32, 63, 64, 95, 96, 127 and 127 then 0.
- `RoutineWords::slotFromCc` (`source/synth/w2_routine.h`); `w2_routine` takes each rebuild's
  slot from the case's last CC 9: 5 of 5 cases (new `cc9` case), 34 rebuilds; two spoils fail.

Not ported: the CC-to-parameter table, and what else the focus drives.
