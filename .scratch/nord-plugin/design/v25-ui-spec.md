# v25 — panel specification

> ⚠️ **Stale, 2026-08-18.** The panel is 978 x 454 mm at 1956 x 909 px with
> 168 openings, and the plate-versus-rule treatment this file describes no
> longer exists — a band is a plate and a group inside it is a title. Read
> `v27-state.md` first; what is still true here is the grid, the spacing scale,
> the measured sizes and the silkscreen rule.

Supersedes `v24-ui-spec.md`. The reference is the **Nord Stage 4**, on four
panel photographs under `content/reference/stage4/`; what they decide and what
they do not is set out in `v24-stage4-reference.md`.

**And what they decide is form, not function.** The photographs say what a
control looks like — a cap, a rocker, a lamp list, a knob with its printed ring.
What is *on* the panel is what this plugin has to drive, and that comes from
`docs/effects-spec.md` and this project's own scope. Reading the control list
off a photograph put five knobs on a block that has one.

**Nothing in this file is typed twice.** The control table below, the mockup at
`v24-test.html` and the punch list the faceplate is cut from all come out of
`tools/compose_panel.py`. Regenerate all three with:

```bash
python tools/compose_panel.py && python tools/layout_check.py && python tools/emit_mockup.py
```

and refresh the table at the bottom of this file with:

```bash
python tools/emit_mockup.py --table
```

## Window

| | |
|---|---|
| panel | 1056.7 x 371.9 mm, 2.84 : 1 |
| window at 1x | **2113 x 744 px**, 2 px/mm |
| assets | rendered at 2x, as they already are |
| arrangement | A — PROGRAM and PLUGIN across the top, PIANO and SYNTH beneath, LAYER EFFECTS full width |
| controls | 150 openings, 277 pieces of silkscreen (`--mode=filled`: 176 and 304) |

**No dimension above is typed.** Every band is as tall as what it holds and
every panel as wide; the window follows. The fixed 866 x 400 this replaces spent
its slack by growing boxes, which is not a filled band — it is whitespace
manufactured in every box on it.

> ⚠️ The map still records *arrangement A at 866 x 400 mm* as a decision. The
> panel outgrew it by being measured instead of declared. Superseded in fact,
> not yet in the map — see `v27-state.md`.

## Sections

| panel | rect mm | tone | holds |
|---|---|---|---|
| PROGRAM | 9, 9 · 573.4 x 127.4 | red chassis | STORE and STORE AS, PRESET LIBRARY, the display and PAGE, MORPH ASSIGN, SPLIT / TRANSP / MST CLK, PROGRAM 1–8 |
| PLUGIN | 590.4, 9 · 457.2 x 127.4 | slate | HOSTED, OUTPUT, PANIC and MIDI |
| PIANO | 9, 144.4 · 339.4 x 134.6 | slate | two layer faders, PIANO SELECT, ACOUSTICS, TIMBRE, KB TOUCH, DYN COMP, OCTAVE |
| SYNTH | 356.4, 144.4 · 691.3 x 134.6 | slate | two layer faders, SYNTH SELECT, the envelope display and its three knobs, FILTER, VOICE, OCTAVE |
| LAYER EFFECTS | 9, 287 · 1038.7 x 75.9 | slate | focus strip, EFFECT 1, EFFECT 2, SPKR / COMP, DELAY, REVERB, EQUALIZER |

Every band is split where its content falls. The effects band is the widest, so
it sets the window; the two above it span the same width with the second panel
of each taking the difference, which is what a chassis edge does.

## The grid

Every space on the panel is a whole multiple of **`GAP` = 1.5 mm**, which is the
gap measured between two caps on the hardware. There are four and no others:

| name | mm | used for |
|---|---|---|
| `TIGHT` | 1.5 | inside a cluster — caps in a row, a part and its legend |
| `SNUG` | 3.0 | a part and something it belongs to — a rocker and its lists |
| `NEAR` | 6.0 | between stacked cells, and inside a pale box |
| `WIDE` | 9.0 | between packed columns, and the panel margin |

Six relationships, and no site picks its own distance: `SECTION_PAD`,
`BLOCK_PAD`, `BLOCK_GAP`, `CONTROL_GAP`, `CLUSTER_GAP`, `LABEL_GAP`.

