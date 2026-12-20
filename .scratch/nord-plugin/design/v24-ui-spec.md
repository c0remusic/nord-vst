# v24 — panel specification

Supersedes `v23-ui-spec.md`, which composed the Electro 6's vocabulary. The
reference is the **Nord Stage 4**, on four panel photographs supplied by the
user on 2026-08-17; what they decide and what they do not is set out in
`v24-stage4-reference.md`.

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
| panel | 866 x 400 mm, 2.17 : 1 |
| window at 1x | **1732 x 800 px**, 2 px/mm |
| assets | rendered at 2x, as they already are |
| arrangement | A — PROGRAM and PLUGIN across the top, PIANO and SYNTH beneath, LAYER EFFECTS full width |

The size follows from the content rather than being chosen: every panel is
sized on what it holds. An earlier draft fixed the band heights first and every
box then hung out of its panel.

## Sections

| panel | rect mm | tone | holds |
|---|---|---|---|
| PROGRAM | 9, 9 → 529, 115 | red chassis | STORE and STORE AS, PRESET LIBRARY, the display and PAGE, MORPH ASSIGN, SPLIT / TRANSP / MST CLK, PROGRAM 1–8 |
| PLUGIN | 537, 9 → 857, 115 | slate | HOSTED, OUTPUT, PANIC and MIDI |
| PIANO | 9, 123 → 429, 253 | slate | two layer faders, PIANO SELECT, ACOUSTICS, TIMBRE, KB TOUCH, DYN COMP, OCTAVE |
| SYNTH | 437, 123 → 857, 253 | slate | two layer faders, SYNTH SELECT, the envelope display and its three knobs, FILTER, VOICE, OCTAVE |
| LAYER EFFECTS | 9, 261 → 857, 391 | slate | focus column, MOD 1, MOD 2, AMP SIM / EQ, DELAY, COMP, REVERB |

Band A is split 520 / 320 rather than evenly: PROGRAM carries 202.5 mm of
program caps in one row and PLUGIN carries two small boxes.

## The grid

Every space on the panel is a whole multiple of **`GAP` = 1.5 mm**, which is the
gap measured between two caps on the hardware. There are four and no others:

| name | mm | used for |
|---|---|---|
| `TIGHT` | 1.5 | inside a cluster — caps in a row, a part and its legend |
| `SNUG` | 3.0 | a part and something it belongs to — a rocker and its lists |
| `NEAR` | 6.0 | between stacked cells, and inside a pale box |
| `WIDE` | 9.0 | between packed columns, and the panel margin |

Two rules hold the layout together beyond the spacings:

- **shared ranks.** The six effect blocks are one shape; their knob pairs share
  a centre line and their ON caps share another. COMP has no type rocker and
  gets a spacer at the rank's height rather than riding two rows high. The four
  PIANO boxes are one shape although STRING RES and 3 are not the same length.
- **bands fill.** Slack goes into the boxes, never into the gutters, because
  the gutters are the grid.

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
| orphan | a control on no panel at all |

Current state: **306 rectangles, zero in every class.** Calibrated before being
believed — against the previous punch list it finds the seven overlapping
program slots, and against a legend and a cap moved on purpose it finds both.

## What this version does not answer

- **Ranges and defaults.** There is no parameter spec: the plugin has no
  `AudioProcessorValueTreeState` yet, and `PanelLayout.h` is still the generated
  Electro crop with four knobs in it. The table below is the control list — id,
  class, position, size — and it is authoritative for *placement only*.
- **Four faders have no slot in the faceplate.** Nothing in this project has
  measured a Nord fader, so `panel.py` leaves them out rather than punching a
  guessed width. Positions are placed; the cut waits on a number.
- **The pale sub-panel boxes are paint here and geometry on the Stage.** They
  stand proud of the slate with their own edge catching the key. Nineteen of
  them, and the relief is unmeasured.

## Control table

150 controls. Generated — regenerate with `python tools/emit_mockup.py --table`.

### PROGRAM — 24 controls

