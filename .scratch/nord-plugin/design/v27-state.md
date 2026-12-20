# The panel, where it stands — 2026-08-18

**One file.** `v24-next.md` and `v25-next.md` are deleted rather than left to
disagree with this; git has them. Everything a fresh session needs to pick the
panel up is here, and the specs beside it (`v25-ui-spec.md`,
`v25-style-guide.md`) are **stale in their numbers and in one rule** — see the
correction section before trusting them.

```bash
python tools/compose_panel.py && python tools/layout_check.py && python tools/emit_mockup.py && python tools/emit_layout.py
build/nordvst_panel_render_artefacts/Release/nordvst_panel_render.exe .scratch/nord-plugin/design/v24-plugin.png 4.0
build/nordvst_panel_render_artefacts/Release/nordvst_panel_render.exe --skin .scratch/nord-plugin/design/v24-skinned.png 4.0
python tools/painter_check.py && python tools/painter_check.py --table .scratch/nord-plugin/design/v24-skinned.png
python tools/sprite_check.py && python tools/align_check.py && python tools/spacing_check.py && python tools/tone_check.py
```

Four consumers from one table: the punch list `panel.py` cuts, the mockup PNG,
the clickable HTML, and **the plugin** — `source/plugin/PanelLayout.h` is
generated, and `emit_layout.py --check` fails when it is older than the table.
`--mode=base|filled` chooses **what is on the panel**; `filled` is the default
and `base` is the variant beside the design docs. `tight` was a third name
until 2026-08-19 and never a third panel — it fell through the switch's
boolean and composed `base`, byte for byte.

The second and third lines are the pair that keeps the plugin honest:
`painter_check.py` compares the plugin's own render with the mockup and refuses
`missing` and `shifted` openings. Calibrated at 2 mm (154 failures) and 0.75 mm
(none).

## The state, measured

> **Superseded 2026-08-20 — the panel is two columns now, not three rows, and
> landscape not portrait.** The table below is kept as the last three-row
> reading; the live one is in `map.md` under the resolved portrait-window
> ruling. The change: PROGRAM over PIANO on the left, SYNTH over LAYER EFFECTS on
> the right, which took the sheet from **633 x 684 portrait (bands 61.7 % of it)
> to 660 x 466.5 mm, 1.42 : 1, 86.7 % covered**. The three-row stack left the
> right half as bare chassis; two height-matched columns spend the slack as
> `BAND_GAP` between sections instead. Full gate green in both modes — 185
> openings, painter 0/0 shifted, --table 185/185 inked, sprite aspect 1.415,
> align 0, tests 8/8. See `compose()`'s tail and `SYNTH_Y` / `EFFECTS_X`.

**Read off the composed table on 2026-08-19**, not typed. The rows below stood
two panel revisions stale — 996 x 445.5 with 168 openings — while the sections
underneath already recorded the 900 mm band winning. A headline that disagrees
with its own document is the failure this file opens by warning about.

| | |
|---|---|
| panel | **918 x 442.5 mm, 2.075 : 1** |
| window at 1x | 1836 x 885 px, 2 px/mm |
| controls | 173 openings — 55 buttons, 84 lamps, 18 knobs, 6 rockers, 4 faders, 4 ladders, 2 displays |
| silkscreen | 278 pieces, in 32 blocks, 2 of them ruled |
| bands | PROGRAM 900 x 176 · PIANO 414 x 146 · SYNTH 477 x 146 · LAYER EFFECTS 900 x 86 |
| checks | collision 0 · crowded 0 · overflow 0 · misaligned 0 · orphan 0, in both modes |
| align_check | 0 findings over 47 legend pairs and 32 blocks |
| **hole** | **0**, since the band order was swept — the hardware's worst is 4 % |
| coverage | 39.4 % on pixels against a hardware section's 42.4 % |

**Ticket 19 moved every figure above.** The list selector became one part carrying
its own lamps, which is 38 % wider and 44 % shorter than the pair it replaced, so
the band width was re-swept and 978 replaced 960. PIANO's hole is the one that
grew; SYNTH's is the one that was already there.

`hole` is the row that moved, and it is a new class in `layout_check`: the
largest rectangle of a section that no ink reaches, with the panel's own
smallest group as the threshold. It went **5 holes, worst 27.1 %** to **1 at
16 %**. `body showing` is now a secondary number — it counts red, and red is
not where the emptiness was.

**The hole measure is calibrated on the hardware, not on a taste.** The same
maximal-empty-rectangle run over the four Stage 4 photographs — slab found by
excluding the red, ink by distance from the slab's modal colour — puts the
biggest bare rectangle inside a section at **~4 % of it**, stable from ink
threshold 26 to 60 and only breaking at 90. Ink coverage there is 31–45 %;
this panel's sections measure 11–26 % on the same idea, so the sections are
still three to four times emptier than the hardware's and `hole` only sees the
worst contiguous part of that.

The old headline is kept because it is still the repeatable one:

```bash
python - <<'PY'
from PIL import Image
import numpy as np
a = np.asarray(Image.open('.scratch/nord-plugin/design/v24-layout.png').convert('RGB')).astype(int)
print(((a[:,:,0]>120)&(a[:,:,1]<80)&(a[:,:,2]<80)).mean()*100)
PY
```

Discovery Pro's own panel is on this machine at
`~/Documents/discoDSP/Discovery Pro/Skins/Silver Haze/gui_20x.png`, 1780 x 800,
and its body count is `a.max(axis=2) < 45`. It is the reference to check against
before claiming the panel looks finished; the four Nord Stage 4 photographs are
at `content/reference/stage4/`.

## What this session settled

- **The band is the plate.** Twenty-nine small plates each paid two paddings and
  a gutter, and the sum of those gutters *was* the bare chassis. Both references
  say the same thing — Nodal's plates are section-sized, and the PIANO
  photograph draws ACOUSTICS, TIMBRE and KB TOUCH with no enclosure at all. This
  one change took 55.7 % to 9.0 %.
- **Red body, grey sections**, ruled by the user against the v26 brief.
- **The control list comes from `docs/effects-spec.md`**, not from a photograph.
  A photograph gives form; the list of functions is this project's own.
- **A real grid**: every footprint rounds *up* to the measured 1.5 mm cap gap,
  plate sizes to 6 mm. 0 of 64 plate coordinates off it.
- **The panel size is chosen and swept, not typed.** 960 mm of band, because
  below 930 the six effect blocks wrap onto a second row.
- **PROGRAM 1..8 are gone** — an integrated browser replaces them, and the
  browser is 360 x 96 because it is what chooses a program now.

## The correction the specs need

`v25-ui-spec.md` and `v25-style-guide.md` both still carry:

- **the wrong panel** — 1056.7 x 371.9 mm at 2113 x 744 px, 150 openings;
- **a rule that no longer exists** — *"a pale plate is a block you set and
  leave, a rule is a block you reach for while playing"*. There are no pale
  plates and no rules on the panel now. A band is a plate; a group inside it is
  a title on the band's own metal. The distinction that rule carried is
  **currently not carried by anything**, which is a real loss and is listed
  below rather than pretended away.