Four rules hold the layout together beyond the spacings:

- **shared ranks.** The six effect blocks are one shape; their knob pairs share
  a centre line and their ON caps share another. COMP has no type rocker and
  gets a spacer at the rank's height rather than riding two rows high. The four
  PIANO boxes are one shape although STRING RES and 3 are not the same length.
- **flush, not centred.** A centred cell absorbs every width difference into its
  own margins, which produces whitespace and misalignment at the same time. A
  cell declares how it sits when its slot is wider: a knob centres, a lamp
  column does not, because its lamps are the left edge of a line that reads
  rightwards. The one exception is a caption, which centres on the pair it
  names.
- **a lead and a trailing control sit on the box's edges.** `justified()` puts
  the head flush left and the tail flush right — lamp 6.00 mm in on the left,
  stepper 6.00 mm in on the right, in every plate, and MODEL and LIST likewise.
  Packed one after the other they land wherever the list happens to end.
- **a cell is the part, not its legend.** A knob whose word is wider than its
  body was given a cell the width of the word, so the body ended up centred
  inside its own legend and 1.6 mm off the column the lamps above it sat on. The
  legend overhangs instead; the eye lines up bodies, not the boxes nobody sees.
- **a block is laid across, not stacked.** A block with more controls is wider,
  not taller — which is why a Nord's effect band is short and wide.

## Measured sizes

Every one against the Electro's hardware through a named instrument. The
photographs decide arrangement and density; they decide no dimension.

| part | size mm | instrument |
|---|---|---|
| cap, landscape | 24.0 x 13.0 | `button.py`, against the 19 mm keys |
| knob | ⌀ 17.3 | `knob.py`, against a calibrated cap |
| knob, large | ⌀ 24.4 | `master.level`'s own strip — **not yet rendered at size** |
| lamp | ⌀ 3.2 | `led.py` |
| gap between caps | 1.5 | `gen_layout.py`, `cap_gap()` |
| plate colour | linear 0.0853 0.1082 0.1425 | `panel_check.py`, as a ratio against a cap |
| panel grain | 2.1x the cap's | `grain_check.py` |

**Unmeasured and standing on nothing:** the fader body and its slot, the rocker,
the display bezel, the pale sub-panel's colour and its relief, and Nord's red.
Each is listed again in `v24-style-guide.md` with what would settle it.

## The silkscreen, and the one chosen proportion

A Nord's legend is 2.90 mm of cap height against a 24 mm cap — 12.1 %, and
legible because the instrument is 60 cm from your eyes. At 2 px/mm that ratio is
5.8 px in this window and nothing readable exists down there.

So the legend is sized from a legibility target instead: **10 px of cap height
at 1x**, which is 5.00 mm and 1.72x hardware. Panel names are 7.50 mm. This is
the only place on the panel where measured proportion is knowingly left.

It is a **cap height, not an em**: the face's own cap ratio (0.718 for Arial)
converts one to the other. Asking a rasteriser for `5.0 mm` of font gives 3.6 mm
of capital, which is what the panel was silkscreened at until this version.

## Checking it

`tools/layout_check.py` reads the punch list back and sorts every pair of ink
rectangles — parts *and* silkscreen — into four classes:

| class | meaning |
|---|---|
| collision | two ink rectangles intersect |
| crowded | they clear by less than the measured 1.5 mm |
| overflow | a part or legend outside its box, its panel, or the window |
| misaligned | instances of a repeated pattern that disagree |
| orphan | a control on no panel at all |

Current state: **zero in every class, in `base` and in `filled`.** Calibrated
before being believed — against the previous punch list it finds the seven
overlapping program slots, and against a legend and a cap moved on purpose it
finds both. `misaligned` found a 0.08 mm disagreement between four stepper caps
that a by-hand sweep had just declared identical.

## What this version does not answer

- **Ranges and defaults.** There is no parameter spec: the plugin has no
  `AudioProcessorValueTreeState` yet, and `PanelLayout.h` is still the generated
  Electro crop with four knobs in it. The table below is the control list — id,
  class, position, size — and it is authoritative for *placement only*.
- **Four faders have no slot in the faceplate.** Nothing in this project has
  measured a Nord fader, so `panel.py` leaves them out rather than punching a
  guessed width. Positions are placed; the cut waits on a number.
