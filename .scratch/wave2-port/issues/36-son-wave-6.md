# 36 Where bank 0 wave 6 sounds from

Type: research
Status: resolved
Blocked by: 35

## Question

Bank 0 wave 6 (type 6) sets the channel's oscillator routine to `0x1249A2`, which writes zeros (ticket
35). Does the voice sound at all, and if so, from where?

## Findings so far

Detail: `docs/research/wave2-firmware.md` 2.2.33 (2026-12-09, run).

- **The whole voice is silent in the replay.** Boot words, `DM(0xC1B0A)` = `0x851249A2` before pass
  0, key on at 2500: the voice core's output frame `DM(0xC0050..0xC0057)` is 0 at every pass read
  (2400..2700). The default plays 0.18 at pass 2600.
- **The ARM sends nothing else.** Every DSP port of EMIFA CS3 watched (`0x62000000..0x6200403F`,
  `0x62008000`, `0x6200C000`), note on, wave 2, then wave 6: only `0x62004018` and `0x6200401C`
  are written, and between the two edits the only word that differs, on all three voice copies
  (`0x6200401C` cores 1 and 2, `0x62004018` core 2), is the routine word.
- The routine word depends only on the type (ticket 28), not on the dual mode; types 6, 11, 12, 36
  and 47 share `0x1249A2`, which is also what the idle voice slots run.
- The ARM image holds an oscillator name list (`0xC01A9A94..`: Sine, Triangle, Square, Pulse 33,
  Pulse 10, Half Sine, Parabolic, ...). Which name is wave 6 is not settled: the one pointer table
  found (`0xC0017BC0`) is not in wave order.

## Wave objects and catalog (2026-12-09)

Detail: `docs/research/wave2-firmware.md` 2.2.34 (snapshot + listing).

- **The wave object says type 6 and nothing else.** `0xC03C7784` holds 61 pointers; each object
  is a one-message list (`1`, a pointer to `0, type << 16, 0, 0x31`): wave 6's carries type 6. No
  name, no other module.
- **The catalog builder hard-codes the silent routine.** `0xC0134404..0xC0134F90` builds the 66
  catalog entries one by one (`[0]` type, `[4]` count 1, `[8]` routine), each routine a literal of
  its own; types 6, 11, 12, 36 and 47 get `0x1249A2`, the routine the idle voice slots run. So
  wave 6 is silent by the firmware's own table, not by a gap in the replay.
- **Names (inferred).** The strings at `0xC01A9A94` run Sine, Triangle, Square, Pulse 33,
  Pulse 10, Half Sine, Parabolic, Pulse, Squeeze, Fold, ESaw, ESquare, ... ("Saw" stored apart at
  `0xC01D9680`): bank 0's order as far as the ported waves show (0 sine, 1 triangle, 2 saw, 3
  square, 4 pulse 1/3, 5 pulse 1/10). Read that way, wave 6 is Half Sine and types 11 / 12 are
  ESaw / ESquare: three names the panel lists whose routine on this voice program is silence.

## Answer

Wave 6 sounds from nowhere on the Wave 2 v1.24 voice program: its type maps to the silent routine in
the ARM's catalog builder, and the edit sends nothing else. `Routine::Silent` (ticket 35) is the
port. Whether the hardware's panel offers these waves, or skips them, is not read.

## Was open

- Whether wave 6 is silent on the hardware too, or needs something the emulation lacks: sample or
  wavetable data loaded outside the watched ports (the sample flash path), a deferred commit past
  the 2 M-instruction window, or a slot / voice assignment the replay does not make.
- The wave objects at `0xC03C7784[wave]` (boot-built): their name and module fields would say what
  wave 6 is.
