# 16: ALL FX OFF and SOUND INIT

Status: done (2026-12-16), to check by hand in the Standalone
Blocked by: none

Asked by the user on 2026-12-15 ("go pour ceux qui attendent ma décision et les inertes"), from ticket
13's list of the Shift functions with nothing behind them. Manual pages are those of the Nord Stage 4
User Manual v1.6x; lamp numbers are `tools/emit_rack.py`'s.

**What they do on the Stage 4:**
- ALL FX OFF: named by the manual only among what UNDO takes back (p. 42). LAYER EFFECTS ON, beside it,
  "All effects can be turned On or Off at once" (p. 48), is another key, and stays inert here.
- SOUND INIT, Shift + WAVEFORM (p. 37): "initializing all synthesizer parameters except for the Synth
  Mode and selected waveform/sample". The default of every parameter is in the firmware's registry
  (nd-matrix-1 `arm-edit-params.csv`, VERIFIED there), and already in `source/ns4/layout.h` (`Field::def`).

**What the plugin has:** every parameter; nothing new in the engine.

**What to build:** lamp 153 (ALL FX OFF) and lamp 46 (SOUND INIT), a click on the lamp or its words.
- Which parameters each writes follows the firmware run below.
- No UNDO on this panel: the edits are host gestures, which the host's own undo takes back where it has one.

**The firmware run** (2026-12-15: OS v1.66's own ARM image in nd-matrix-1's emulator, its keys pressed
through the matrix, every edit parameter compared before and after from a state away from the defaults):
- SOUND INIT writes the focused layer alone: the sound block (registry domain 0x12) to its defaults but for
  the wave, its Morphs to none, OSC UNISON and the layer's PAN to 0. It leaves MODE, the sample, LEVEL and
  its Morphs, the effects, VOICE, PRIO, GLIDE, VIBRATO's mode and delay, the arpeggiator and its Morphs,
  OCTAVE, KB ZONE, KB HOLD.
- With an FM wave (banks 1 and 2) in ANALOG: amp RELEASE 5, FILTER off, oscillator envelope RELEASE 30 and
  AMT 20, in place of the defaults.
- In ANALOG it also puts FILTER's and LFO's GROUP off, not the arpeggiator's (ticket 18); in SAMPLES none.
- ALL FX OFF writes the six units' ON to 0 in the layer FX FOCUS lights; in the three SYNTH layers with
  GROUP on; in every layer for a GLOBAL unit. Knobs, Morphs and flags stay. A second press changes nothing.
- CLEAR MORPH (ticket 17) clears one source in every layer, levels and arpeggiator included: as built.
Not run: layer C, scene II.

ASSUMED: the parameters only this plugin has (the W2 oscillator's, the SAMPLES filter's) go to their own
defaults under SOUND INIT.

- [x] `rack_gesture`, `editor_steps`: what each writes, and what it leaves
- [x] Known-bad inputs seen failing
- [ ] By hand in the Standalone