- **Which treatment a group gets is this panel's own rule**, not the hardware's:
  a pale plate is a block you set and leave, a rule is one you reach for while
  playing. Both treatments are real; the assignment is a design decision and is
  not ratified.
- **The printed scale is 3.40 mm of cap height — 6.8 px at 1x**, below the
  legibility floor this panel set for its legends. Deliberate, and an argument
  rather than a measurement.

## Control table

150 controls. Generated — regenerate with `python tools/emit_mockup.py --table`.

### PROGRAM — 24 controls

| id | class | centre mm | size mm | legend |
|---|---|---|---|---|
| `program.store` | button | 30.0, 32.0 | 24.0 x 13.0 | STORE |
| `program.store_as` | button | 32.5, 57.7 | 24.0 x 13.0 | STORE AS |
| `program.select` | knob | 26.6, 85.5 | ⌀ 17.3 | PROGRAM |
| `preset.piano.lamp` | lamp | 140.8, 38.7 | ⌀ 3.2 | — |
| `preset.piano` | button | 140.8, 48.3 | 24.0 x 13.0 | PIANO |
| `preset.synth.lamp` | lamp | 166.3, 38.7 | ⌀ 3.2 | — |
| `preset.synth` | button | 166.3, 48.3 | 24.0 x 13.0 | SYNTH |
| `program.display` | display | 140.1, 100.4 | 168.0 x 54.0 | — |
| `program.prev` | button | 239.1, 79.9 | 24.0 x 13.0 | — |
| `program.next` | button | 239.1, 94.4 | 24.0 x 13.0 | — |
| `morph.wheel` | button | 278.1, 44.7 | 24.0 x 13.0 | WHEEL |
| `morph.at` | button | 303.6, 44.7 | 24.0 x 13.0 | A.T. |
| `morph.ctrlped` | button | 330.5, 44.7 | 24.0 x 13.0 | CTRLPED |
| `split.on` | button | 272.1, 76.3 | 24.0 x 13.0 | SPLIT |
| `transp.on` | button | 297.6, 76.3 | 24.0 x 13.0 | TRANSP |
| `clock.tap` | button | 323.5, 76.3 | 24.0 x 13.0 | MST CLK |
| `program.slot1` | button | 376.9, 43.6 | 24.0 x 13.0 | 1 |
| `program.slot2` | button | 402.4, 43.6 | 24.0 x 13.0 | 2 |
| `program.slot3` | button | 427.9, 43.6 | 24.0 x 13.0 | 3 |
| `program.slot4` | button | 453.4, 43.6 | 24.0 x 13.0 | 4 |
| `program.slot5` | button | 478.9, 43.6 | 24.0 x 13.0 | 5 |
| `program.slot6` | button | 504.4, 43.6 | 24.0 x 13.0 | 6 |
| `program.slot7` | button | 529.9, 43.6 | 24.0 x 13.0 | 7 |
| `program.slot8` | button | 555.4, 43.6 | 24.0 x 13.0 | 8 |

### PLUGIN — 9 controls

| id | class | centre mm | size mm | legend |
|---|---|---|---|---|
| `host.piano` | button | 623.5, 44.7 | 24.0 x 13.0 | PIANO |
| `host.fxa` | button | 649.0, 44.7 | 24.0 x 13.0 | FX A |
| `host.fxb` | button | 623.5, 65.8 | 24.0 x 13.0 | FX B |
| `host.fxc` | button | 649.0, 65.8 | 24.0 x 13.0 | FX C |
| `plugin.output` | knob | 702.5, 52.1 | ⌀ 17.3 | LEVEL |
| `plugin.bypass` | button | 737.8, 44.7 | 24.0 x 13.0 | BYPASS |
| `plugin.size` | button | 737.8, 65.8 | 24.0 x 13.0 | SIZE |
| `plugin.panic` | button | 611.4, 97.5 | 24.0 x 13.0 | PANIC |
| `plugin.midi` | button | 636.9, 97.5 | 24.0 x 13.0 | MIDI |

### PIANO — 33 controls

