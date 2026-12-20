# 63 Bank 0 wave 40

Type: task
Status: resolved
Blocked by: 62

## Question

Bank 0 wave 40 (routine `0x1219B4`, edit word `0xA21219B4`): what does it play, and does a port
hold to goldens?

## Answer

Detail: `docs/research/wave2-firmware.md` 2.2.61 (2026-12-11, listing + run).

- The edit writes the routine word and wave 18's ratio table, mix weights (0.7071) and output gain
  (ticket 62).
- Seven soft squares per lane, a detuned ensemble. Wave 18's routine (`0x121884`) up to the
  oscillator loop: the same spread from the shape word, the same eight increments (the eighth
  computed and unused), one `0.5 / inc` and one gain from the pitch increment. The loop runs seven
  times; each sample is `0x122515`'s soft pulse at 0.5 on the rising phase (not wave 13's saw),
  `0.5 / inc` as the edge width. Mix and output as wave 18, the last sums from the register.
- `w2::Oscillator::Routine::SquareEnsemble`. `osc.json`: 1249 cases (41 `wave40,*`), 0 failed at
  the first run. Spoils, by a temporary edit:

| spoil | cases failing |
  |---|---|
  | eight squares, not seven | 41 |
  | pulse at 0.25, not 0.5 | 41 |
  | no edge softening (width 1 in place of `0.5 / inc`) | 41 |
  | wave 18's rising saw in place of the soft square | 41 |
  | the CLIP dropping a NaN (the port's `softPulse`) | 0: before the first key on the output is all ones either way, so the port keeps `softPulse` |
