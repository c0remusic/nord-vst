# v24 — style guide

The visual treatment behind `v24-ui-spec.md`. Two things this file is strict
about, because the project is: **which numbers are measured and which are not**,
and **what would settle the ones that are not**.

## Palette

| role | value | state |
|---|---|---|
| plate, slate | linear `0.0853 0.1082 0.1425` → `#525c69` | **measured** — `panel_check.py`, as a ratio against a cap beside it |
| chassis, Nord red | `#b01e1a` | chosen by eye off the photographs |
| header tab, light cap, shift chip | `#a8acb0` | chosen by eye |
| group rule | `#969ea6` | chosen by eye |
| silkscreen on slate or chassis | `#eef1f4` | screen-print white, which is not paper-white |
| silkscreen on a header tab | `#1c1e21` | — |
| cap, black | `#16181b` | rendered asset carries the truth |
| cap, red — STORE only | `#b02820` | — |
| cap, light — modifiers | `#c4c7ca` | — |
| lamp, off / on | `#4a2222` / `#ff3b2f` | `led.py` renders both |
| ladder segment, off / on | `#2e3430` / `#5abe3c` | — |
| display glass | `#0a0d10` | — |

**The plate's hex is derived, not typed.** `compose_panel.py` holds the measured
linear triple and converts it, because the repository once held four different
answers for this colour and none of them had been measured. The two greys under
it — red and pale — are the ones still standing on an eye, and `panel_check.py`
is the instrument that would settle both the same way.

The colour of a legend is **not stored**. It follows from what the text sits on:
dark on a header tab, white everywhere else. Storing it is how a legend ends up
white on pale grey after a box moves.

**There are no pale filled sub-panel boxes on this instrument.** `v24` drew them
because the reference note said so, and the note was written from memory of the
photographs rather than from the photographs. With all four on disk they agree:
a control group is a **thin light rule with its title interrupting the top
edge** and the plate showing through. Pale fill means something else — a section
header tab, a light cap, or a shift-function label chip. Caught by sweeping four
images instead of trusting one description.

## Type

| role | cap height | face | weight |
|---|---|---|---|
| legend | 5.00 mm — 10 px at 1x | Arial Narrow | regular |
| group title | 5.00 mm, tracked 0.55 mm | Arial Narrow | bold |
| panel name | 7.50 mm — 15 px at 1x, tracked | Arial Narrow | bold |
| printed scale, 0..10 | 3.40 mm | Arial Narrow | regular |

Sizes are **cap heights**, converted to an em through the face's own measured
ratio (0.718 for Arial). Handing a rasteriser 5.0 mm as a font size produces
3.6 mm of capital.

**The face is condensed, and that is read rather than chosen.** Every legend on
the four photographs is narrow — a Nord fits STRING RES and ARPEGGIATOR/GATE
into a cap's width, which no normal-width face does at a legible size. Arial
Narrow is a stand-in for whatever Clavia uses and buys 18 % of width back on the
same word, which the packer spends on density rather than on air. Group titles
are letterspaced, which the photographs also show. Whatever replaces it changes
every reserved width, which the packer absorbs and `layout_check.py` re-checks
in one command.

## Spacing

Four values, each a whole multiple of the measured 1.5 mm gap between two caps:
`TIGHT` 1.5, `SNUG` 3.0, `NEAR` 6.0, `WIDE` 9.0. A fifth value is a question
about the layout, not about a number.

Corner radii: panel 3.0 mm, pale box 2.5 mm, cap 0.8 mm, rocker 1.5 mm. The cap
radius is measured (`trace_button.py`); the other three are not.

## Per-control treatment

| control | idle | active | asset |
|---|---|---|---|
| knob, valued | black body, white pointer, **0..10 printed in a 300° arc** | pointer follows value | `knob_medium.png`, 99 frames, frame 0 at −150° |
| knob, choosing | the same body with **no printed scale** — MODEL, PROGRAM, the envelope's three | pointer follows value | same strip |
| cap | flush black, sitting 2.4 mm proud in its opening | pressed state is *rendered*, not tinted | `btn_horz_*`, state sprites |
| lamp | dark red lens | red, with bloom | `led_red_{off,on}.png` |
| rocker | portrait black cap, a triangle at each end, the live one red | the red end swaps | **none — unmodelled** |
| fader | black grip on a slot, LED ladder beside it | grip translates | **none — unmodelled and unmeasured** |
| ladder | 11 segments, green | lit below the value | **none — unmodelled** |
| display | OLED glass, graphics drawn live | — | drawn, not a sprite |
| group, reached for while playing | a thin light rule, title interrupting the top edge | — | drawn |
| group, set and left | a pale plate, title inside it | — | drawn |
| chassis strip | red, under a control that is global rather than local | — | drawn |
| header tab | pale band at a panel's top left, name in dark | — | drawn |

## States

| state | treatment |
|---|---|
| idle | as above |
| hover | 1 px warm outline offset 1 px — mockup only, a plugin has no hover on a cap |
| dragging | knob pointer tracks; no separate art |
| latched on | lamp lit; the cap itself does not change colour on a Nord |
| disabled | not designed — no control on this panel is conditionally disabled yet |
| morph-reachable | **not designed.** The Stage draws a red outline round every control a morph can reach, and it is all over three of the four photographs. Whether Morph is in scope is ticket 13. |

## What is unmeasured, and what would settle it

| thing | why it matters | instrument that would settle it |
|---|---|---|
| fader body, slot width, travel | four on the panel; the faceplate cannot be cut without the slot | a measured photograph of a Nord fader, read the way `profile_check.py` reads a cap |
| rocker body and its travel | seven on the panel, and it is the Stage's signature selector | same |
| Nord red, pale grey | two of the three colours on the panel | `panel_check.py`, as a ratio against a cap |
| display bezel | two on the panel | — |
| the face | every reserved width depends on it | identify it from the photographs |

None of these is guessed in the geometry. Where a number is missing the part is
placed and left unmodelled, and `panel.py` refuses to punch a fader slot rather
than punch one at an invented width — a hole at the wrong size is worse than no
hole, and it is invisible in a render either way.