| id | class | centre mm | size mm | legend |
|---|---|---|---|---|
| `piano.a.level` | fader | 22.5, 191.9 | 9.0 x 62.0 | A |
| `piano.a.level.ladder` | ladder | 32.5, 191.9 | 5.0 x 62.0 | — |
| `piano.a.on` | button | 30.0, 242.1 | 24.0 x 13.0 | ON |
| `piano.b.level` | fader | 55.5, 191.9 | 9.0 x 62.0 | B |
| `piano.b.level.ladder` | ladder | 65.5, 191.9 | 5.0 x 62.0 | — |
| `piano.b.on` | button | 63.0, 242.1 | 24.0 x 13.0 | ON |
| `piano.select` | rocker | 131.6, 183.5 | 11.0 x 22.0 | — |
| `piano.select.grand` | lamp | 121.5, 175.5 | ⌀ 3.2 | GRAND |
| `piano.select.upright` | lamp | 121.5, 183.5 | ⌀ 3.2 | UPRIGHT |
| `piano.select.electric` | lamp | 121.5, 191.5 | ⌀ 3.2 | ELECTRIC |
| `piano.select.digital` | lamp | 141.7, 175.5 | ⌀ 3.2 | DIGITAL |
| `piano.select.clav` | lamp | 141.7, 183.5 | ⌀ 3.2 | CLAV |
| `piano.select.misc` | lamp | 141.7, 191.5 | ⌀ 3.2 | MISC |
| `piano.model` | knob | 98.7, 209.2 | ⌀ 17.3 | MODEL |
| `piano.list` | button | 161.3, 209.2 | 24.0 x 13.0 | LIST |
| `piano.octave.down` | button | 96.0, 243.0 | 24.0 x 13.0 | — |
| `piano.octave.up` | button | 121.5, 243.0 | 24.0 x 13.0 | — |
| `piano.acoustics.soft_rel` | lamp | 195.9, 176.2 | ⌀ 3.2 | SOFT REL |
| `piano.acoustics.string_res` | lamp | 195.9, 184.2 | ⌀ 3.2 | STRING RES |
| `piano.acoustics.ped_noise` | lamp | 195.9, 192.2 | ⌀ 3.2 | PED NOISE |
| `piano.acoustics.select` | button | 249.1, 184.2 | 24.0 x 13.0 | — |
| `piano.timbre.bright` | lamp | 195.9, 222.0 | ⌀ 3.2 | BRIGHT |
| `piano.timbre.mid` | lamp | 195.9, 230.0 | ⌀ 3.2 | MID |
| `piano.timbre.soft` | lamp | 195.9, 238.0 | ⌀ 3.2 | SOFT |
| `piano.timbre.select` | button | 249.1, 230.0 | 24.0 x 13.0 | — |
| `piano.touch.light` | lamp | 283.7, 176.2 | ⌀ 3.2 | LIGHT |
| `piano.touch.med` | lamp | 283.7, 184.2 | ⌀ 3.2 | MED |
| `piano.touch.heavy` | lamp | 283.7, 192.2 | ⌀ 3.2 | HEAVY |
| `piano.touch.select` | button | 321.4, 184.2 | 24.0 x 13.0 | — |
| `piano.dyncomp.1` | lamp | 283.7, 222.0 | ⌀ 3.2 | 1 |
| `piano.dyncomp.2` | lamp | 283.7, 230.0 | ⌀ 3.2 | 2 |
| `piano.dyncomp.3` | lamp | 283.7, 238.0 | ⌀ 3.2 | 3 |
| `piano.dyncomp.select` | button | 321.4, 230.0 | 24.0 x 13.0 | — |

### SYNTH — 28 controls