## The panel is rendered, not drawn — 2026-08-18

Four steps, each checked against the references rather than against the eye.

**1. The sheet comes from the composed panel.** `tools/blender/panel.py` was
importing `panel_legends.svg`, which is 474 x 184 mm of the Electro 6 manual's
artwork — it was printing another instrument's silkscreen. The legends are set
from the composed table now, in the face the packer reserved their widths with
and **fitted to the ink rectangle it reserved**, which is the contract every
clearance was computed against. The sheet is Nord's red carrying the four grey
bands as plates 0.4 mm proud, and its 71 punched openings sit on a dark ground
because a hole shows the inside of the instrument.

    render        srgb (70, 75, 83)   chroma 0.870 1.000 1.229
    photo slab    srgb (66, 70, 77)   chroma 0.890 1.000 1.212
    mockup SLATE  srgb (82, 92, 105)  chroma 0.788 1.000 1.320

Per channel against the photographed slab the render is 1.06 to 1.08 and the
flat mockup is 1.24 to 1.36.

Measured against the photographs once the sheet carried body and bands:

    plate   render (73, 78, 85)    photo slab (66, 70, 77)    x1.11 uniform
    body    render (130, 48, 50)   photo body (214, 25, 36)   x0.61 1.92 1.39

**The plate is right and the red is not.** Against its own plate the render's
body reads 1.78 / 0.62 / 0.59 where the hardware reads 3.24 / 0.36 / 0.47 — so
the rendered red is washed toward brown, carrying about twice the green it
should. The albedo is the composer's measured one; what lifts the dark channels
is the rig's fill on a near-zero green and blue. **Open**, and it is a look-dev
pass in the live session rather than another number: each sheet render is
twenty-five minutes and guessing at the rig by rendering is the expensive way
round.

**2. The missing parts.** The fader cap is modelled (`tools/blender/fader.py`)
with its index line **measured** at 0.264 down the cap's face — a fader without
one is a black rectangle whose setting cannot be seen. The knob and the lamps
had models and no place in the pipeline; they render into the skin now. The
ladder's cell count is settled at **14**, read as a *pitch* by autocorrelation
because counting runs gave 4, 7 and 9 on ladders of one length.

**3. The painter blits.** `PanelSkin` loads twelve caps, six lamps, a 99-frame
knob filmstrip, the fader cap and the sheet, with the flat drawing kept as the
fallback so a build with no content still opens. The editor reads all 168
positions out of the parameter tree each paint.

**4. The check is recalibrated.** Comparing the skinned sheet with the drawn one
reports 18 shifted openings, every one a knob, at 1.0 to 1.4 mm — the **contact
shadow**, which a rendered knob has and a drawn circle does not. Raising the ink
threshold makes it worse. So `painter_check.py --table` checks the skinned sheet
against the table it was drawn from: every opening must have ink in its
rectangle, and all 168 do.

## The tickets are closed — all eighteen

Worked through on 2026-08-18. The four that were marked resolved and were not —
02, 05 and 07 superseded, 08 reopened and then answered — plus every open one,
and 18 split out of 08's construction half and built.

| | |
|---|---|
| 15 split and zone | in, per program, two points and three zones |
| 17 lamp columns | ACOUSTICS is three switches; one lamp per name kept |
| 16 envelope | A / D / R, sustain implied, DECAY's top is `Inf` |
| 14 program model | a program is a file, no banks |
| 13 morph | in, three sources, levels only, depth is program state |
| 08 hosting reachable | measured: NodalRed2x publishes 2443, not 1 |
| 10 piano content | KORG SGX-2 and EP-1, hosted, name for name |
| 11 instrument's effects | its voicing stays, the panel owns the chain |
| 12 effect blocks | per block; WAH and VIBE come off |
| 18 host a plugin | built, audio and MIDI and state, tested |

**The correction that matters most is 08's.** It closed on the finding that a
hosted *instrument* published one parameter, which made the Piano section look
unreachable. That reading was Ableton Live's exposure and not the plugin's:
through VST3 the same plugin publishes 2443. The first measurement had been
taken through the only host that happened to be open, and its answer was a
property of that host.

## What is open

- ~~**Every cap, lamp and ladder renders inside a rectangular ring of body
  colour.**~~ **Closed 2026-08-19, ticket 20.** The sprite did not cover the
  rectangle the painter reserved — a cap drew 19.7 mm of a 24 mm opening, a
  lamp 2.0 of 3.2. `PanelSkin` measures each sprite's alpha box once at load
  and `drawFitted` scales the destination so the *part* lands on the opening;
  an isolated part measures 103 % afterwards. `tools/sprite_check.py` reports
  the per-class margin and no longer fails on it.
- ~~**Two holes: PIANO 15.2 % and SYNTH 13.4 %.**~~ **Closed 2026-08-19, on the
  thirteenth lever — the band's own order.** Twelve levers were swept against
  the engine bands and this file closed by naming why: merges are adjacent-only
  so that the order of a band is the order it reads in, which makes a short last
  column a property of the block *list*. That was right, and in twelve sweeps
  nobody moved the list. Of 120 random orderings 20 gave fewer than two holes
  and four gave none; with LAYER pinned first, 23 of 400 were clean. Then the
  smallest change to a reading order there is — all nine adjacent swaps in PIANO
  and all eight in SYNTH, enumerated: four of PIANO's close its hole and one of
  SYNTH's closes its own.

  The two taken are also the more faithful reading, which is why these and not
  the others. `stage4_piano.webp` draws ACOUSTICS, KB TOUCH and DYN COMP
  adjacent with TIMBRE away from them — TIMBRE ahead of ACOUSTICS gives that —
  and `stage4_synth.webp` puts the envelope at the top beside the sound selector
  with OCTAVE SHIFT at the section's foot — OCTAVE behind the envelope gives
  that. **hole 2 to 0 at the same 918 x 442.5 mm**, every other class of
  `layout_check` unchanged, coverage steady at 39.4 %.

- **Giving the packer taller columns makes the holes worse, swept 2026-08-19.**
  The reading was that a band as tall as its tallest plate leaves every short
  column with the difference under it — PIANO holds ten blocks in six columns
  and the last one carries a single 42 mm box under a 154 mm band, which *is*
  its hole. So the column height limit was allowed to start above the tallest
  plate and swept at 0, 6, 12, 18, 24, 30 and 42 mm:

      slack  0   996 x 446   PIANO 15.2 %   SYNTH 14.3 %
      slack  6   996 x 446   PIANO 21.9 %   SYNTH 14.2 %
      slack 12   996 x 450   PIANO 22.2 %   SYNTH 20.2 %
      slack 42   996 x 450   PIANO 22.2 %   SYNTH 20.2 %

  Monotonically worse and then flat. Slack does not fill the short column, it
  changes *which* merges are legal, and the taller columns it buys are spent on
  a different arrangement with a bigger gap in it. The knob is removed rather
  than left at zero — a lever that only makes things worse is not a lever, and
  the sweep is here so nobody spends the afternoon again.

  What is left is the ordering: merges are adjacent-only, on purpose, because
  the order of a band is the order it reads in. A last column with one box is
  then a property of the block *list*, not of the packer, and that makes it a
  content decision after all.

