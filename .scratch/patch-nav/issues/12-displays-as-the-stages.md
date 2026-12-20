# 12: The two displays as the Stage 4's: 128 x 64 dots

Status: done (2026-12-16), to check by hand in the Standalone
Blocked by: 04, 05, 11

Asked by the user on 2026-12-14 ("comment tu améliorerais le design de l'écran ?"): the whole
screen used, a typeface nearer the Nord's, a picture of the attack, decay and release, the manual's
menus. Mock-ups of every page approved on 2026-12-15 ("Oui, code-les").

**What was built:**
- `source/plugin/Oled.h`, `OledFont.h`: a 128 x 64 display, two pixel fonts of our own (5 x 7 and
  7 x 10, traced from the user's photograph where it shows the letter, drawn in its manner
  elsewhere), inverted titles, soft keys, option columns, knobs.
- `SynthScreen.h`: OSC WAVEFORM with the wave's picture, SAMPLE LIBRARY, FILTER with a curve per
  type, the three envelopes with their curve, PITCH, the LFO's WAVEFORM, VIBRATO, ARPEGGIATOR and
  its PATTERN, the Wave 2 pages.
- `MenuScreen.h`: the program view (address, name, source, PIANO and SYNTH rows), the list view
  (4 rows) and a message over both. It replaces spec decision 7's layout as ticket 11 left it.
- The arpeggiator's and VIBRATO's MENU keys open their pages, and the LFO's WAVEFORM key shows its
  wave as it steps (four toggles more, `synth.arp.menu`, `synth.arp.menu2`, `synth.vib.menu`,
  `synth.lfo.menu`, made as the Wave 2 pages' are).
- WAVEFORM SELECT on a SAMPLES layer shows SAMPLE LIBRARY: CAT and SAMPLE step the layer's sample
  in the order of Nord's categories. The left dial does nothing there.

**The plugin's own choices**, where the Stage 4 does otherwise or the manual is silent:
- PITCH, the LFO's WAVEFORM, the PATTERN strip and the Wave 2 pages have no drawing in the manual;
- the arpeggiator's pages turn with its MENU key, not with the left dial, and are 2 of the Stage's 5;
- the filter's curve is fixed per type: FREQ and RES do not move it;
- a loaded program's note (what the import left out) is behind a NOTE key in the count's place; only
  a refused file, a stopped audio output and the octave keys put a message up by themselves;
- the Standalone's status lines (device, key held, octave) are gone from the display, and so is the
  loaded sample's zone count.

- [x] `oled_screen`: every page with each of its settings at every option, and the 518 waves, with
  nothing past the edges and no text over another's ink; each step of a dial moves the picture
- [x] `editor_steps`: LIST and EXIT, the arrows of both views, SAMPLE and CAT
- [x] Known-bad, each seen failing: SAMPLE stepping out of its category, EXIT leaving the list open
  (`editor_steps`); the dials dragging the hidden oscillator, the LFO's WAVEFORM showing no page
  (`rack_gesture`); a name drawn without its cut (`oled_screen`). `rack_gesture` also caught
  VIBRATO's MENU doing nothing: named `synth.vibrato.menu`, its cap read as a layer's parameter.
- [ ] Looked at in the Standalone by the user
- [x] KEYBOARD SPLIT: mock-up first, then the page: ticket 22 (`MenuPages.h` splitScreen)
- [x] The browser window in the same font (the recommendations accepted on 2026-12-14): ticket 15
- Later, new functions: PATTERN EDIT. STORE PROGRAM TO came with ticket 24, the presets' list with 06 and 07.
