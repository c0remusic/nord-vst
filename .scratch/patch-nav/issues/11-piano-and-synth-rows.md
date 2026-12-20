# 11: MENU screen: a PIANO row and a SYNTH row, browsed on the screen

Status: done, Standalone check pending (2026-12-14)
Blocked by: 04

Decided with the user on 2026-12-14 (one grilling round, answers "Q1 A mais directement affiché et
browsable depuis l'écran sans ouvrir de fenêtre, ok pour le reste"). Changes spec decisions 7 and 9.

**What to build:** the MENU screen shows, under the program header, two permanent rows:

    PIANO A · White Grand        ◄ ►
    SYNTH B · Strings Analog     ◄ ►

- each row names the raw sound of the focused layer of its section (FOCUS): the `.npno` for PIANO,
  the `.nsmp` for SYNTH in SAMPLES mode; a SYNTH layer in ANALOG mode shows `ANALOG` and its arrows
  do nothing (synth presets wait on ticket 06);
- ◄ ► on a row load the previous and next sound onto that layer, off the message thread
  (`open()`), leaving the program and the other section as they are;
- a click on a row's name browses that section **on the screen, with no window**: the list rows,
  ▲ ▼ and a click on a row walk and load that section's sounds; a click on the program header goes
  back to the programs. The row being browsed is marked;
- the program list goes from 5 rows to 3 (the loaded program in the middle), text at its present
  size;
- the PRESET toggles (`preset.piano`, `preset.synth`) no longer switch the list to raw sounds: the
  rows replace that path. The keys keep their PRESET LIBRARY role for ticket 07 (section presets).
  If the toggle parameters end up unused, they go with an old-state test (a project saved with one
  on opens cleanly).

**Assumed, to check with the user if wrong:** "browsable on the screen" read as the list area
switching to the section's sounds, rather than a list of its own per row.

- [x] `editor_steps`: each row's ◄ ► glyph inside its hit box, no hit box over another part; a press
      loads the next sound onto the focused layer only (every other parameter and the program file
      unchanged), seen failing first with the wrong layer
- [x] A click on PIANO then a list row loads that piano; a click on the header goes back to programs
- [ ] Standalone hand check: change the piano without touching the synth, and the reverse

Done 2026-12-14:
- the plugin has one piano, not one per PIANO layer, so the row reads `PIANO · White Grand`; the
  SYNTH row names SYNTH FOCUS's layer, `SYNTH B · …`;
- `editor_steps` at 1600 px: row ◄ ► hit boxes 17×17 px, glyphs 9×9 to 10×10 px inside them, clear
  of the names, the title, the list rows and ▲ ▼. With SYNTH FOCUS on B and every layer in SAMPLES:
  PIANO ► loads the next piano; SYNTH ► the next sample on B, A and C untouched, the piano and the
  program file untouched (what is checked: those names, not every parameter). PIANO's name, then
  the list's first row, loads that piano with the program untouched; the title, then ▼, moves the
  program again. Known-bad, seen failing: openLater loading samples into layer A (two FAILs);
- the MENU's repaint key (c416ad5) carries both rows' text: without it `editor_repaint` fails on
  `synth.focus` (35 pixels drawn outside the repainted region), seen;
- the PRESET toggles are left as parameters (their lamps still light) and walk nothing; their
  removal belongs to ticket 07. `open_later` now picks the samples by a click on the SYNTH row;
- the list walks the programs while the focused SYNTH layer is ANALOG (its row has no ◄ ►,
  checked); a click on its name is kept, and the list walks the samples once the layer is SAMPLES;
- the rack's PIANO step (drag) now goes through the same `step()` as the row's ◄ ► (`cyclePiano`
  removed): with no piano loaded both start at the first or the last.
