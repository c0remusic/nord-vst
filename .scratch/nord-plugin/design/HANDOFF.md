# Panel handoff — 2026-08-19

What the panel is, what draws it, and what an implementer has to know that the
files do not say by themselves. Framework-neutral where it can be: the plugin
here is JUCE, but nothing below depends on that except the two named source
files.

**Nothing in this document is typed twice.** Every number is generated from
`tools/blender/panel_openings.json`, which `tools/compose_panel.py` writes. If a
figure here disagrees with that table, the table is right and this file is
stale — regenerate with the gate below and correct it.

## The approved design

There was no separate approval gate on a mockup: this panel was composed,
measured and corrected in place across v24 to v27, and the user's acceptance
criterion is stated in `CLAUDE.md` — **the plugin must look like real Nord
hardware**. The design reference is the Nord Stage 4, on four panel photographs
in `content/reference/stage4/`.

| | |
|---|---|
| panel | 918 x 442.5 mm, 2.07 : 1 |
| window at 1x | 1836 x 885 px, 2 px/mm |
| openings | 173 — 55 buttons, 84 lamps, 18 knobs, 6 rockers, 4 faders, 4 ladders, 2 displays |
| blocks | 32, in 4 bands |
| silkscreen | 278 pieces |
| coverage | **39.4 % on pixels**, against a Nord section's 42.4 % and Discovery Pro's 60.7 % — measured with one operator on all three |

Bands: **PROGRAM** 900 x 176 · **PIANO** 414 x 146 · **SYNTH** 477 x 146 · **LAYER EFFECTS** 900 x 86. Each is as wide as its own content, so the red body shows
between them the way it does on the instrument.

## The one source, and its four consumers

    tools/compose_panel.py  --mode=base|filled
      -> tools/blender/panel_openings.json     the punch list the sheet is cut from
      -> .scratch/.../v24-layout.png            the mockup every checker compares against
      -> source/plugin/PanelLayout.h            via tools/emit_layout.py
      -> .scratch/.../v25-layout.html           via tools/emit_layout.py, clickable

A position, a size or a colour that exists in only one of those is a bug. The
palette travels with the table for the same reason: the mockup and the plugin
painting the same panel in different greys is the same class of failure as
disagreeing about where a control is.

**Conventions the table already fixes**, and which an implementer must not
re-derive: an opening's `x, y` is its **centre**, because a hole is drilled
about a point; a block's, a legend's and a band's is its **top left**, because
that is what a rectangle is drawn from. Everything is millimetres.

## Coordinates and sizes

They are not reproduced here. `source/plugin/PanelLayout.h` carries every
opening, block, legend and band as `constexpr` arrays — `kOpenings`, `kPlates`,
`kLegends`, `kBands` — and it is generated. Read it there; a copy in this file
would be the fifth consumer and the first one nobody regenerates.

Each opening carries `id`, `kind`, centre, size, `label`, `tint`, `segments`
for a ladder, and `shape` — `"round"`, or `"tri-l"` / `"tri-r"` for the lamps
that sit on a rocker's face.

## The colour system

Measured where it could be, and the file says which is which.

| | |
|---|---|
| plate | linear 0.0853 0.1082 0.1425 — measured outright by `tools/panel_check.py` |
| body red | hue measured (chroma 1.000 0.016 0.029), **level chosen by eye** |
| pale | hue measured (chroma 0.794 0.899 1.000), level chosen by eye |
| silkscreen | `kInkLight` on the metal, `kInkDark` on a pale plate |

**The level of the red and the pale cannot come from these photographs**, and
that is a measurement rather than an omission: taken as a ratio against the
photographed slab they imply albedos of 0.92 to 1.20, which is a paint
returning everything that falls on it. Settling them needs a frame where the
colour and a surface of known albedo share a highlight, or a colour chart.

The full palette is published in `PanelLayout.h` as `Rgb` constants, so a
second painter cannot invent its own.

## Typography

- Face **Arial Narrow** (`ARIALN.TTF`), a Windows stand-in for whatever Clavia
  uses. Every reserved text width depends on it and the packer re-runs when it
  changes — `layout_check` re-checks in one command.
