# 18: SECTION of FILTER, LFO and the arpeggiator

Status: done
Blocked by: none

Asked by the user on 2026-12-15 ("go pour ceux qui attendent ma décision et les inertes"), from ticket
13's list of the Shift functions with nothing behind them. Manual pages are those of the Nord Stage 4
User Manual v1.6x; lamp numbers are `tools/emit_rack.py`'s.

**On the Stage 4** the panel prints GROUP: FILTER's, Shift + TYPE (p. 32), "applies the current Filter
settings to all Synth Layers and keeps further edits in sync between them"; LFO's, Shift + WAVEFORM
(p. 34), which also synchronizes the LFOs' phase; the arpeggiator's, Shift + MENU (p. 35).

**What the plugin has:** the same sharing for the effects (`synth.fx.group`, `parameterChanged`, `copyFx`),
and the program's three flags (`synth.multiLayerFlt`, `multiLayerLFO`, `multiLayerArp`), not imported.

**What to build:** three toggles `synth.filter.group`, `synth.lfo.group`, `synth.arp.group`, off by default
(the registry's default), on lamps 73, 60 and 44; imported; the sharing of `synth.fx.group` made to serve
the four. The LFOs' common phase is the engine's: one generator read by the grouped layers.

**The firmware run** (2026-12-15, ticket 16's): GROUP put on copies the focused layer's values, Morphs
included, to the two others; later edits of the same parameters reach the three; put off, only the flag
changes. The parameters:
- FILTER: ON, TYPE, FREQ, RES, KBD TRK, DRIVE, and the filter envelope with its AMT and VEL.
- LFO: destination, WAVEFORM, MST CLK, RATE, AMOUNT.
- Arpeggiator: mode, PATTERN, RUN, KB SYNC, RANGE, direction, zigzag, MST CLK, RATE, and the pattern's
  length, accents, durations and pans. KB HOLD is not GROUP's: the Stage has one for the three layers.
- SOUND INIT in ANALOG puts FILTER's and LFO's flags off: add it to `SoundInit.h` here.

**PIANO's effects (lamp 154):** PIANO A and B are one piano through one chain here, so they are always
grouped. The lamp is lit, steady, and a click does nothing. Two chains would mean two pianos: the user's
decision, not taken here.

- [x] An edit under each group reaches the three layers, and only that group's parameters
- [x] A program stored with differing layers under a group plays them as stored (as ticket 21 did for the effects)

**Done** (2026-12-16): as asked. A preset load puts the three off, as the firmware does after every preset
(docs/references.md, "Section presets"). SOUND INIT writes its layer alone under any GROUP: the firmware's run
moved no other layer. Grouped LFOs take layer A's phase as they join, ASSUMED. The lines above on lamp 154 are
out of date: PIANO has two chains since, and `piano.fx.group`. Not tried by hand in a host.
The effects' GROUP and GLOBAL copied values and not Morphs; they share both since, as the firmware's
(run on 2026-12-16, docs/effects-spec.md).