- **The density gap has a number now: 2.6x, and it is the panel's size.**
  Measured on `ns4_piano.jpg` against the standard cap in the same frame — the
  ON cap reads 54 px for 24 mm, so 2.25 px/mm — the hardware's whole PIANO
  section is **120 x 228 mm** and carries about forty controls: **684 mm² a
  control**. This panel's PIANO band is 462 x 154.5 for a comparable count:
  **1 785 mm²**. Everything a reader calls floating follows from that one
  ratio, and no amount of nudging inside a band changes it.

  Two things it is *not*. It is not the block padding: swept at 6.0, 5.0, 4.5
  and 3.0 the panel does not move a millimetre — and the sweep itself is worth
  keeping, because it returned four identical rows for the reason that
  `boxed(title, inner, pad=BOX_PAD)` binds its default **at definition**, so
  setting the module constant afterwards does nothing. A sweep that cannot move
  its own parameter reports stability that is not there. It is not the packing
  either: two attempts at a shared row grid and one at taller columns all made
  the holes worse, and each is recorded above.

  What is left is the pair the earlier note already named — content, or a
  smaller panel — and the ratio says how much: to reach the hardware's density
  at this content the sheet would have to lose about 60 % of its area.

- **Coverage, measured on one rule across three panels, 2026-08-19.** Fraction
  of a panel that is not its own modal background — scale-invariant, so a
  1780 px skin and a 3984 px render compare:

      PROGRAM         48.1 %      Nord Stage 4 PIANO plate   42.4 %
      PIANO           12.4 %      Discovery Pro, whole       60.7 %
      SYNTH           18.2 %
      LAYER EFFECTS   12.2 %
      whole panel     36.0 %

  The whole-panel figure is flattered by PROGRAM, whose browser is one opening
  covering 74 000 mm². **The engine and effect bands are the gap**: 12 to 18 %
  against a hardware section's 42 % and a shipped professional plugin's 61 %.

  **Six levers have now been swept against it and every one is refuted**, each
  with its numbers above: block padding (no movement — and the sweep could not
  move it, see the default-argument note), a shared row grid over all columns,
  the same grid over stacked columns only, taller column limits, the band width
  downward, and the legend size. The legend flatlines below 4.0 mm because
  `LAMP_PITCH = max(LAMP, LEGEND) + SNUG` clamps on the lamp; the two-variable
  sweep of legend against band width has 978 winning every row.

  The mechanism that defeats all six: **the panel's outer size is fixed, so any
  interior economy becomes hole rather than density**. What is left is content,
  or an engine layout that stacks the way a hardware section does instead of
  spreading across a shared band width — a redesign rather than a correction.

  **A seventh lever, and the latent bug it uncovered.** Narrowing the engines
  and letting them stack, the way a hardware section does, is the one
  arrangement left. It was tried and it does not move coverage — but only
  after fixing what it exposed: **the band's height was measured at the wrong
  width**. Pass one packs every band at 1800 mm to learn what it holds; the
  split then hands each engine a third of that, and pass two packs at the
  narrow width while the band is still sized from the wide measurement. At half
  span the controls walked out of their own band — 45 collisions, 23 overflows,
  32 orphans — and the only reason it had never shown is that nobody had
  narrowed an engine. A third measuring pass after the split closes it.

  With that in, the sweep is clean and flat: 444 x 154.5 mm at full span,
  276 x 246 at 0.60, all 47 controls present and `layout_check` green at every
  step, and part coverage 10.4 %, 9.0 %, 10.3 %, 10.6 %. **The packer conserves
  area** — narrower is taller, 68 598 mm² against 67 896 — so an arrangement
  cannot raise density. Only the cells can, and a cell is a measured part plus
  a measured clearance plus a legend whose size is already argued.

  **The decomposition that ends the search.** Splitting a band into what its
  block plates claim and what nothing claims:

      band            area    parts     ink   blocks    bare
      PROGRAM       171639    47.2%    1.9%    66.5%   33.5%
      PIANO          68598    10.4%    5.0%    51.2%   48.8%
      SYNTH          81112    17.3%    3.8%    43.4%   56.6%
      LAYER EFFECTS  77751    10.0%    6.7%    57.1%   42.9%

  Across the sheet: **28.2 % covered, 38.4 % claimed by no block**. So inside
  its own blocks this panel runs at 28.2 / 61.6 = **46 % coverage, against a
  hardware section's 42 %**. The blocks are as dense as a Nord's. The whole
  deficit is the 38 % of band that no block claims.

  And that is structural, not a spacing: **one band sets the width for all
  four**. LAYER EFFECTS needs 978 mm to hold its six blocks in a row, the panel
  takes that width, and PROGRAM, PIANO and SYNTH are then padded out to match
  it. Re-swept with the height bug fixed — 978, 900, 820, 740, 660 — coverage
  falls the whole way, 28.2 % to 19.3 %, because narrowing wraps blocks and
  wrapping costs more height than it saves width.

  **That move was built, measured and reverted — the eighth refutation.**
  PIANO, SYNTH and LAYER EFFECTS were put in one row, sharing the sheet by the
  area each packed in pass one, each re-measured at the width it actually got.
  It stands up — 0 collisions, 0 overflows, 0 orphans on a 996 x 560 sheet —
  and it is **worse**: covered 22.4 % against 28.2 %, bare 51.2 % against 38.4 %,
  ten holes against four. The three sections then share a row *height*, 357 mm,
  and the two shorter ones carry the difference as empty plate underneath.

  Which names the mechanism behind all eight attempts: **any shared dimension
  forces the smallest section to the largest's size.** Stacked bands share a
  width; a row of sections shares a height. The surplus becomes bare metal
  either way, and a packer that conserves area cannot spend it anywhere else.
  Escaping it needs a free pack with nothing shared, which is not what a
  hardware panel looks like — a Nord's sections are the same height because
  Clavia chose the *content* to make them so.

  **And the control list was tried too — the ninth.** `docs/effects-spec.md`
  names five controls the panel had never placed: CTRLPED on EFFECT 1, DEEP on
  EFFECT 2, PING PONG on DELAY, BRIGHT on REVERB, and SPKR/COMP's Drive LED.
  All five are specified rather than read off a photograph, and all five are in.
  Coverage went **28.2 % to 27.9 %**, because the sheet grew from 446 to 452 mm
  to hold them.

  **That is the answer the other eight were circling.** This panel has no fixed
  size — `compose()` sets `W` and `H` from what its bands packed — so content,
  arrangement and spacing all move the sheet rather than fill it, and coverage
  comes out the same however they are moved. Density here is a property of the
  *cell*: a measured part, a measured clearance, and a legend already argued
  down to 1.55x the hardware. Every one of the three is measured against the
  instrument this panel reproduces.

  Raising coverage therefore means **fixing the sheet's size and letting the
  bands fill it** — which is the one thing this document already records as
  tried and failed, twice: stretching plates walked coverage from 32 % to 61 %
  and made the panel worse at every step, because a stretched plate has empty
  metal *inside* it and the statistic cannot tell that from ink.

  **The tenth, and it is the one that moved:** each band is now as wide as its
  own content rather than as wide as the sheet, so what used to be grey plate
  no block claimed shows as **red chassis** instead — which is what a Nord does
  between its sections. Coverage measured over the bands goes 28.2 % to
  **31.0 %**, and the bands claim 90.1 % of the sheet.

  It also finishes the diagnosis, because the 42.3 % still bare *inside* the
  bands is not width any more — it is height. Columns in a band share the
  band's height, sections in a row share a height, bands in a sheet share a
  width. **Every level of the hierarchy has one shared dimension, and each
  contributes its own slack.** That is why nine levers moved nothing: they each
  attacked one level while the other two kept theirs.

  A rectangular hierarchy cannot reach 42 % with this control list. The
  hardware reaches it because Clavia sized the *content* to the panel rather
  than the panel to the content — which is the one direction this composer has
  never been asked to work in.

  **And the twelfth lever is the one that worked, because it was the only
  measured one.** Every part on this panel carried a provenance comment and
  none of the *space* between them did — `GAP`, `SNUG`, `NEAR`, `BOX_PAD`,
  `BLOCK_GAP`, `TEXT_GAP` were typed. `tools/spacing_check.py` reads them the
  way `fader_check` reads a part:

      cap to cap        1.33 mm   GAP = 1.50        x1.12
      lamp to name      3.38 mm   TEXT_GAP = 1.50   x0.44, too tight by half
      rule to content   3.70 mm   BOX_PAD = 6.00    x1.62
      block to block    2.00 mm   BLOCK_GAP = 6.00  x3.00

  Taking them needed one documented decision reversed: a knob's cell was the
  knob, so DRY / WET's 26.6 mm of ink overhung a 17.3 mm body by 4.65 mm each
  side and forced the gaps wide. The objection on record was that a wider cell
  centres the body inside its own legend and "the eye lines up bodies" — an
  alignment claim, which `align_check` now measures. Widened, the panel passes
  and alignment does not move.

  With the measured spacing in, the band width was swept again and **moved for
  the first time**: 900 mm gives 918 x 442.5 at 2.07 : 1, **34.4 % coverage
  against 31.0**, and **two holes where 978 gave four**. Below 900 the effect
  blocks wrap and it collapses to 30.9 %.

      before   996 x 451.5   31.0 % covered   4 holes
      after    918 x 442.5   34.4 % covered   2 holes
      hardware section        42 %

  So the honest statement of where this stands: the blocks are denser than the
  hardware's (46 % against 42 %), the sheet is not (28 % against 42 %), and the
  difference is gutters that exist because a self-sizing sheet has to be a
  rectangle. Closing it is a design decision about what the panel is *for* —
  more controls per section, or a smaller instrument — and not a defect any
  measurement here has found.

  **A third counting trap, and it was mine.** Every coverage figure quoted
  during the search — 28.2 %, 31.0 %, 34.4 % — was computed from the *table*:
  part rectangles plus legend ink boxes, over band area. The hardware's 42.4 %
  was computed from *pixels*. Two operators, and the geometric one undercounts,
  because it cannot see rendered shading, a plate's edge, a ladder's segments
  or a cut edge.

  Measured on pixels, the same operator on both:

      ours, whole panel        38.7 %
      Nord Stage 4 PIANO plate 42.4 %
      Nord Stage 4 MOD 1 + 2   54.1 %
      Discovery Pro, whole     60.7 %

  So the panel stands at **38.7 % against a hardware section's 42.4 %** rather
  than the 34.4 that was being reported — the gap is 3.7 points, not 8. Against
  a whole shipped plugin it is still 22 points short, and the per-band figures
  are what carry it: PIANO 14.7 %, SYNTH 20.5 %, LAYER EFFECTS 12.7 %, while
  PROGRAM's 52.3 % pulls the whole up.

  **Two counting traps paid here.** An earlier note put the gap at 2.6x from
  mm² a control; that compared 168 table openings against an eyeballed forty on
  a photograph, which are different counting rules. Coverage needs no count.
  And every crop measured for an hour was wrong because a **sweep leaves its
  last sample composed on disk** — the table read 798 x 607.5 while the render
  was 996 x 445.5. Recompose before measuring anything after a sweep.