- Legend **4.5 mm cap height**, not an em. That is 1.55x the hardware's own
  2.90 mm — block titles measure 2.79, 3.02 and 3.20 mm on three Stage 4 frames
  — and it is the panel's one deliberate departure from hardware proportions,
  chosen from a 9 px legibility target at 1x.
- **The spacing is measured too**, by `tools/spacing_check.py`, which was the
  last class of number on this panel still typed: cap to cap 1.33 mm, lamp to
  its name 3.38, a block's rule to its content 3.70, block to block 2.00.
- A block title is letterspaced 0.55 mm; a section name is 7.5 mm bold.
- `kCapRatio = 0.715` converts a cap height to the em a font is asked for. The
  division belongs in one place: asking for a font of `LEGEND * scale` pixels
  silkscreened the whole panel at 3.6 mm for a version.

## The asset manifest

Rendered by Blender 5.2 from the scripts in `tools/blender/`, into
`content/skin/rendered/`. One light rig lights all of them —
`button.light_rig()` — which is the whole point of rendering rather than
painting: nothing on the panel can disagree about where the room is.

| asset | px | what uses it |
|---|---|---|
| `panel.png` | 3672 x 1770 | the sheet: body, bands, tabs, rules, punched openings, **silkscreen baked in** |
| `btn_horz_<tint>.png` | 224 x 121 | landscape caps, tints black / light / red |
| `btn_vert_<tint>.png` | 122 x 225 | portrait caps, same three |
| `btn_*_down.png` | same | the pressed state of each |
| `rocker_black.png` | 106 x 210 | the list selector, six lenses unlit on its face |
| `mark_l_on.png`, `mark_r_on.png` | 37 x 38 | one lit lens, overlaid on the opening that is on |
| `led_<hue>_on/off.png` | 48 x 48 | round lamps, red / green / yellow |
| `knob_medium.png` | 96 x 9504 | 99 frames stacked; `@2x` is 192 x 19008 |
| `fader_cap.png` | 132 x 80 | the cap that travels in the slot |

Regenerate with:

```bash
blender --background --factory-startup --python tools/blender/render_assets.py -- content/skin/rendered
```

and the same for `led.py`, `knob.py`, `fader.py`, `rocker.py`, `panel.py`.

**The knob takes a second command, and for a while it took none.** `knob.py`
writes 99 square frames into `content/skin/rendered/frames/`; the painter loads
one column. Nothing in this repository turned the first into the second — the
strip was stacked by hand in one session, so every later run of `knob.py` wrote
frames nobody assembled and the asset on disk could part from the model that
made it without a command noticing. `tools/stack_frames.py` does it now, writing
`@2x` at the frames' own size and halving the column in one operation so every
frame lands on the same pixel grid:

```bash
python tools/stack_frames.py
```

**Three things about these assets that are not obvious:**

- **The sheet bakes its silkscreen**, so it is invalidated by any change to the
  composition and nothing else regenerates it. `tools/sprite_check.py` compares
  a sha256 of the table it was rendered from, written beside it as
  `panel.json`, and fails the run when they part — an aspect ratio alone cannot
  see a change that keeps the panel's size, and one such change slipped past. A stale sheet
  draws the *previous* layout under correctly placed parts, and it has already
  cost one correct change being reverted as a regression.
- **A sprite's frame is bigger than the part in it** — 82 % for a cap, 63 % for
  a lamp — because the camera leaves room for the contact shadow. `PanelSkin`
  measures each sprite's alpha box once at load and `drawFitted` scales the
  destination so the *part* lands on the opening. Blitting the frame draws a
  24 mm cap at 19.7.
- **Only rotation needs a filmstrip.** The knob is 99 frames because its
  highlight must stay anchored to the key light while the part turns. Buttons
  and lamps are state sprites, the fader translates one sprite, the two windows
  draw their content.

## Implementation notes

`source/plugin/PanelPainter.{h,cpp}` is the reference implementation and it
paints twice over:

- **with a skin** — blits the sheet, then each part's sprite through
  `drawFitted`;
- **without one** — draws every part as flat vector shapes.

The fallback is not a nicety. `painter_check.py` compares the *flat* render
against the mockup, so it is the path the gate examines every run — which also
means a defect that only exists in the skinned path is invisible to it. Render
with `--skin` when judging the product.