| id | class | centre mm | size mm | legend |
|---|---|---|---|---|
| `program.store` | button | 36.0, 29.0 | 24.0 x 13.0 | STORE |
| `program.store_as` | button | 36.0, 54.7 | 24.0 x 13.0 | STORE AS |
| `program.select` | knob | 36.0, 82.5 | ⌀ 17.3 | PROGRAM |
| `preset.piano.lamp` | lamp | 115.8, 33.8 | ⌀ 3.2 | — |
| `preset.piano` | button | 115.8, 43.4 | 24.0 x 13.0 | PIANO |
| `preset.synth.lamp` | lamp | 141.2, 33.8 | ⌀ 3.2 | — |
| `preset.synth` | button | 141.2, 43.4 | 24.0 x 13.0 | SYNTH |
| `program.display` | display | 115.0, 85.6 | 104.0 x 34.0 | — |
| `program.prev` | button | 182.0, 75.0 | 24.0 x 13.0 | — |
| `program.next` | button | 182.0, 89.5 | 24.0 x 13.0 | — |
| `morph.wheel` | button | 221.4, 38.8 | 24.0 x 13.0 | WHEEL |
| `morph.at` | button | 247.3, 38.8 | 24.0 x 13.0 | A.T. |
| `morph.ctrlped` | button | 277.0, 38.7 | 24.0 x 13.0 | CTRLPED |
| `split.on` | button | 220.4, 70.3 | 24.0 x 13.0 | SPLIT |
| `transp.on` | button | 248.0, 70.3 | 24.0 x 13.0 | TRANSP |
| `clock.tap` | button | 278.8, 70.3 | 24.0 x 13.0 | MST CLK |
| `program.slot1` | button | 326.3, 38.7 | 24.0 x 13.0 | 1 |
| `program.slot2` | button | 351.8, 38.7 | 24.0 x 13.0 | 2 |
| `program.slot3` | button | 377.3, 38.7 | 24.0 x 13.0 | 3 |
| `program.slot4` | button | 402.8, 38.7 | 24.0 x 13.0 | 4 |
| `program.slot5` | button | 428.3, 38.7 | 24.0 x 13.0 | 5 |
| `program.slot6` | button | 453.8, 38.7 | 24.0 x 13.0 | 6 |
| `program.slot7` | button | 479.3, 38.8 | 24.0 x 13.0 | 7 |
| `program.slot8` | button | 504.8, 38.7 | 24.0 x 13.0 | 8 |

### PLUGIN — 9 controls

| id | class | centre mm | size mm | legend |
|---|---|---|---|---|
| `host.piano` | button | 606.5, 38.7 | 24.0 x 13.0 | PIANO |
| `host.fxa` | button | 632.0, 38.8 | 24.0 x 13.0 | FX A |
| `host.fxb` | button | 606.5, 59.9 | 24.0 x 13.0 | FX B |
| `host.fxc` | button | 632.0, 59.8 | 24.0 x 13.0 | FX C |
| `plugin.output` | knob | 756.3, 49.3 | ⌀ 17.3 | LEVEL |
| `plugin.bypass` | button | 790.1, 38.7 | 24.0 x 13.0 | BYPASS |
| `plugin.size` | button | 790.1, 59.8 | 24.0 x 13.0 | SIZE |
| `plugin.panic` | button | 558.0, 91.5 | 24.0 x 13.0 | PANIC |
| `plugin.midi` | button | 583.5, 91.6 | 24.0 x 13.0 | MIDI |

### PIANO — 33 controls

