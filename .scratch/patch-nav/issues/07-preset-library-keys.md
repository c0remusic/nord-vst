# 07: where a sound goes, and the PRESET LIBRARY

Status: done (2026-12-16)
Blocked by: 03, 04, 06

The user, 2026-12-16: loading single patches is still complicated, and nothing says which layer a preset goes to or how
to choose it. This ticket took in the two keys it first described (manual, pp. 13 and 41) and the layers' rows. The
mock-ups were approved the same day ("Oui, code-les", then five layers).

**On the Stage 4:** the layer buttons choose the layer; the third Program View lists every layer (p. 12); PIANO and
SYNTH load a preset on the whole section, Shift + the key on the focused layer alone (SINGLE LAYER, p. 42).

**Built:**

- `Places.h`, the one table of the layers a sound can go to: PIANO A and B, SYNTH A, B and C.
- MENU, program view: the program on one line, its ◄ ► the programs on either side (BANK's key keeps the banks), then a
  row a layer with its square (on, off) and its sound. The one a sound goes to is inverted and has ◄ ►. A click
  chooses a layer, a second lists its sounds: presets when it plays one or is ANALOG, else its raw sounds.
- The layer a sound goes to is the panel's own focus: FX FOCUS gives the section, PIANO FOCUS or SYNTH FOCUS the layer. No new state.
- The keys `menu/PIANO` and `menu/SYNTH` open the section's presets on the MENU display, A B (PIANO) or A B C (SYNTH) in the title
  saying, and choosing, where they go. They always load on one layer (ticket 06). PAGE and BANK step that grid.
- BROWSE: LOAD ON over the groups, and the tabs Piano preset and Synth preset, in banks.
- A raw sample puts its layer in SAMPLES and on (the user's decision; the manual does not say). A piano turns its layer
  on likewise; beside a layer that plays too (the user, 2026-12-16). It goes to the layer chosen at the click, wherever the focus goes while it loads.
- A layer shows the name of the preset it was loaded from (p. 42, PRESET NAME) until another sound or a program. The
  name is not saved.

**Left:**

- `preset.piano` and `preset.synth` stay declared and unused: a project saved with them on opens with no list.
- Cancel (p. 42), the sound from before the list: no room for it beside EXIT, needs a mock-up: ticket 29.
- What a raw sample sets besides (envelope, velocity, filter and LFO off, p. 28): its `sty` section: ticket 28.
