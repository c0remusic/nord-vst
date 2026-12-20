# 13: The panel's Shift functions, clicked

Status: done (2026-12-15), the Standalone check by the user pending
Blocked by: 12

Asked by the user on 2026-12-15 ("toutes les fonctions shift (blanches) sont mappées pour être
cliquables ?"; then "Oui, branche-les", for those whose function the plugin already has).

**What was built:**
- A lamp a click acts on answers on its words too, not only on its 32 x 32 px square (14 px at the
  default window): 34 ink boxes measured on `background.jpg`, in `tools/emit_rack.py` LABELS.
- PAN: shows a PAN page, the focused SYNTH layer's on the left dial (one toggle more,
  `synth.panning.menu`).
- AMP's VELOCITY: a click steps off, 1, 2, 3.
- PATTERN: on (the first preset, its page shown to choose another) or OFF.
- SECTION under SYNTH's FX FOCUS: the effects' GROUP mode.
- LIST, the four: PIANO's, the two under CAT and SAMPLE, PROGRAM's. Each opens its list on the MENU
  display, or closes it.

- The lamps over the display's caps (ENVELOPE, TYPE, PITCH/SMP, MENU, WAVEFORM) take a click as their
  cap does, on the lamp alone.

**The plugin's own choices:** which dial PAN takes and its L64..C..R63; both VELOCITY lamps lit at 3;
PATTERN put back on the first preset rather than the last one used (the plugin keeps OFF and the
preset in one parameter); both synth LISTs open the one list of all samples, and neither does
anything on an ANALOG layer (no list of waveforms yet).

**Still inert, no function behind them:** INFO, EXCLUDE, KB SYNC, SOUND INIT, SECTION (arpeggiator,
LFO, FILTER, PIANO's effects), MST CLK x 4, CLEAR MORPH, SET KEY, STORE AS, SECTION PRESET, ALL FX
OFF, PED.

- [x] `rack_gesture`: each function, and the 34 lamps on their words, each its own
- [x] `editor_steps`: LIST opens the pianos', the programs' in its place, and closes
- [x] `oled_screen`: the PAN page
- [ ] Looked at in the Standalone by the user
