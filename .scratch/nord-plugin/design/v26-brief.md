# v26 — brief: recompose the surface as an instrument, not a skinned UI

Given by the user 2026-08-18, at the end of the v25 session. Recorded verbatim
in substance because it is a **design brief, not a correction**: it does not ask
for the v25 panel to be adjusted, it asks for its architecture to be replaced.

> ⚠️ **Written by ChatGPT, from the v25 image, without access to this
> repository.** The user said so, so it is audited below rather than obeyed.
> Its *design* instructions are sound and mostly independent of any particular
> instrument. Its *factual* claims about this instrument come from the Nord
> Stage, which is not the same machine as the one `docs/effects-spec.md`
> specifies — and two of them contradict evidence already on disk. Audited
> section at the end; take it before the queue.

## The ask

> Transform the interface from *"software imitating hardware"* into *"a real
> high-end hardware instrument whose front panel was photographed flat"*.
> The image must be credible as the front of a physically manufacturable product.

**Explicitly not a restyle.** Not new colours, not shadows, not rounder panels,
not different knobs, not a metal texture. The layout is what changes.

> The three current zones must stop reading as three big independent rectangles.
> The surface becomes a continuous industrial composition built from horizontal
> bands, thin separators and very dense control groups.

## What it fixes on the v25 panel

Every one of these is a v25 property, so the brief is coherent with what is on
disk rather than a description of some other panel:

| v25 | the brief |
|---|---|
| Nord red is the background of the whole window | **no large red frame; red is never structural** — accents and lit LEDs only |
| section names sit in pale grey header tabs | **no grey badges holding titles** — silkscreen printed directly on the sheet |
| groups are pale plates or ruled boxes | **no modern UI cards, no big padding** — thin separators, controls close together |
| one knob size (plus an unused large) | **three sizes**, one mechanical family, and a **markedly bigger MASTER LEVEL** |
| 2.84 : 1 | **3.5 : 1 to 4 : 1** |
| every module carries the same visual weight | **a hierarchy**: MASTER → PROGRAM/display → sound engine → effects → small parameters |
| empty plate in PIANO, PLUGIN, PROGRAM | **every free area takes a control, becomes a separator, or becomes silkscreen** |

## The architecture asked for

**Band 1 — PROGRAM / GLOBAL**, one continuous horizontal band, dense.
Left: PROGRAM — display, navigation, program +/−, STORE.
Centre: LAYER — A / B / A+B, A LEVEL, B LEVEL, optionally MORPH ASSIGN.
Right: MASTER — the oversized MASTER LEVEL knob.

**Band 2 — SOUND ENGINE**, the largest surface, two families without becoming
two enormous cards.
PIANO (left): type selection, model, dynamics, resonance, pedal noise, key
touch, octave, A/B level — grouped into small compact blocks.
SAMPLE / SYNTH (right, visually richer and denser): sample selection, sample
parameters, attack, decay, release, filter, voice, modulation / envelope.

**Band 3 — EFFECTS**, one long horizontal band, six modules sharing exactly one
industrial vocabulary: MOD 1, MOD 2, AMP, DELAY, EQUALIZER, REVERB. Each carries
a selectable type list with LEDs, one main knob, an ON/OFF, and silkscreen. The
EQ has four aligned knobs — **BASS, LOW MID, HIGH MID, TREBLE**.

## Material, colour, parts

Painted sheet metal, slate grey with a blue cast, matte, very fine grain, subtle
depth, components physically seated in the sheet. Palette limited to: slate for
the face, matte black for caps and knobs, off-white for silkscreen, red only for
accents and lit LEDs. One red cap, ideally STORE.

Caps low and wide, matte rubber, small radius, slightly recessed into their
openings with a small level difference. A few light grey caps for active states.
Knobs black and fluted with a knurled crown, white pointer, white graduation, a
seating shadow, matte centre. LEDs small, round, red, perfectly aligned, evenly
spaced, next to their option, halo very discreet. The display a genuinely
recessed dark rectangle rather than a black rectangle drawn in a UI.

Typography does most of the work: **small, narrow, bold capitals**, industrial
and technical. Section titles slightly larger, parameter labels much smaller.
Titles look printed on the metal.

Strictly frontal — an orthographic product elevation, no perspective, no angle,
no ambient photography. No keyboard, no organ, no drawbars, no connectors, no
logo, no brand, real or invented.

## What it collides with, and who has to rule

The brief is not free of consequences for decisions already recorded. These are
the collisions, not objections:

### Ruled 2026-08-18 — the brief is editable, so these two are settled in it

> **And the first was reversed later the same day.** The user prefers the
> instrument's own arrangement — a red body carrying grey sections — so red is
> the field again and the brief loses this one. What survived is the rest of the
> pass: no pale header tab, titles printed on the metal, MASTER at the top of
> the hierarchy.

- **Red stops being the field and stays a chassis accent.** The reference note
  read *"the red chassis carries controls, and the slate panels are islands laid
  on it"*, and v25 painted the whole window red under five slate islands. That
  is the large red frame the brief forbids, and the brief wins on the panel's
  own criterion. What survives is the half of the note that is about function:
  **a red strip is where a control that is global rather than local lives** —
  the FX focus strip is one, the STORE cap is the one red cap. A strip is an
  accent; a field is structure. `v24-stage4-reference.md` is corrected rather
  than left to contradict this.