- **The sections are three to four times emptier than the hardware's**, and
  `hole` only sees the worst contiguous part of it. Ink over section area:
  Stage 4 photographs 31–45 %, this panel 11–26 %. That is not a packing
  defect — the plates are where they should be — it is 168 controls on 397,000
  mm² where the hardware gives a control about a quarter of that. The levers
  are content, or a smaller panel, and both are decisions rather than fixes.

- ~~PROGRAM's content is short.~~ **Closed.** Tickets 14 and 15 settled what
  the band holds, MODE and LAYER SCENE came off it, and the browser grew to
  560 x 132 to fill what they left — swept at 360, 480, 560 and 640 wide.
  PROGRAM has no hole.

- ~~**The rendered body red is wrong**, and the rig's fill lifts it.~~
  **Half closed, and the cause was not the fill.** Swept at 320 px over the whole
  sheet, 21 seconds a sample: the fill from 0.01 to 0.0 and the world with it
  moved the body's ratio to its plate from 1.89 to 1.87. **Specular did the
  damage**: 0.50 to 0.0 moves it to 2.36 / 0.16 / 0.26. A dielectric's specular
  reflection is white, so on a paint that is almost pure red it lands entirely
  in the two channels the paint has none of.

  The sheet now takes its own `PANEL_SPEC = 0.10`, swapped around the paint call
  the way its grain already was. Measured on the 2400 px sheet it renders

      before   1.82 / 0.64 / 0.61
      after    1.75 / 0.30 / 0.33
      hardware 3.24 / 0.36 / 0.47

  so green goes from 0.28 out to 0.06 out, blue stays 0.14 out and changes
  sign, and red does not move — it is albedo-bound, below.

  **The sweep's absolute numbers did not transfer, and the reason is worth
  keeping.** At 320 px with `ink=0` the same specular read 2.22 / 0.35 / 0.38.
  The plate patch is 20 x 8 mm — 6 x 2 px at sweep scale against 48 x 19 at
  full — and the sweep had no silkscreen in it. A sweep of that shape ranks
  candidates reliably and calibrates nothing: **pick the winner on the sweep,
  read the number off the real render.**

  **The red channel is not reachable and the arithmetic says why.** Holding the
  plate's measured albedo, the body would need 1.01 to give 3.24 — a paint
  returning everything that falls on it, which is the same failure
  `panel_check.py` already records for these photographs' *level*. So spec is
  set by the **green** channel alone, whose spread over the four frames is
  0.008, the tightest on the panel. Blue would want 0.20 and is left at 0.38.