| id | class | centre mm | size mm | legend |
|---|---|---|---|---|
| `synth.a.level` | fader | 369.9, 191.9 | 9.0 x 62.0 | A |
| `synth.a.level.ladder` | ladder | 379.9, 191.9 | 5.0 x 62.0 | — |
| `synth.a.on` | button | 377.4, 242.1 | 24.0 x 13.0 | ON |
| `synth.b.level` | fader | 402.9, 191.9 | 9.0 x 62.0 | B |
| `synth.b.level.ladder` | ladder | 412.9, 191.9 | 5.0 x 62.0 | — |
| `synth.b.on` | button | 410.4, 242.1 | 24.0 x 13.0 | ON |
| `synth.select` | rocker | 476.1, 183.5 | 11.0 x 22.0 | — |
| `synth.select.strings` | lamp | 466.0, 175.5 | ⌀ 3.2 | STRINGS |
| `synth.select.brass` | lamp | 466.0, 183.5 | ⌀ 3.2 | BRASS |
| `synth.select.pads` | lamp | 466.0, 191.5 | ⌀ 3.2 | PADS |
| `synth.select.voices` | lamp | 486.2, 175.5 | ⌀ 3.2 | VOICES |
| `synth.select.perc` | lamp | 486.2, 183.5 | ⌀ 3.2 | PERC |
| `synth.select.misc` | lamp | 486.2, 191.5 | ⌀ 3.2 | MISC |
| `synth.model` | knob | 446.0, 209.2 | ⌀ 17.3 | MODEL |
| `synth.list` | button | 502.9, 209.2 | 24.0 x 13.0 | LIST |
| `synth.octave.down` | button | 443.4, 243.0 | 24.0 x 13.0 | — |
| `synth.octave.up` | button | 468.9, 243.0 | 24.0 x 13.0 | — |
| `synth.envelope` | display | 599.9, 184.9 | 140.0 x 48.0 | — |
| `synth.attack` | knob | 538.5, 223.6 | ⌀ 17.3 | ATTACK |
| `synth.decay` | knob | 564.8, 223.6 | ⌀ 17.3 | DECAY |
| `synth.release` | knob | 591.1, 223.6 | ⌀ 17.3 | RELEASE |
| `synth.filter.type.lp` | lamp | 686.5, 176.2 | ⌀ 3.2 | LP |
| `synth.filter.type.bp` | lamp | 686.5, 184.2 | ⌀ 3.2 | BP |
| `synth.filter.type.hp` | lamp | 686.5, 192.2 | ⌀ 3.2 | HP |
| `synth.filter.freq` | knob | 736.2, 187.5 | ⌀ 17.3 | FREQ |
| `synth.voice.mono` | lamp | 686.5, 233.7 | ⌀ 3.2 | MONO |
| `synth.voice.legato` | lamp | 686.5, 241.7 | ⌀ 3.2 | LEGATO |
| `synth.glide` | knob | 736.2, 245.0 | ⌀ 17.3 | GLIDE |

### LAYER EFFECTS — 56 controls

