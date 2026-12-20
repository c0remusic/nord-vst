# 71 WheelDirect 0x83 and AmpEnvTarget 0x6C: reads that bypass the getter

Type: research
Status: resolved
Blocked by: 70

## Question

Ticket 69 found `0x83` and `0x6C` never read through the getter `0xC008A874`. Ticket 70 found a
second path: inline reads of the value table, bypassing the getter. Are `0x83` or `0x6C` read that
way?

## Answer

Detail: `docs/research/wave2-firmware.md` 2.2.67 (2026-12-11, listing + run).

- **The table.** The getter's virtual read `0xC0088754` is `[[obj - 0x14]] + id * 0x1C` (two loads,
  then `ldr r0, [r3, r1 * 0x1C]`); its object is `0xC1834364` in the run, so the table is
  `[[0xC1834350]]` (`0xC1836AF0`). The inline reads of ticket 70 use the same `0x1C` stride.
- **Listing.** A scan of every `ldr X, [Y, #-0x44]; ldr X, [X]; (add X, X, #imm)*; ldr Z, [X, #off]`
  (`inline71.py`) finds 23 ids read inline, among them `0x95`..`0x99` (the control: ticket 70's
  sites). Neither `0x83` nor `0x6C` is among them. 16 sites index the table with a register and
  cannot be resolved statically.
- **Run.** A read watch on the 4-byte slots of `0x83`, `0x6C`, `0x96` and three controls (`0x58`,
  `0x8C`, `0x92`), armed once the table pointer is set: arpeggiator on, a note, the wheel up and
  down, then CC 12 carrying `0x83` (1, 2, 4, 0) in one run and `0x6C` (1, 0, 1) in the other,
  700 M instructions. The controls are read (`0x58` 10, `0x8C` 11, `0x92` 13 times, at the
  getter's `0xC0088760` and at `0xC00A239C`); `0x83`, `0x6C` and `0x96` are read 0 times. A first
  run with the table taken one load short read no slot at all, controls included: the watch's
  failing path, seen.

## Not done

- Reads during the boot before the table pointer is set, and copies of the value made elsewhere
  (the morph object of the getter's other path) are not watched.

## Plugin

Nothing to port: `0x83` and `0x6C` are read by nothing in these runs, through the getter or not.