- **The fader's index stripe reads dimmer than the hardware's**, still, after
  taking the panel's own white. At sprite scale it is two pixels of a 0.35 mm
  slab and its own shading dominates.

  ~~Its *width* was measured and is **not stable enough to set a number from** —
  0.40 of the cap, 0.08 to 0.44 over four caps, because the threshold that finds
  a stripe's core is not the one that finds its edge.~~ **That diagnosis was
  right and the instrument was fixed on it, 2026-08-19.** A level threshold
  cannot measure a blurred edge — the same cap read 0.42 or 0.15 depending where
  the cut fell, which is a threshold walking down the stripe's ramp rather than
  four caps disagreeing. `stripe_width` is an **equivalent width** now: the area
  the stripe adds over the cap's own surface divided by its peak, which for any
  single-peaked profile is the width of the rectangle with the same area and
  height and has no threshold in it. The one parameter left is the loose cut
  that finds the background, and the reading holds — **0.411 to 0.403 as it runs
  0.30 to 0.75**, where the old estimator moved by a factor of three.

  **The width's outlier is a crop and the position's is not**, and the crops
  were opened rather than the medians trusted. Width reads 0.149, 0.409, 0.432
  and 0.473; the three give **0.432** and the tool names the fourth.

  Position is worse than an outlier. It reads 0.189, 0.231, 0.297 and 0.531, and
  **the fraction is of the recorded box rather than of the cap** — the boxes are
  not framed alike, and the 0.531 one holds the slot above its cap and clips the
  cap below. Against the cap it actually contains that reading is 0.348. Two
  ways of finding a cap inside its box were built and both fail: the dark extent
  swallows the contact shadow under an angled cap, and the widest dark run finds
  that shadow rather than the cap.

  And fixing the framing would not finish it. Against their own caps the four
  read 0.348, 0.211, 0.189 and 0.278 — the caps sit at different angles and the
  stripe is on a face that foreshortens, so a silhouette does not carry the
  quantity `fader.py` builds from. Same trap `rocker_check` records for a knob's
  taper. **`fader.py` keeps 0.264 and now says it is the four-box median kept
  for want of anything better, not a measurement.** Settling it needs a frame
  taken straight on, or the boxes re-recorded.

  **The width is taken, and the render agrees.** `fader.py` built the stripe at
  **0.62** of the cap and held it there on the record that the reading was
  unstable — a reason that no longer exists. Set to the measured 0.432 and
  re-rendered, `fader_check` reads this project's own cap at **0.44 and it
  holds** across the cut range, where at 0.62 it read 0.60 to 0.18 and did not.
  A narrower stripe leaves enough of the cap's face on either side for the
  background estimator to find, which is what made the render single-peaked
  again.

  **What is still open on this part is not the fader's.** The rendered cap's own
  face sits at 70 to 80 sRGB beside a stripe at 163, where the hardware's face
  is near 18 — so the stripe reads as sitting on a lit shelf rather than running
  into the moulding. That is the panel-wide black-parts level above, and no
  change to the white ink or the stripe's geometry reaches it.

- ~~**`tools/knob_check.py` cannot run on this machine.**~~ **Closed
  2026-08-19** — `pip install scipy`. It confirms what `knob.py` builds: flutes
  36 against a measured 35.56, pointer inner radius 0.42 against 0.48 on
  quartiles too wide to set anything from.

  ~~**One delta stays open**: the pointer's outer radius is built at 0.98 and
  measures **0.96** on quartiles of 0.96 .. 0.96.~~ **That was the check
  measuring itself**, found the same day by acting on it. Its rings ran 0.10 to
  0.96 and a ring counted as carrying the pointer when 0.8 % of its 180 samples
  were bright — two pixels, anywhere on it — so all eight knobs reported the
  last ring and the zero spread that made the figure look authoritative *was*
  the saturation. Extending the rings to 1.05 moved every reading to 1.05.
  What fixed it: **a ring carries the pointer when its bright samples form one
  contiguous arc, of about the width a 1.05 mm pointer subtends, at the
  pointer's own bearing.** The photographs then read **0.87 on quartiles
  0.87 .. 0.93**, and the reading holds at 0.88 / 0.87 / 0.86 / 0.87 when the
  limit is set to 0.96 / 1.05 / 1.20 / 1.40.

  **And the two numbers were never the same quantity.** `pointer_out` masks the
  pointer on the knob's *top face*; a photograph sees the silhouette, which is
  the base of a truncated cone. `knob_check` reads this project's own strip now,
  with the operator it uses on the photographs, and the loop closes: the render
  shows **0.89 of the silhouette against the hardware's 0.87 on quartiles
  0.87 .. 0.93** — inside them. The constant sits at 0.96 and the 99 frames were
  re-rendered; `tools/stack_frames.py` assembles them, which nothing in this
  repository did before, so every earlier run of `knob.py` wrote frames that
  nobody stacked.

- ~~**Ticket 19 is open**: the Nord rocker carries its own lamps.~~ **Closed.**
  The rocker is measured (`tools/rocker_check.py`, five instances over two
  photographs), composed as one part with the names in two columns, and
  rendered (`tools/blender/rocker.py`). **Both of the residues this entry listed
  are closed**, and neither needed work — they were closed by `f3e42a6` and this
  file never caught up. `c_rocker` reverses its left column, so the panel reads
  ELECTRIC / UPRIGHT / GRAND downward exactly as `stage4_piano.webp` does, and
  the block carries the photograph's thin light rule (`kRules`). Re-checked
  against the frame on 2026-08-19. What differs from the photograph now is the
  *list*, not its order: it reads CLAV / DIGITAL / MISC in the right column
  where this panel reads DIGITAL / CLAV / MISC, and spends a cap on INFO where
  this panel spends one on LIST — content, which is this project's to choose.

- **Ticket 20 is closed and it cost a wrong revert.** Every rendered sprite was
  blitted smaller than its opening: a 24 mm cap drew 19.7, a 3.2 mm lamp 2.0.
  `PanelSkin` now measures each sprite's alpha box once at load and `drawFitted`
  scales the destination so the *part* lands on the opening; an isolated part
  measures 103 % of its opening afterwards. The fix was written, judged a
  regression and reverted first, because the skinned render showed a sprite
  apparently covering the legends — it was **the sheet that was stale**, baking
  the previous layout's silkscreen under a correctly placed part.
  `tools/sprite_check.py` compares the sheet's aspect to the table's and fails
  the run; that check is three lines and it closes the whole class.

- **Two of the three panel colours have a measured hue and an eyeballed
  level.** The plate is measured outright (`panel_check.py`, linear 0.0853
  0.1082 0.1425). The red body and the pale now take their **direction** from
  the four Stage 4 frames — body 1.000 0.016 0.029, pale 0.794 0.899 1.000,
  spread under 0.008 and 0.054 — and keep the level the eye chose, luminance
  preserved to four decimals. The level cannot come from these frames: as a
  ratio against the slab they imply albedos of 0.92 to 1.20, which is a paint
  reflecting everything that falls on it. Settling it needs a frame where the
  red and a cap of known albedo share a gloss, or a colour chart. Related: plate against body measures **1.02 : 1**, and the
  hardware's own is **1.18 : 1** — measured on `stage4_piano.webp` — so the
  colours are faithful and the separation is carried by the plate's edge
  (shadow above, catch below), not by a value difference. Do not "fix" the
  colours; that was tried and it drops the white silkscreen to 3.30 : 1.

