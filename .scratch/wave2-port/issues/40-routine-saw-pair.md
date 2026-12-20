# 40 Bank 0 wave 8

Type: task
Status: resolved
Blocked by: 39

## Question

Bank 0 wave 8 holds the routine `0x1214CF` (catalog of ticket 36). What does the edit write, what
does the routine play, and does a port hold to goldens?

## Answer

Detail: `docs/research/wave2-firmware.md` 2.2.38 (2026-12-09, run + listing).

- The edit writes the routine word only, `0x851214CF` (run: `w2_boot.py`, CC 12 = 8 after a note
  on, one word of core 1 against the boot).
- `0x1214CF..0x1215CB`: the saw's frame. Per oscillator, the saw core `0x12474C` twice at half gain
  (`R6 = 0.5`): on the phases (stored), then on the phases plus `off = 2 * FIX(-c BY 30)`, `c` the
  shape word `DM(0xC23BB + l)`; the sample is the sum. At `c = 0` the two saws coincide (the saw);
  at `c = 1` they are half a cycle apart (a saw an octave up); in between, two saws a fraction `c`
  of a half cycle apart. Mix and output gain as the saw's.
- `DM(0xC23BB)` is the shape word of ticket 38 (`w2::Control::shape()`, CC 38): the test compares
  them at every pass, equal in all 38 cases.
- `w2::Oscillator::Routine::SawPair`; the core takes a gain scale and a phase offset. `osc.json`:
  317 cases (34 `wave8,*` and four moving the base), 0 failed. Spoils seen failing: the saw core on
  `wave8,default` and the shape word left at 0 (controls); by a temporary edit, the first saw not
  stored (38 cases), the offset's sign flipped (37), full gain (38), the offset kept in the new
  phase (38), the difference instead of the sum (38).

Not read: the wave's name (the name strings put "Pulse" or "Squeeze" near this index; not settled).
