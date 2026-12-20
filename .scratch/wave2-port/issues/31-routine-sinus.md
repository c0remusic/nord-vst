# 31 Port bank 0 wave 0's routine

Type: task
Status: resolved
Blocked by: 30

## Question

Ticket 30 found that a bank 0 wave 0 edit swaps the channel routine for `0x120B1D` and sets four
key-on flags, and that the routine is the default's frame around another core, `0x12495B`. Port it
into `w2::Oscillator`, held to oracle goldens captured at its last instruction, and say which flag
does what.

## Answer

Detail: `docs/research/wave2-firmware.md` 2.2.28 (2026-12-09, run + listing).

- `w2::Oscillator::Routine::Sine`: phases as the saw; the core reads `p - 0xC0000000` (a quarter
  cycle), `x = |p / 2^30| - 1`, then Horner in `x^2` on the image's constants
  `DM(0xC2270..0xC2277)`: `sin(pi x / 2)`. The gain comes from the pitch increment,
  `(clip(0.6912 - inc, +-0.2304) + 0.2304) * 2.1701`, and multiplies the output gain once at the
  end.
- The key-on flags: `DM(0xC20AA + l)` = 1 zeroes oscillator 1's phase of lane `l` at the key on
  (`setKeyReset`, `noteOn`). Run one flag at a time, on the saw: it is the flag, not the routine.
  `DM(0xC20BA/0xC20BB)` change nothing on channel 0.
- `osc.json`: 70 cases (34 saw, 34 `wave0,*` with the whole edit, `reset,lane0/1`), 0 failed; the
  34 earlier cases are unchanged, same boot words. Spoils seen failing: saw core on a sine case,
  reset ignored (controls in the test); no gain, no quarter offset, `c18` dropped (34 failures
  each, by a temporary source edit).

Not done: lane 1's gain is read from `DM(0xC23A6)`, assumed equal to lane 0's `DM(0xC23A5)` (both
lanes play the same in every case, so the goldens cannot tell). What `DM(0xC20BA/BB)` do. The
other types (`0x120BF8`, bank 1 `0x123B22`, banks 3 / 4 `0x1243A9`, bank 0 wave 5 `0x1216B0`).