- ~~**The band width is swept again and 960 mm still wins.**~~ **900 mm wins,
  2026-08-19**, and only once the spacing between controls was measured. While
  `BOX_PAD` and `BLOCK_GAP` were typed at 6.0 the width was swept four separate
  times and 978 won every one; with them at the measured 3.7 and 2.0 the blocks
  are narrower, the effect row fits in less, and 900 gives 918 x 442.5 mm at
  2.07 : 1 with **two holes where 978 gave four**. Below 900 the blocks wrap and
  it collapses. The width was never the lever — the spacing was.

- ~~**The set-and-leave / reach-for distinction has no carrier.**~~ **Back
  2026-08-19, on evidence.** `ns4_piano.jpg` and `NP6_piano1.jpg` both draw a
  thin light rounded rule round the *select* group and round nothing else on
  the section. What those groups share is being compound — a selector, the knob
  that names what it selected, the button that opens the list — which is the
  distinction the treatment used to carry. Drawn in all three painters, with the
  title breaking the top edge.

- **`LAYER A / B / A+B`** — a scope decision, untouched. This project's topology
  is two layers *per section*, each with its own chain; a global selector is the
  Stage's idiom for a different model.

- **The printed scale is 3.40 mm — 6.8 px at 1x**, below the legibility floor
  this panel set for its own legends. Deliberate, argued, not measured.

### Opened 2026-08-19 and not closed

- ~~**`align_check` reports 8 findings and they are real.**~~ **Closed
  2026-08-19 — and three of the eight were the instrument's.** The floater rows
  printed `nearest line 0.00 mm` beside every finding, which was the literal
  constant `0.0`; measured, the seven were 2.94 to 5.70 mm out. The check knew
  one figure for alignment, sharing a line with another single part, and the
  hardware uses a second: measured on `stage4_synth.webp` against the 24 mm cap
  in frame, a knob beside a column of two caps lands on the column's *combined*
  middle, and MASTER sits 1.23 mm off that. And a title was matched to a block
  by its text, so STORE's own cap — named for the block it sits in — was read as
  the block's title.

  The four real ones were all knobs against what sits beside them. FILTER's FREQ
  and VOICE's GLIDE floated because `row` ranges cells on their tops and a
  knob's cell carries its printed ring above the body, so the body lands 5.3 mm
  low; the photograph centres instead (GLIDE 1.2 mm off its column's middle, ENV
  AMT 2.2 mm off its cap), and `align='middle'` is passed to those two rows
  rather than made the default, because the same flip over the whole panel
  trades them for BROWSER. The four shift lamps sat flush with the knob *cell*,
  which starts at the printed ring 5.70 mm left of the body — `_knob_inset`
  ranges them on the body now. Both arrangements the photographs suggest were
  built first and cost the effects band its single row, 86 mm to 123 with six
  blocks wrapping.

- ~~**`painter_check --table` reports `overrun` on six openings at 5.75 mm.**~~
  **Closed 2026-08-19, and it was a fourth counting trap.** There were never six:
  `overrun[:6]` is a print limit and it was read as a count. Measured across the
  whole table, **156 of 173 readings sit on 5.75 mm**, which is the 6.0 mm search
  band less one pixel — the class is saturated, so it is reporting the distance
  to a *neighbour* rather than how far a part's own ink reaches. The tool's
  docstring already said so; its caveat only printed when *every* reading tied,
  which 156 of 173 does not. It now prints the saturating count first, above the
  six names, so the slice cannot be read as a finding again. Nothing on the panel
  moved: `empty` is 0 over 173 openings and that is the class this check exists
  for.

- ~~**Every black part on this panel renders about three times too light against
  its plate.**~~ **Closed 2026-08-19, and it was two faults at once.** The whole
  entry below is kept because it is the record of five levers failing, and the
  reason they failed is that no single knob could move both ends: the bright
  surfaces were 1.36 under and the black 3x over, at the same time.

  What closed it: **`spec` 0.50 to 0.02 and the three lamps multiplied by 2.1**.
  The specular is what lifted the black — the old rig's cap plateau of 59 sRGB
  decomposes as sun 37, key 5, fill 1, world 0, specular 31 — and neither
  source's angular size reaches it, because at roughness 0.42 the surface's lobe
  is wider than either (sun 14 to 1 degree: 59 to 58; key 100 mm to 8: 59 to 59).
  With the term down and the exposure up, **two of three tints land on their
  photographed targets with the albedos they already had**:

      red cap    216  50  37   against  216  51  33
      pale cap   153 153 156   against  151 155 158
      black cap   18  18  19   against   17  19  17

  Only the black moved, 0.024 to 0.0036, and it was the one tint set by an
  argument rather than a reading. The plate follows — re-solved through the
  render at 0.0215 0.0551 0.0826, darker and bluer — and `BODY`'s red channel
  barely moved.

  **What is left is gloss, and it is measured.** Within a cap's own core, p95
  over median: the hardware reads 1.10 red, 1.25 pale, 1.47 black; this renders
  1.01, 1.02, 1.37. The black is close; the bright caps are flat. Raising `spec`
  does not buy it — 0.02 to 0.30 moves the pale's contrast 1.02 to 1.06 and
  washes the red's chroma from 50 / 37 to 75 / 67, which is the defect this file
  already records for a white specular on a red paint. Roughness does nothing at
  a specular that small. What the rig lacks is a *small bright* source: its key
  is 100 x 70 mm at 0.063 W and its sun is soft, so nothing on the panel casts a
  compact highlight. That is a rig change and it would move every level again.

