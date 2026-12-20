# v24 — the Nord Stage 4 panels as the reference

Four panel photographs supplied by the user 2026-08-17: **SYNTH SECTION**,
**LAYER EFFECTS**, the red **PROGRAM** panel, and **PIANO SECTION**. The plugin
is to carry those four plus a small panel of its own general controls.

They are pasted into a conversation rather than on disk. What is written here is
what was read off them, so the reading survives the images.

## Why this supersedes v23

v23 composed a panel from the Electro 6's vocabulary: a flat slate sheet, black
caps, red lamps, legends beside the parts. The Stage 4 is a different and much
richer language, and four of its elements are not modelled anywhere in this
project:

- **Grouping rules.** Controls are grouped by a **thin light rule** around them
  with the group's title interrupting its top edge — MOD 1, DELAY, COMP, REVERB,
  AMP SIM/EQ, PIANO SELECT. This is most of what makes a Stage read as organised
  rather than as a field of knobs, and v23 has nothing like it.

  > **Corrected 2026-08-18, and the correction is the point.** This entry said
  > *pale grey sub-panel boxes … light rounded boxes laid on the dark slate*,
  > and v24 drew them that way for a whole version. It was written from memory
  > of the images while they were still only in a conversation. With all four on
  > disk under `content/reference/stage4/` they agree with each other and not
  > with the note: the groups are outlines and the plate shows through. Pale
  > fill on this instrument is a section header tab, a light cap, or a
  > shift-function label chip — never a group.
- **Red marks a control that is global rather than local.** Functions that act
  on the whole instrument sit on red: STORE, PRESET LIBRARY, the program
  display, the PROGRAM 1-8 buttons, SHIFT/EXIT, the FX focus strip.

  > **Corrected 2026-08-18.** This entry read *"the slate panels are islands on
  > red"*, and v25 took it literally: the window was painted red edge to edge
  > with five slate islands on it. That is a large red frame, and the v26 brief
  > forbids red as a structural colour on the panel's own criterion — a real
  > instrument does not frame itself in its accent. What the entry is right
  > about is *function*: red says global. So red survives as a **strip**, never
  > as the field.
- **Faders with LED ladders.** Each section's layers are levelled by tall black
  faders with a green segmented ladder beside each. Faders are the one control
  class in this project still drawn as an outline, with no rendered asset.
- **Arrow-rocker selectors.** A two-column list is chosen with a rocker carrying
  a red triangle — PIANO SELECT's six types, MOD 1's six algorithms, REVERB's
  six rooms. v23 used a button plus a lamp column, which is the Electro's idiom,
  not the Stage's.

## The vocabulary, as read

| element | what the photographs show |
|---|---|
| panel plate | dark slate, matte, fine grain — the colour this project already measured |
| group rule | thin light line round a group, title interrupting its top edge |
| header tab | pale band at a panel's top left, section name in dark caps |
| label chip | small pale or red plate carrying a shift-function name — SENS, PED, MST CLK, TO ROTARY, GLOBAL |
| chassis | Nord red, carrying its own controls and legends in white |
| black cap | the common button, wide and low, in a cut opening |
| grey cap | ON/OFF, LIVE MODE, SHIFT/EXIT — a modifier or a latched state |
| red cap | STORE only, the one that overwrites |
| rocker | four-way and two-way, red triangle marking the current side |
| knob | black, fluted, white pointer, printed 0..10 numerals around it |
| fader | tall black, with a green LED ladder beside it |
| lamp | red mostly, amber for focus, green in the ladders |
| display | large OLED with graphics — envelope curves, level bars, text |
| outline | red-drawn rectangles round the controls a morph can reach |

## The five panels

1. **PIANO** — layer faders and ladders, AUX KB, ACOUSTICS (soft release,
   string resonance, pedal noise), UNISON, KB TOUCH, DYN COMP, PIANO SELECT as
   a six-way rocker, TIMBRE, OCTAVE SHIFT, KB ZONE.
2. **SYNTH** — layer faders, MODE (samples / analog / extern), the envelope
   display with its three knobs, WAVEFORM SELECT, OSCILLATORS, FILTER, AMP,
   LFO, VOICE with glide, VIBRATO, ARPEGGIATOR/GATE, UNISON.