| id | class | centre mm | size mm | legend |
|---|---|---|---|---|
| `piano.a.level` | fader | 26.0, 167.5 | 9.0 x 62.0 | A |
| `piano.a.level.ladder` | ladder | 36.0, 167.5 | 5.0 x 62.0 | — |
| `piano.a.on` | button | 30.0, 217.5 | 24.0 x 13.0 | ON |
| `piano.b.level` | fader | 59.0, 167.5 | 9.0 x 62.0 | B |
| `piano.b.level.ladder` | ladder | 69.0, 167.5 | 5.0 x 62.0 | — |
| `piano.b.on` | button | 63.0, 217.5 | 24.0 x 13.0 | ON |
| `piano.select` | rocker | 137.7, 157.2 | 11.0 x 22.0 | — |
| `piano.select.grand` | lamp | 127.6, 149.2 | ⌀ 3.2 | GRAND |
| `piano.select.upright` | lamp | 127.6, 157.2 | ⌀ 3.2 | UPRIGHT |
| `piano.select.electric` | lamp | 127.6, 165.2 | ⌀ 3.2 | ELECTRIC |
| `piano.select.digital` | lamp | 147.8, 149.2 | ⌀ 3.2 | DIGITAL |
| `piano.select.clav` | lamp | 147.8, 157.2 | ⌀ 3.2 | CLAV |
| `piano.select.misc` | lamp | 147.8, 165.2 | ⌀ 3.2 | MISC |
| `piano.model` | knob | 117.5, 182.8 | ⌀ 17.3 | MODEL |
| `piano.list` | button | 150.9, 182.8 | 24.0 x 13.0 | LIST |
| `piano.octave.down` | button | 121.2, 216.6 | 24.0 x 13.0 | — |
| `piano.octave.up` | button | 146.7, 216.6 | 24.0 x 13.0 | — |
| `piano.acoustics.soft_rel` | lamp | 200.6, 148.8 | ⌀ 3.2 | SOFT REL |
| `piano.acoustics.string_res` | lamp | 200.6, 156.8 | ⌀ 3.2 | STRING RES |
| `piano.acoustics.ped_noise` | lamp | 200.6, 164.8 | ⌀ 3.2 | PED NOISE |
| `piano.acoustics.select` | button | 268.8, 153.4 | 24.0 x 13.0 | SELECT |
| `piano.timbre.bright` | lamp | 208.7, 191.4 | ⌀ 3.2 | BRIGHT |
| `piano.timbre.mid` | lamp | 208.7, 199.3 | ⌀ 3.2 | MID |
| `piano.timbre.soft` | lamp | 208.7, 207.4 | ⌀ 3.2 | SOFT |
| `piano.timbre.select` | button | 260.7, 196.1 | 24.0 x 13.0 | SELECT |
| `piano.touch.light` | lamp | 314.5, 148.8 | ⌀ 3.2 | LIGHT |
| `piano.touch.med` | lamp | 314.5, 156.7 | ⌀ 3.2 | MED |
| `piano.touch.heavy` | lamp | 314.5, 164.7 | ⌀ 3.2 | HEAVY |
| `piano.touch.select` | button | 363.8, 153.4 | 24.0 x 13.0 | SELECT |
| `piano.dyncomp.1` | lamp | 324.3, 191.5 | ⌀ 3.2 | 1 |
| `piano.dyncomp.2` | lamp | 324.3, 199.5 | ⌀ 3.2 | 2 |
| `piano.dyncomp.3` | lamp | 324.3, 207.6 | ⌀ 3.2 | 3 |
| `piano.dyncomp.select` | button | 353.9, 196.2 | 24.0 x 13.0 | SELECT |

### SYNTH — 28 controls