- **The distinction moves from fill to enclosure, and the hardware already says
  so.** The plate carried *set and leave* against *reach for while playing*, and
  the brief removes plates. It does not remove the distinction, because the
  PIANO photograph draws it a second way: PIANO SELECT is inside a thin rule and
  ACOUSTICS, TIMBRE, KB TOUCH and UNISON have **no enclosure at all** — a title
  and their controls, on bare metal. So:

  > **A thin rule encloses a block you reach for while playing. A block you set
  > and leave has no enclosure — only its title and a hairline separating it
  > from its neighbour.**

  Same information, one less ink, and it is what the instrument does.
- **MASTER LEVEL and LAYER A / B / A+B do not exist in the punch list.** They
  are new controls, so they are new parameters, and `docs/effects-spec.md` and
  the map say nothing about them. `KNOB_LARGE` = 24.4 mm is already measured and
  has never been rendered at size.
- **The EQ's bands change.** v25 has BASS, FREQ, GAIN, TREBLE, taken from
  `docs/effects-spec.md` — three bands with a sweepable mid. The brief asks for
  BASS, LOW MID, HIGH MID, TREBLE, which is four fixed bands. **These are
  different instruments.** The spec is this project's own decision; the brief is
  the user's. One of the two has to move, and it is not a layout question.
- **3.5 : 1 to 4 : 1 against 2.84 : 1.** The panel is measured from its content,
  so its ratio is an output. Reaching 4 : 1 means changing what is on it or how
  it is banded, not typing a number — and the map still records 866 x 400 as the
  agreed size, which v25 already outgrew.

## Where this starts

Not with a render. The composer is the panel — `tools/compose_panel.py` — and
every item above is a change to it:

1. Kill the red field and the header tabs; the sheet is slate edge to edge and
   section names are silkscreen on it.
2. Plates become **no enclosure**; ruled boxes stay ruled. The distinction is
   carried by whether a block is enclosed at all.
3. Add the three knob sizes as a family, and MASTER LEVEL at `KNOB_LARGE`.
4. Rebuild band 1 as PROGRAM | LAYER | MASTER.
5. Settle the EQ question — it is a scope decision, not a drawing.
6. Re-band until the ratio lands in 3.5–4 : 1 **by content**, and put the new
   size in the map.

`tools/layout_check.py` keeps working through all of it: its five classes are
about ink and slots, not about which vocabulary draws them.


## Audit — what the brief knows, and what it assumed

It was written from a picture. That makes it strong on composition and unable to
check a single fact about this project, so each claim is sorted here rather than
taken on trust.

### Right, and it caught a real error

- **Red must stop being the field.** v25 painted the whole window red with five
  slate islands on it. The photographs do show red — but as the **chassis edge
  around and between** slate panels, a few millimetres of it, not half the
  visible area. The brief is right in proportion, and this is the one place it
  found something the repository had wrong.
- **Titles look printed on the metal, not carried in chips.** At panel scale the
  pale header tab reads as a UI badge. See the caveat below: the hardware does
  have a pale header band, so this is a scale judgement, not a correction.
- **Density, one mechanical family of knobs, a hierarchy with MASTER at the
  top.** All defensible, none contradicted by anything here.

### Contradicts evidence on disk

- **"Éviter les badges gris contenant des titres."** The Stage 4 photographs
  show precisely that: a pale band across the top left of each section carrying
  `PIANO SECTION` and `LAYER EFFECTS` in dark caps. The brief could not know
  that. **Kept as a design instruction and not as a fact** — at 2 px/mm the tab
  reads as a chip — but the reference note stays right and the brief is wrong
  about the hardware.
- **The four-band EQ — BASS, LOW MID, HIGH MID, TREBLE.** That is the *Stage's*
  EQ. `docs/effects-spec.md` specifies this project's: **three bands with a
  sweepable mid**, panel reading `BASS / FREQ / GAIN / TREBLE`, and it says so
  from the Electro manual. The brief inferred four fixed bands from a picture of
  four knobs. **The spec stands**; the knob count is a coincidence.

### Named from the Stage, where this project uses its own names

`MOD 1 / MOD 2 / AMP` against this project's `EFFECT 1 / EFFECT 2 / SPKR / COMP`
— the same blocks under Stage naming. Harmless, and the spec's names are kept.

### Unverifiable, adopted because they cost nothing to try

Three knob sizes; caps recessed with a small level difference; LED halo very
discreet; the display genuinely recessed. None is measured here and each is a
plausible reading of the photographs. `KNOB_LARGE` = 24.4 mm is already measured
for `master.level` and has never been rendered at size, so **MASTER LEVEL is
grounded in this repository** rather than invented by the brief.

### The one that needs a ruling and is not a drawing

**`LAYER A / B / A+B`.** This project's topology is two layers *per section*,
each with its own fader, ladder and ON — that is `docs/effects-spec.md`'s "one
full chain per layer", which exists so a Rhodes and a Mellotron can both sound.
A global A / B / A+B selector is the Stage's front-panel idiom for the same
thing. Whether it replaces the per-section ONs, sits above them, or is dropped
is a **scope decision**.