The two windows draw furniture rather than data: the browser a header, six rows
at a computed pitch, three columns and one selected; the envelope the A / D / R
curve with the sustain implied. Their numbers are published — `kBrowserRows`,
`kBrowserColumns`, `kBrowserHeader`, `kEnvelopePose`, `kEnvelopeSustain` —
because content stated in each painter separately is a disagreement waiting for
someone to edit one copy.

`kParameters` carries the 79 parameters the panel implies, derived from the
opening ids rather than declared: a stepper plus its lamps is a **choice**, a
knob or fader is a **level**, a lone cap is a **toggle**. Ladders and displays
are outputs. Two things are deliberately *not* parameters: an octave pair's two
caps, because automating "the up cap" records a gesture rather than a position,
and the program stepper, because a host interpolating between two sample
libraries is doing something nobody asked for.

## The gate

Run before presenting any change to the panel. It reports a measured table,
never the words "it passes".

```bash
python tools/compose_panel.py && python tools/layout_check.py && python tools/emit_mockup.py && python tools/emit_layout.py
build/nordvst_panel_render_artefacts/Release/nordvst_panel_render.exe .scratch/nord-plugin/design/v24-plugin.png 4.0
build/nordvst_panel_render_artefacts/Release/nordvst_panel_render.exe --skin .scratch/nord-plugin/design/v24-skinned.png 4.0
python tools/painter_check.py && python tools/painter_check.py --table .scratch/nord-plugin/design/v24-skinned.png
python tools/sprite_check.py && python tools/align_check.py && python tools/spacing_check.py && python tools/tone_check.py
```

**Both render paths, and the skinned one was missing until 2026-08-19.** The
gate rendered the fallback and checked it twice, so a defect living only in the
skinned path — a sprite that does not land, a sheet blitted stale — could not be
seen by it. `painter_check` still compares the *flat* render against the mockup,
because the mockup draws too; `--table` runs on the skinned one, because its
question survives a change of painter.

Fourteen instruments now, one per class of claim: `profile_check`, `knob_check`,
`rocker_check`, `fader_check`, `grain_check`, `shadow_check`, `panel_check`,
`spacing_check`, `layout_check`, `align_check`, `painter_check`, `sprite_check`,
`tone_check`, `verify_assets`.

Both modes — `base` and `filled` — must be clean in `layout_check`. The
instruments and what each settles are listed in `CLAUDE.md`; `tools/*_check.py`
is the whole set.

## What is open, measured

Carried here so an implementer does not read the panel as finished.

| | |
|---|---|
| hole | **0**, since the band order was swept on 2026-08-19 |
| coverage | 39.4 % against a hardware section's 42.4 %, both on pixels. PIANO 15.0 %, SYNTH 22.2 %, LAYER EFFECTS 14.0 %, PROGRAM 53.2 % |
| **colour** | every surface `tone_check` reads is within 1 % of the photograph |
| gloss | p95 over median 1.01 / 1.02 / 1.37 against a hardware 1.10 / 1.25 / 1.47 |
| body red at render | 1.75 / 0.30 / 0.33 against the hardware's 3.24 / 0.36 / 0.47 |
| knob pointer | built 0.98 of the radius, measured 0.96 (quartiles 0.96 .. 0.96) |

**The black parts are the biggest measured gap on the panel now**, and they were
being read as two smaller ones — a rocker lens at 3.5x its moulding, and a
moulding at 60 sRGB where a press photograph has 20. It is one defect: every
black part renders about three times too light against its plate, so a lens
cannot be as dark against its moulding as the hardware's is. Specular is the
term that does it, and the two levers that reach it — `spec` and the edge light
— are global, so each step that brings the black down takes the calibrated red
cap with it: 159 / 61 / 56 against a measured 164 / 65 / 53 becomes 88 / 28 / 25
at the bottom of the sweep. At `spec=0` the black still reads 28, so albedo
alone cannot close it either, and roughness — the one lever that is per tint —
lowers the level only by erasing the gloss the hardware has: the photograph's
plateau carries a 95th percentile 1.67x its median where this render carries
1.41, so the roughness wants to go *down* and the level would rise with it.