- ~~**Every black part on this panel renders about three times too light against
  its plate, and the rocker's lens was this defect seen through one part.**~~
  Measured 2026-08-19 with one operator on both sides — the median of a cap's
  plateau, its middle 55 % so no edge or shadow is in it, over the plate beside
  it:

      photograph  cap 18   plate 77   0.234
      render      cap 58   plate 85   0.682

  The rocker's moulding renders at 60, one sRGB step from the cap's 58, so the
  entry that used to sit here — an unlit lens at 3.5x its moulding where the
  photographs measure 13.1x — is not about the lens. A lens cannot be 13x darker
  than a moulding that is already three times too light.

  **The fork that entry named is answered, and both halves are wrong.** The
  photographs do not crush: the black plateau reads a median of 18, not 0, and
  the 1st percentile over a whole frame is 1 to 2. And it is not the fill, which
  is 0.01 against a key of 0.030.

  **It is the specular, and the two levers that reach it are global.** Swept on
  a 12-second part render:

      spec   1.19 edge      black plateau / plate      red cap
      0.50   (current)              0.682            159  61  56
      0.30                          0.576            
      0.10                          0.424            155  39  31
      0.00                          0.329            

      edge   spec 0.50      black plateau / plate      red cap
      1.19   (current)              0.682            159  61  56
      0.60                          0.529            127  46  42
      0.30                          0.412            106  37  33
      0.10                          0.318             88  28  25

  Neither separates the tints, because a black cap and a red one differ only in
  albedo and both levers act on everything. The red cap is calibrated —
  159 / 61 / 56 against the hardware's measured 164 / 65 / 53 — and every step
  that brings the black down takes the red with it.

  **And the arithmetic says albedo alone cannot close it either.** At `spec=0`
  the black plateau still reads 28 sRGB, so the diffuse term is 0.0091 linear
  and the specular is 0.0332 — while the photograph's whole cap, diffuse and
  specular together, is 0.0067. The specular term alone is five times the
  target. Blender's 0.50 is IOR 1.45, which is what plastic is, so the answer is
  not a smaller number on a physical constant: it is that a broad lobe at
  roughness 0.42 under this key lands in camera where the photograph's does not.

  **Roughness was the one per-tint lever and it is refuted too, on the
  measurement that says which way it should move.** It does lower the level —
  0.694 to 0.412 from 0.42 to 0.99 — and it destroys the thing that makes a cap
  look moulded. Measured as the plateau's own 95th percentile over its median,
  which needs no anchor because both readings are the same part:

      photograph        median 18   p95 30   1.67
      render 0.42       median 59   p95 83   1.41
      render 0.60       median 52   p95 58   1.12
      render 0.75       median 43   p95 45   1.05
      render 0.99       median 35   p95 36   1.03

  The hardware's cap carries **more** internal contrast than this render, not
  less, so the roughness wants to go *down* from 0.42 and the level would go up
  with it. Level and contrast pull opposite ways on this knob, which is what
  says the level is not on it. Worth keeping either way: 1.67 is the first
  measured target this material has for its own gloss, and `matte`'s docstring
  is explicit that the roughness it was given is a *plausible* number, not a
  read one.

  **A fifth thing was tried and it changes nothing.** `RIG['opening']` renders
  the cap in the hole it sits in, on the theory that a plateau flush with the
  panel sees less of the room than one in free space. Plateau 59 both ways, to
  the sRGB step. The opening's wall is below the plateau and takes nothing off
  the sky above it.

  **And the photograph does give the albedo, using the plate as the in-frame
  reference of known albedo that this file keeps saying a level needs.** The
  plate renders at 85 sRGB for a measured 0.1082, so the render's irradiance is
  about 0.85; the same plate photographs at 77, so the frame's is about 0.67.
  The cap photographs at 18 — 0.0067 linear — which implies an albedo of
  **0.010 against the 0.024 this file uses**. That is the disagreement
  `button.py` already records between its black and pale anchors, quantified:
  it says the black one is 2.4x too high. Substituting it does not close the
  level on its own — 0.010 renders at 58 rather than 59, because the specular
  term is four times the diffuse one — but it is a measured number where there
  was a chosen one, and the level cannot be settled while both are wrong.

  **And the sixth attempt is the one that explains the other five.**
  `tools/tone_check.py`, written 2026-08-19: five surfaces in a *single* frame,
  one exposure, one operator, each the median of the part's middle 55 %.

      surface      render          photograph      photo / render
      body red     154  26  32     213  28  38     1.38
      red cap      159  61  56     216  51  33     1.36
      pale cap     117 117 119     151 155 158     1.33
      plate         73  78  85      40  66  80     0.94
      black cap     59  59  59      17  19  17     0.32

  The three bright surfaces agree to within 4 %, which is what says the operator
  is sound. Then the plate sits at 0.94 and the black cap at 0.32, a factor of
  4.2 from the bright ones. A photograph that were a gain would give one number
  throughout and one that were a gamma a monotone drift; this lifts above the
  plate and collapses below it, which is the contrast curve a press photograph
  carries.

  **So every colour on this panel was fitted against a record that is not
  linear, one surface at a time, and each inherited the part of the curve its
  own surface sits on.** That is the whole explanation for the complaint this
  entry opens with — the red cap matching its photographed target while the
  black cap renders three times too light against its plate. Neither was fitted
  wrongly. They were fitted at two places on a curve nobody had measured.

  **Exposure is not the missing factor, and it was tested rather than assumed.**
  Raising the key by the 1.35 the bright surfaces call for moves the red cap 159
  to 163 and the pale 117 to 122 — two to four per cent, because `key` is 0.030
  against an `edge` of 1.19 and is not what lights these parts. The lever that
  does move them moves both ends together, which the sweep above already showed.

  **Fitting that curve from these photographs is not possible, and saying so is
  the point.** Every value on the render side of the table was itself set by
  matching a photograph, so the pairs are not independent samples of a transfer
  — a surface whose albedo was fitted lands on the curve by construction, and a
  surface whose albedo was *chosen* lands wherever the choice put it. The black
  cap is the second kind: `button.py` says outright that 0.024 is *near-black
  rather than black, because a true 0 reflects nothing and reads as a hole*,
  which is a plausibility argument and not a reading.

  **And the targets themselves do not agree with each other.** `button.py`
  records the red cap's as 164 / 65 / 53, measured *over three crops so a stray
  highlight cannot set it*. Read on `stage4_program.webp`, the only Stage 4
  frame with a red cap on it, that cap gives 216 / 51 / 33 at the plateau's
  core, 218 / 51 / 34 at three quarters, 216 / 52 / 36 over the whole part and
  212 / 47 / 32 over the whole box including chassis. **No crop of that frame
  produces the recorded target**, so it came from another frame or another
  instrument, and the red's apparent match — 159 against 164 — is a match to a
  number this panel's own reference does not reproduce.

  So the honest state is one level up from the rig: **the colours were read with
  mixed operators from mixed frames**, and `tone_check` is the first reading
  that holds both fixed. What would settle a level is a frame containing a
  surface of known reflectance — a grey card, a chart — or a linear capture
  rather than a press JPEG. This file has said twice that a level needs *a frame
  where the colour and a surface of known albedo share a highlight*; the new
  part is that the panel's existing targets cannot be re-derived from the frames
  it has, which makes finding such a frame the work rather than one item on a
  list.

- **Sprites still carry their camera margin**, 82 % of the frame for a cap and
  63 % for a lamp; the painter compensates at blit time and the *sprites* are
  unchanged. A renderer-written manifest would let the compositor scale by
  arithmetic instead of by an alpha scan, which is what a part with a soft edge
  would need.

- ~~**`--skin` is off by default in `panel_render`**, so the sheet the gate
  examines every run is the flat fallback's.~~ **Closed 2026-08-19 by rendering
  both.** The flag stays off by default, and that is right: `painter_check`
  compares the render against the mockup and the mockup *draws*, so the flat
  path is the one that comparison needs. What was missing is the second render.
  The gate now cuts `v24-plugin.png` flat and `v24-skinned.png` with the skin,
  runs the comparison on the first and `--table` on the second — a question that
  survives a change of painter, since it only asks whether every opening has ink
  in its rectangle. `empty 0` over 173 on the skinned sheet, and 131 of its 173
  `overrun` readings saturate where the flat one gives 156.

  This also corrects a claim: `--table` was recorded here as checking the skinned
  sheet, and the chain never rendered one, so it had been checking the flat sheet
  twice.