3. **LAYER EFFECTS** — MOD 1, MOD 2, AMP SIM/EQ, DELAY, COMP, REVERB, with a
   red strip on the left carrying FOLLOW FOCUS, ALL FX OFF and the per-section
   focus buttons.
4. **PROGRAM** — red, with MORPH ASSIGN, SPLIT, MST CLK, TRANSP, STORE and
   STORE AS, PRESET LIBRARY, the main display, PROGRAM 1-8, LIVE MODE, LAYER
   SCENE, and the SOLO / UNDO / SECTION EDIT / PASTE column.
5. **Plugin controls** — new, and the only one with no hardware to copy. What a
   plugin has and a keyboard does not: which hosted plugin is loaded where,
   output routing, window size, bypass.

## The window, and the one number that is chosen rather than measured

**Arrangement A**, bands: PROGRAM and PLUGIN across the top, PIANO and SYNTH
side by side beneath them, LAYER EFFECTS full width at the bottom. **866 x 400
mm, 2.17 : 1, a 1732 x 800 px window at 1x**, assets rendered at 2x as they
already are.

The resolution question turned out not to be about resolution. At 2 px/mm the
parts are comfortable — cap 48 px, knob 35, lamp 6.4 — and the **legend is 5.8
px of cap height**, which is nothing. That is not a fault in the drawing: it is
the hardware's own ratio, 2.90 mm of cap height against a 24 mm cap, 12.1 %. A
Nord's legends are legible because the instrument is 60 cm from your eyes, not
because they are large. Reaching 8.7 px needs a 2600 px window, and shrinking
the panel does not rescue it either — the same sum on the switched-engine
arrangement still lands at 6.8 px.

So the silkscreen is sized from a legibility target instead: **10 px of cap
height in the 1x window**, which is 5.0 mm and a factor of 1.72 over hardware.

This is the only place on the panel where measured proportions are knowingly
left, and it is written here so it stays a decision rather than becoming a
mystery. Parts at the millimetre, text sized for a screen — which is what every
hardware-replica plugin does, and better decided than suffered.

## What this reopens

**The SYNTH section was ruled out of this project**, on the grounds that
discoDSP Discovery already covers a Nord Lead emulation. The Stage's SYNTH
section is not that: its **MODE** switch reads *SAMPLES / ANALOG / EXTERN*, and
in SAMPLES it plays the Nord Sample Library — which is exactly the content this
project already decodes and the half of the content requirement that is healthy.

So the panel is in scope under Nord's own name. **Decided 2026-08-18: SAMPLES
only.** The panel keeps everything that shapes a played sample — the envelope
display and its three knobs, FILTER, AMP, LFO, VOICE with its glide, VIBRATO,
the arpeggiator and UNISON — and drops OSCILLATORS, WAVEFORM SELECT, the MODE
selector itself and EXTERN. That keeps faith with the original ruling: what was
ruled out was the virtual-analogue engine, and discoDSP Discovery still covers
it.

**Morph is back on the panel.** MORPH ASSIGN with WHEEL, A.T. and CTRLPED is on
the Stage 4's program panel, and the red outlines round morph-reachable controls
are all over the other three. Ticket 05 struck Morph from the justification
because the *Electro* does not have it; the Stage does, and the instrument is
now a deliberate hybrid of the two. Whether it comes back into scope is a
decision, not an omission — ticket 06 measured it at 53 morphable parameters
across 354 stored fields.

## Getting them on disk

Images pasted into a conversation cannot be written to disk from here, so the
user supplies them: **`content/reference/stage4/`**, inside the ignored
`content/` tree with the rest of the borrowed material, which is what keeps
Nord's own photographs out of this repository's history.

The alternative was offered and declined: the **Nord Stage 4 manual**, whose
panel overview would be straight-on *vector* artwork for the same reason ticket
07 found the Electro 6's was — no resolution ceiling, and the three tools
already built read it directly (`extract_panel.py` for the crop,
`gen_layout.py` for the openings, `extract_legends.py` for the silkscreen).

So the consequence is worth stating rather than discovering later:
**photographs give arrangement and density, and no dimension at all.** Every
size stays what this project measured against the Electro's hardware, and the
Stage 4 images decide only where things sit and what groups with what. That is
the same division the manual artwork already lives under — good on positions,
worthless on form.