| id | class | centre mm | size mm | legend |
|---|---|---|---|---|
| `fx.focus.piano` | button | 36.0, 325.4 | 24.0 x 13.0 | PIANO |
| `fx.focus.synth` | button | 61.5, 325.4 | 24.0 x 13.0 | SYNTH |
| `fx.all_off` | button | 87.0, 325.4 | 24.0 x 13.0 | ALL OFF |
| `fx1.amount` | knob | 134.3, 329.0 | ⌀ 17.3 | RATE |
| `fx1.type` | rocker | 189.0, 331.5 | 11.0 x 22.0 | — |
| `fx1.type.trem_1` | lamp | 178.9, 323.5 | ⌀ 3.2 | TREM 1 |
| `fx1.type.trem_2` | lamp | 178.9, 331.5 | ⌀ 3.2 | TREM 2 |
| `fx1.type.pan_1` | lamp | 178.9, 339.5 | ⌀ 3.2 | PAN 1 |
| `fx1.type.pan_2` | lamp | 199.1, 323.5 | ⌀ 3.2 | PAN 2 |
| `fx1.type.wah` | lamp | 199.1, 331.5 | ⌀ 3.2 | WAH |
| `fx1.type.rm` | lamp | 199.1, 339.5 | ⌀ 3.2 | RM |
| `fx1.on.lamp` | lamp | 241.2, 320.9 | ⌀ 3.2 | — |
| `fx1.on` | button | 241.2, 330.5 | 24.0 x 13.0 | ON |
| `fx2.amount` | knob | 285.6, 329.0 | ⌀ 17.3 | AMOUNT |
| `fx2.type` | rocker | 340.8, 331.5 | 11.0 x 22.0 | — |
| `fx2.type.phas_1` | lamp | 330.7, 323.5 | ⌀ 3.2 | PHAS 1 |
| `fx2.type.phas_2` | lamp | 330.7, 331.5 | ⌀ 3.2 | PHAS 2 |
| `fx2.type.flang` | lamp | 330.7, 339.5 | ⌀ 3.2 | FLANG |
| `fx2.type.chor_1` | lamp | 350.9, 323.5 | ⌀ 3.2 | CHOR 1 |
| `fx2.type.chor_2` | lamp | 350.9, 331.5 | ⌀ 3.2 | CHOR 2 |
| `fx2.type.vibe` | lamp | 350.9, 339.5 | ⌀ 3.2 | VIBE |
| `fx2.on.lamp` | lamp | 393.7, 320.9 | ⌀ 3.2 | — |
| `fx2.on` | button | 393.7, 330.5 | 24.0 x 13.0 | ON |
| `spkr.amount` | knob | 438.1, 329.0 | ⌀ 17.3 | DRIVE |
| `spkr.type` | rocker | 495.6, 331.5 | 11.0 x 22.0 | — |
| `spkr.type.small` | lamp | 485.5, 323.5 | ⌀ 3.2 | SMALL |
| `spkr.type.jc` | lamp | 485.5, 331.5 | ⌀ 3.2 | JC |
| `spkr.type.twin` | lamp | 485.5, 339.5 | ⌀ 3.2 | TWIN |
| `spkr.type.rotary` | lamp | 505.7, 323.5 | ⌀ 3.2 | ROTARY |
| `spkr.type.comp_1` | lamp | 505.7, 331.5 | ⌀ 3.2 | COMP 1 |
| `spkr.type.comp_2` | lamp | 505.7, 339.5 | ⌀ 3.2 | COMP 2 |
| `spkr.on.lamp` | lamp | 550.8, 320.9 | ⌀ 3.2 | — |
| `spkr.on` | button | 550.8, 330.5 | 24.0 x 13.0 | ON |
| `delay.tempo.lamp` | lamp | 592.8, 320.9 | ⌀ 3.2 | — |
| `delay.tempo` | button | 592.8, 330.5 | 24.0 x 13.0 | TEMPO |
| `delay.feedback.lamp` | lamp | 626.3, 320.9 | ⌀ 3.2 | — |
| `delay.feedback` | button | 626.3, 330.5 | 24.0 x 13.0 | FEEDBACK |
| `delay.mix` | knob | 662.2, 329.0 | ⌀ 17.3 | DRY / WET |
| `delay.on.lamp` | lamp | 694.5, 320.9 | ⌀ 3.2 | — |
| `delay.on` | button | 694.5, 330.5 | 24.0 x 13.0 | ON |
| `reverb.amount` | knob | 738.8, 329.0 | ⌀ 17.3 | DRY / WET |
| `reverb.type` | rocker | 795.0, 331.5 | 11.0 x 22.0 | — |
| `reverb.type.room_1` | lamp | 784.9, 323.5 | ⌀ 3.2 | ROOM 1 |
| `reverb.type.room_2` | lamp | 784.9, 331.5 | ⌀ 3.2 | ROOM 2 |
| `reverb.type.stage` | lamp | 784.9, 339.5 | ⌀ 3.2 | STAGE |
| `reverb.type.hall` | lamp | 805.1, 323.5 | ⌀ 3.2 | HALL |
| `reverb.type.cath` | lamp | 805.1, 331.5 | ⌀ 3.2 | CATH |
| `reverb.type.spring` | lamp | 805.1, 339.5 | ⌀ 3.2 | SPRING |
| `reverb.on.lamp` | lamp | 848.9, 320.9 | ⌀ 3.2 | — |
| `reverb.on` | button | 848.9, 330.5 | 24.0 x 13.0 | ON |
| `eq.bass` | knob | 893.3, 329.0 | ⌀ 17.3 | BASS |
| `eq.freq` | knob | 924.9, 329.0 | ⌀ 17.3 | FREQ |
| `eq.gain` | knob | 956.6, 329.0 | ⌀ 17.3 | GAIN |
| `eq.treble` | knob | 988.3, 329.0 | ⌀ 17.3 | TREBLE |
| `eq.on.lamp` | lamp | 1020.7, 320.9 | ⌀ 3.2 | — |
| `eq.on` | button | 1020.7, 330.5 | 24.0 x 13.0 | ON |
