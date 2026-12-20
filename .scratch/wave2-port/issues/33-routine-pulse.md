# 33 Bank 0 waves 2 and 3

Type: task
Status: resolved
Blocked by: 32

## Question

Bank 0 wave 2 is type 2, the boot's saw (ticket 18): does its panel edit play exactly that? Wave 3
is type 3, routine `0x1216B0` (shared with types 4 and 5): which words does its edit write, what
does it play, and does a port hold to goldens?

## Answer

Detail: `docs/research/wave2-firmware.md` 2.2.30 (2026-12-09, run + listing).

- Wave 2's edit writes the boot's routine with another top byte, `0x8512142D` against
  `0x8412142D`, nothing else; `wave2,default` matches the saw golden (the top byte does not play).
- Wave 3's edit writes the routine word `0x861216B0`, `DM(0xC1D46)` = `0x40000000` (boot all ones)
  and the output gain of channels 0..2 (`DM(0xC1DBA/BB)`, `0xC1DEC/ED`, `0xC1E1E/1F`) = 0.175
  (boot 0.25).
- `0x1216B0` is the saw routine's frame around the core `0x1247F6`: per oscillator, minus the saw on
  the phases (stored), plus the saw on the phases minus `w = 2 * DM(0xC1D46)`: a pulse, here
  `w = 0x80000000`, a square. The width word is read through `I1 = DM(0xC122D)`, a pointer the
  voice sets at its first key on (to `0xC1D52`, so `DM(-12, I1)` = `DM(0xC1D46)`); before it
  `I1 = 0`, `w = 0`, and the output is the store's rounding residue only.
- `w2::Oscillator::Routine::Pulse`, `setWidth`. `osc.json`: 139 cases (`wave2,default` and 34
  `wave3,*` added), 0 failed. Spoils seen failing: the saw core on `wave3,default` (control); by a
  temporary source edit, the width before the first key on, the width word ignored, the width not
  doubled, the first sum not stored (34 failures each).

Not done: types 4 and 5 (waves 4, 5: same routine, their words not captured); where the voice sets
`DM(0xC122D)` (the `IF GT` store at `0x120351`, inferred from the goldens, not traced).
