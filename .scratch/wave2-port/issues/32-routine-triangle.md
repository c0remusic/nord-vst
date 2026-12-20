# 32 Port bank 0 wave 1's routine

Type: task
Status: resolved
Blocked by: 31

## Question

Bank 0 wave 1 is catalog type 1, routine `0x120FB5`. Which words does its panel edit write, what does
the routine play, and does a port hold to oracle goldens captured at its last instruction?

## Answer

Detail: `docs/research/wave2-firmware.md` 2.2.29 (2026-12-09, run + listing).

- The edit (ARM run, wave 1 after a note on, bank unset): against the boot's last values only the
  routine word changes, `DM(0xC1B0A)` = `0x85120FB5`. No key-on flag, unlike wave 0. Waves 34 and 7,
  in the same run, change only the routine word too (`0x86120BF8`, `0x87121105`).
- `0x120FB5..0x121104`: the default routine's frame and mix, with the core `0x124901` called twice
  per oscillator, on the phases and on the phases minus `0x80000000`; the sample is the first
  (stored) minus the second. The core gives `u^2 - c (1 - x)^3` (`u`, `x` as the saw's,
  `c = inc * 4/3`, `inc` the pitch increment float): two parabolas half a cycle apart, a triangle
  with a cubic correction at its corners. The core scales `c` in place and the routine does not
  reload it, so the second call runs on `inc * (4/3)^2`. The gain is the saw's constants, applied
  once at the end as the sine's.
- `w2::Oscillator::Routine::Triangle`. `osc.json`: 104 cases (34 `wave1,*` added), 0 failed; the 70
  earlier cases untouched. Spoils seen failing: the saw core on `wave1,default` (control in the
  test); by a temporary source edit, `c` reloaded for the second call (32 failures), the first
  result not stored (34), no gain (34), `0.5 / inc` not stored (18).

Not done: the routines of waves 34 (`0x120BF8`) and 7 (`0x121105`), and the other types.