| id | class | centre mm | size mm | legend |
|---|---|---|---|---|
| `synth.a.level` | fader | 454.0, 167.5 | 9.0 x 62.0 | A |
| `synth.a.level.ladder` | ladder | 464.0, 167.5 | 5.0 x 62.0 | — |
| `synth.a.on` | button | 458.0, 217.5 | 24.0 x 13.0 | ON |
| `synth.b.level` | fader | 487.0, 167.5 | 9.0 x 62.0 | B |
| `synth.b.level.ladder` | ladder | 497.0, 167.5 | 5.0 x 62.0 | — |
| `synth.b.on` | button | 491.0, 217.5 | 24.0 x 13.0 | ON |
| `synth.select` | rocker | 562.2, 157.2 | 11.0 x 22.0 | — |
| `synth.select.strings` | lamp | 552.1, 149.2 | ⌀ 3.2 | STRINGS |
| `synth.select.brass` | lamp | 552.1, 157.2 | ⌀ 3.2 | BRASS |
| `synth.select.pads` | lamp | 552.1, 165.2 | ⌀ 3.2 | PADS |
| `synth.select.voices` | lamp | 572.3, 149.2 | ⌀ 3.2 | VOICES |
| `synth.select.perc` | lamp | 572.3, 157.2 | ⌀ 3.2 | PERC |
| `synth.select.misc` | lamp | 572.3, 165.2 | ⌀ 3.2 | MISC |
| `synth.model` | knob | 543.4, 182.8 | ⌀ 17.3 | MODEL |
| `synth.list` | button | 576.7, 182.8 | 24.0 x 13.0 | LIST |
| `synth.octave.down` | button | 547.1, 216.6 | 24.0 x 13.0 | — |
| `synth.octave.up` | button | 572.6, 216.6 | 24.0 x 13.0 | — |
| `synth.envelope` | display | 662.7, 153.5 | 92.0 x 34.0 | — |
| `synth.attack` | knob | 631.6, 185.2 | ⌀ 17.3 | ATTACK |
| `synth.decay` | knob | 660.4, 185.2 | ⌀ 17.3 | DECAY |
| `synth.release` | knob | 691.5, 185.2 | ⌀ 17.3 | RELEASE |
| `synth.filter.type.lp` | lamp | 735.4, 150.1 | ⌀ 3.2 | LP |
| `synth.filter.type.bp` | lamp | 735.4, 158.1 | ⌀ 3.2 | BP |
| `synth.filter.type.hp` | lamp | 735.4, 166.1 | ⌀ 3.2 | HP |
| `synth.filter.freq` | knob | 766.8, 154.7 | ⌀ 17.3 | FREQ |
| `synth.voice.mono` | lamp | 725.3, 199.9 | ⌀ 3.2 | MONO |
| `synth.voice.legato` | lamp | 725.3, 207.9 | ⌀ 3.2 | LEGATO |
| `synth.glide` | knob | 776.1, 200.6 | ⌀ 17.3 | GLIDE |

### LAYER EFFECTS — 56 controls