- **The measured `BOX_PAD` and `BLOCK_GAP` cost a documented decision.** A
  knob's cell was the knob and its caption overhung it — this file recorded
  twice why. Taking the hardware's 3.7 and 2.0 mm needed the cell widened to
  hold its caption, which the record said would break alignment. It does not:
  `align_check` is unchanged across the switch. The old reasoning stands
  refuted rather than reversed by preference.

- **Coverage is 38.7 % against a hardware section's 42.4 %**, measured on
  pixels with one operator on both. Every figure quoted during the search —
  28.2, 31.0, 34.4 — came from the table instead, which cannot see rendered
  shading, a plate's edge or a ladder's segments, and undercounts by about four
  points. Against a whole shipped plugin, Discovery Pro at 60.7 %, it is still
  22 short and the per-band figures carry it: PIANO 14.7 %, SYNTH 20.5 %,
  LAYER EFFECTS 12.7 %, PROGRAM 52.3 %.

- **The remaining gap is a product decision and it is stated as one.** Twelve
  levers were swept; eleven moved nothing because they were typed numbers, and
  the twelfth was the spacing. What is left is that every level of the
  hierarchy shares one dimension — columns share their band's height, bands
  share the sheet's width — so each contributes slack. Closing it needs either
  more controls per section or the panel split across pages or tabs. Neither is
  a defect any measurement here has found.

- **The face is `ARIALN.TTF`**, a Windows stand-in. Every reserved width depends
  on it; the packer absorbs a change and `layout_check` re-checks in one command.

- **The panel is bound, painted and partly wired.** `PanelLayout.h` is
  generated from the composed panel, the editor paints all 173 openings through
  `PanelPainter` — blitting the rendered parts when `content/skin/rendered` is
  there and drawing them when it is not — and the processor carries **79
  parameters**, one per control, derived from the ids: 22 level, 38 toggle, 19
  choice, guarded by `panel_params_test`. Both counts are read off
  `PanelLayout.h` on 2026-08-19; the 168 and 85 they replace were the panel
  before the 900 mm band.

  Checked two ways: `painter_check.py` on the drawn pair (size 0, missing 0,
  shifted 0, ink 95.0 %) and `painter_check.py --table` on the skinned sheet
  (empty 0 over 173 openings).

  **Nine reach the audio** — `master.level`, `plugin.bypass`, `split.on` with
  `synth.zone`, the three envelope knobs, and any level a Morph is assigned to —
  all built test-first against two agreed seams — `PanelBridge` for what a position means, and the processor's own
  `processBlock` for whether it is audible. MASTER LEVEL scales the polyphonic
  headroom rather than replacing it; BYPASS mutes and wins over the master.
  `program.prev` and `program.next` step the library. The other 82 do nothing.

  Three tickets came out of trying to wire the rest, and each is a place the
  panel is ahead of the model: **16** (the envelope — the panel draws A/D/R and
  the player carries the Electro's A/S/DR), **17** (lamp columns — three shapes
  drawn as one, with UNISON's two-lamps-for-three-names and ACOUSTICS' two
  positions lit at once both read off the photographs), and the two that were
  already open, **14** and **15**.

  **The choice family is not wired, and it is blocked on a decision rather
  than on work.** Every candidate needs something invented first:

    * `synth.select` — six categories, and nothing maps a category to a file.
      The decoded instrument (`map.hpp`) carries no category, so this would be
      a table someone writes, not a fact the format holds.
    * ~~`synth.voice` — no way to say *poly*.~~ **Settled**: the frame reads
      both lamps dark, so off is a position and it is the default. The control
      is declared; the player has no mono mode to point it at, which is the
      part still open.
    * `piano.touch` — a velocity curve, whose exponents nothing has measured,
      on a section whose content is behind the `.npno` wall.

  Also known and uncovered: the gain is applied per block with no smoothing, so
  a MASTER being swept steps rather than glides.

  ~~`ui-mockup/` is still assembled nowhere and is now a second control
  vocabulary that nothing reads.~~ **Removed 2026-08-19, on the user's call.**
  `ui-mockup/Source/UI` — five drawn control classes and their headers — plus
  `tools/ui_check_main.cpp`, the `nordvst_ui_check` target and the preview page
  are gone. The panel is composed from `panel_openings.json` and painted by
  `PanelPainter`, which blits the rendered sprites and falls back to its own
  flat drawing; the second vocabulary had begun to be quoted in documents as
  though it described this panel, which is the cost that made it worth
  deleting rather than leaving.

  **`ui-mockup/lookdev/` stays**, and the distinction is deliberate: it carries
  the Arturia reference frames, the look-dev evidence images and
  `knob-lookdev.blend`, which `.gitignore` names as what the discarded knob
  frames regenerate from. `content/` is not versioned, so those tracked files
  are the only copies in the tree. `tools/overlay_check.py` also stays — it
  takes any drawn PNG, and its docstring now says so rather than naming a tool
  that no longer exists. Build reconfigured, all eight tests pass.

- ~~The fader slot is still not cut.~~ **Measured and cut**, 2026-08-18, by
  `tools/fader_check.py` — four faders over two Stage 4 frames, in units of the
  cap beside them. Slot 4.5 x 70.5, knob 16.6 x 10.0, ladder 8.7 x 71.7,
  against a guess of 9.0 x 62.0 and 5.0 x 62.0. What is still not measured is
  the knob's travel against the slot's length and its overhang at each end.

## What not to redo

- **The measured sizes.** Cap 24 x 13, knob 17.3, large knob 24.4, lamp 3.2,
  rocker 11.4 x 22.6 with three rows of two lenses, plate colour linear
  0.0853 0.1082 0.1425, grain 2.1x the cap's. Each from a named instrument.
- **And the measured spacing**, which was the last class of number still
  typed: cap to cap 1.33 mm, a lamp to its name 3.38, a block's rule to its
  content 3.70, block to block 2.00 — `tools/spacing_check.py`, 2026-08-19.
  Eleven density levers moved nothing before these were measured.
- **The legend at 4.5 mm of cap height**, 1.55x hardware, from a 9 px target —
  and it is a **cap height, not an em**. Block titles measure 2.79, 3.02 and
  3.20 mm on three Stage 4 frames.
- **Do not densify by stretching.** Recorded three times in `compose_panel.py`
  and made twice more this session: a band that spends its leftover by growing
  plates, or equalises their heights, produces plates with empty metal inside
  and a coverage statistic that cannot tell the difference. Between 32 % and
  61 % covered the panel got worse at every step, and all of it was reverted.
  What fills a band is **stacking**, and what fills a section is **tiling**.
- **Do not pre-stack plates into a column by hand.** A band is as tall as its
  tallest plate, so `col(library, browser)` handed the packer one 402 x 162 mm
  plate on a band where nothing else exceeded 60, and three of its columns then
  stood 42 mm tall in a 162 mm band. Separating them dropped the band to 140 mm
  and cleared every hole on it. Deciding a packing by hand is deciding it
  without the arithmetic that would have caught this.
- **Judge at the scale of the fault.** A whole panel at 2000 px hides half of
  them; crop each section at render scale from `panel_openings.json`.
