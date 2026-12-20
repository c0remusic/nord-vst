# 62 Bank 0 wave 18

Type: task
Status: resolved
Blocked by: 61

## Question

Bank 0 wave 18 (routine `0x121884`, edit word `0x8C121884`): what does it play, and does a port
hold to goldens?

## Answer

Detail: `docs/research/wave2-firmware.md` 2.2.60 (2026-12-11, listing + run).

- The edit writes the routine word, a ratio table of eight oscillators per lane
  `DM(0xC1D8A..0xC1D99)` (0.9576 .. 1.0443, each oscillator's two lanes on either side of 1), every mix weight at 0.7071 and the
  output gain 0.0884, for channels 0..2.
- Eight saws per lane, a detuned ensemble. The shape word sets the spread
  `s = 0.35 (c' + 2 c'^4)`, `c' = c + 0.06`; saw i runs at `(r_i s + 1 - s)` times the pitch. One
  `0.5 / inc` and one gain, both from the pitch increment; wave 13's rising saw on the stack phases
  (ticket 61); the record's mix without gain; out times the gain.
- The last oscillator's sum is multiplied from the register, not reloaded from its stored word
  (wave 13's routine reloads): a first port storing it was one unit low in the last place.
- `w2::Oscillator::Routine::SawEnsemble`. `osc.json`: 1208 cases (41 `wave18,*`), 0 failed. Spoils,
  by a temporary edit:

| spoil | cases failing |
  |---|---|
  | no 0.06 offset on the shape word | 40 |
  | spread `c' + c'^4`, not `c' + 2 c'^4` | 40 |
  | `0.5 / inc` unstored | 40 |
  | no output gain | 40 |
  | seven saws, not eight | 40 |
  | the record's mix times the gain (0x12176B's) | 40 |
  | last sums stored and reloaded | 41 |
  | direct and cross weights swapped | 1 (`wave18,mix`) |