**Closed 2026-08-19, and it was two faults at once — which is why every single
lever had failed.** `tools/tone_check.py` reads five surfaces out of one frame at
one exposure. It read the body, the red cap and the pale cap at 1.33 to 1.38 of
what this project rendered, the plate at 0.94 and the black cap at 0.32: bright
surfaces uniformly under and the black over, at the same time. That is the
signature of a shadow-crushing contrast curve, and it is equally the signature of
an exposure error plus a specular — the rig's three lamps were 2.1x dark and
`spec` was 0.50, four times the diffuse return of a 2.4 % black.

With the lamps scaled and the specular at 0.02, **every row reads 0.99 to
1.01**, and only one albedo moved: the black, from 0.024 to 0.0036. It was the
single tint on the panel set by an argument — *near-black rather than black,
because a true 0 reflects nothing* — rather than by a reading. The red and the
pale land on their photographed targets with the albedos they already had, and
the plate's re-solve brought its chroma along: 42 67 81 against a photographed
40 66 80, where it had rendered 73 78 85.

**What made the old fit wrong is worth keeping.** The targets came from mixed
frames read with mixed operators: `button.py` aimed at 164 / 65 / 53 for the red
cap, and the only Stage 4 frame carrying one gives 216 / 51 / 33 at the plateau's
core, 218 at three quarters, 216 over the whole part and 212 over the whole box.
No crop of that frame produces the recorded number. One frame, one operator,
every surface.

**What is left is gloss**, measured on both sides: within a cap's own core, p95
over median reads 1.10 red, 1.25 pale and 1.47 black on the hardware against
1.01, 1.02 and 1.37 here. Raising the specular does not buy it — 0.02 to 0.30
moves the pale from 1.02 to 1.06 and washes the red's chroma from 50 / 37 to
75 / 67 — and roughness does nothing at a specular that small. The rig has no
small bright source, so nothing on the panel casts a compact highlight.

**The remaining coverage gap is structural and characterised.** Twelve levers
were swept against it and eleven moved nothing, because they were all typed
numbers rather than measured ones: block padding, two shared row grids, column
height limits, band width up and down, legend size, engine width, sections side
by side, added content, a smaller browser. The twelfth — measuring the spacing
between controls, which no tool had ever done — took coverage 31.0 % to 34.4 %
and the holes from four to two.

**Those three figures are the geometric operator and the hardware's is not.**
28.2, 31.0 and 34.4 were computed from the table — part rectangles plus legend
ink boxes over band area — while 42.4 % was counted off a photograph's pixels.
The geometric one undercounts by about four points, because it cannot see
rendered shading, a plate's edge, a ladder's segments or a cut edge, all of
which are ink to a reader. Counted on pixels with the same operator on both, the
panel is **38.7 %** against the hardware section's 42.4 %: a gap of 3.7 points,
not 8. Quote the geometric figures only against each other.

What is left is that **every level of the hierarchy shares one dimension**:
columns in a band share the band's height, bands in a sheet share the sheet's
width. Each contributes its own slack. A Nord's sections are the same height
because Clavia chose the content to make them so; this composer has only ever
been asked to size the panel to the content.

The red's own channel is not reachable while the plate keeps its measured
albedo — the body would need 1.01 — so it is left stated rather than tuned.
The holes are a property of the block *list*: merges are adjacent-only because
a band's order is the order it reads in, so a last column holding one block is
a content decision, not a packing defect. Giving the packer taller columns was
swept and makes it worse, 15.2 % to 22.2 %.

**Two things this section used to list as open are on the panel already**,
checked against `content/reference/stage4/stage4_piano.webp` on 2026-08-19. The
list selector runs the hardware's way — ELECTRIC, UPRIGHT, GRAND downward, GRAND
against the rocker's lower half — because `c_rocker` reverses its left column,
and the photograph reads the same. The thin light rule round `PIANO SELECT` is
there too: `kRules`, two of them, drawn in all three painters with the title
breaking the top edge, and only the compound select groups carry it.

What the photograph still shows differently is **content, not form**: its right
column reads CLAV / DIGITAL / MISC where this panel reads DIGITAL / CLAV / MISC,
and it spends a cap on INFO where this panel spends one on LIST. Both are this
project's own list to choose, per the rule that a photograph gives form and
`docs/effects-spec.md` gives functions.