| id | class | centre mm | size mm | legend |
|---|---|---|---|---|
| `fx.focus.piano` | button | 32.1, 281.0 | 24.0 x 13.0 | PIANO |
| `fx.focus.synth` | button | 32.1, 302.2 | 24.0 x 13.0 | SYNTH |
| `fx.all_off` | button | 32.1, 323.3 | 24.0 x 13.0 | ALL OFF |
| `fx1.a` | knob | 102.2, 292.9 | ⌀ 17.3 | RATE |
| `fx1.b` | knob | 129.6, 292.8 | ⌀ 17.3 | AMOUNT |
| `fx1.type` | rocker | 117.9, 325.1 | 11.0 x 22.0 | — |
| `fx1.type.rm` | lamp | 107.8, 317.1 | ⌀ 3.2 | RM |
| `fx1.type.trem` | lamp | 107.8, 325.1 | ⌀ 3.2 | TREM |
| `fx1.type.a_pan` | lamp | 107.8, 333.1 | ⌀ 3.2 | A-PAN |
| `fx1.type.a_wah` | lamp | 128.0, 317.1 | ⌀ 3.2 | A-WAH |
| `fx1.type.wah` | lamp | 128.0, 325.1 | ⌀ 3.2 | WAH |
| `fx1.type.pump` | lamp | 128.0, 333.1 | ⌀ 3.2 | PUMP |
| `fx1.on` | button | 118.8, 348.6 | 24.0 x 13.0 | ON |
| `fx2.a` | knob | 235.4, 292.9 | ⌀ 17.3 | RATE |
| `fx2.b` | knob | 262.8, 292.8 | ⌀ 17.3 | AMOUNT |
| `fx2.type` | rocker | 255.4, 325.1 | 11.0 x 22.0 | — |
| `fx2.type.chor` | lamp | 245.3, 317.1 | ⌀ 3.2 | CHOR |
| `fx2.type.flang` | lamp | 245.3, 325.1 | ⌀ 3.2 | FLANG |
| `fx2.type.phas` | lamp | 245.3, 333.1 | ⌀ 3.2 | PHAS |
| `fx2.type.vibe` | lamp | 265.5, 317.1 | ⌀ 3.2 | VIBE |
| `fx2.type.ens` | lamp | 265.5, 325.1 | ⌀ 3.2 | ENS |
| `fx2.type.spin` | lamp | 265.5, 333.1 | ⌀ 3.2 | SPIN |
| `fx2.on` | button | 252.0, 348.6 | 24.0 x 13.0 | ON |
| `amp.a` | knob | 374.3, 293.3 | ⌀ 17.3 | DRIVE |
| `amp.b` | knob | 397.2, 293.2 | ⌀ 17.3 | BASS |
| `amp.type` | rocker | 382.0, 325.6 | 11.0 x 22.0 | — |
| `amp.type.small` | lamp | 371.9, 317.6 | ⌀ 3.2 | SMALL |
| `amp.type.jc` | lamp | 371.9, 325.6 | ⌀ 3.2 | JC |
| `amp.type.twin` | lamp | 371.9, 333.6 | ⌀ 3.2 | TWIN |
| `amp.type.lp` | lamp | 392.1, 317.6 | ⌀ 3.2 | LP |
| `amp.type.hp` | lamp | 392.1, 325.6 | ⌀ 3.2 | HP |
| `amp.type.rotary` | lamp | 392.1, 333.6 | ⌀ 3.2 | ROTARY |
| `amp.on` | button | 385.1, 349.1 | 24.0 x 13.0 | ON |
| `delay.a` | knob | 497.9, 292.6 | ⌀ 17.3 | TEMPO |
| `delay.b` | knob | 532.1, 292.6 | ⌀ 17.3 | FEEDBACK |
| `delay.type` | rocker | 516.6, 325.0 | 11.0 x 22.0 | — |
| `delay.type.chor` | lamp | 506.5, 317.0 | ⌀ 3.2 | CHOR |
| `delay.type.vibe` | lamp | 506.5, 325.0 | ⌀ 3.2 | VIBE |
| `delay.type.ens` | lamp | 506.5, 333.0 | ⌀ 3.2 | ENS |
| `delay.type.flam` | lamp | 526.7, 317.0 | ⌀ 3.2 | FLAM |
| `delay.type.space` | lamp | 526.7, 325.0 | ⌀ 3.2 | SPACE |
| `delay.type.ping` | lamp | 526.7, 333.0 | ⌀ 3.2 | PING |
| `delay.on` | button | 518.2, 348.5 | 24.0 x 13.0 | ON |
| `comp.a` | knob | 631.8, 292.8 | ⌀ 17.3 | AMOUNT |
| `comp.b` | knob | 667.9, 292.9 | ⌀ 17.3 | DRY / WET |
| `comp.on` | button | 651.3, 348.6 | 24.0 x 13.0 | ON |
| `reverb.a` | knob | 767.8, 292.7 | ⌀ 17.3 | DRY / WET |
| `reverb.b` | knob | 803.9, 292.6 | ⌀ 17.3 | AMOUNT |
| `reverb.type` | rocker | 786.0, 325.0 | 11.0 x 22.0 | — |
| `reverb.type.room` | lamp | 775.9, 317.0 | ⌀ 3.2 | ROOM |
| `reverb.type.booth` | lamp | 775.9, 325.0 | ⌀ 3.2 | BOOTH |
| `reverb.type.spring` | lamp | 775.9, 333.0 | ⌀ 3.2 | SPRING |
| `reverb.type.stage` | lamp | 796.1, 317.0 | ⌀ 3.2 | STAGE |
| `reverb.type.hall` | lamp | 796.1, 325.0 | ⌀ 3.2 | HALL |
| `reverb.type.cath` | lamp | 796.1, 333.0 | ⌀ 3.2 | CATH |
| `reverb.on` | button | 784.4, 348.5 | 24.0 x 13.0 | ON |
