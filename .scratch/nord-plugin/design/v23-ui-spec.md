# v23 — panel specification, composed rather than copied

The first twenty-two versions were look-dev: what a cap, a knob, a lamp and a
faceplate are made of. This is the first version that says **what is on the
panel**, and it exists because the answer had been assumed rather than decided.

## What this replaces

The faceplate built on 2026-08-17 punched the Nord Electro 6's own layout, 33
buttons and 16 knobs lifted from the manual's artwork. That is Clavia's panel,
not this plugin's: it carries POWER ON/OFF, PANIC, MIDI, SYSTEM, SOUND, PROG
INIT and ORGANIZE, which are hardware functions, and it carries the `O P S`
SOURCE switches, **which this project decided against on 2026-08-15**. That
revision took the effects from the Stage — one full chain per layer — precisely
so a unit does not have to choose which engine it processes. Reproducing the
Electro crop contradicts a decision already in the map.

What survives is everything measured and nothing copied: the plate's colour, its
grain, the scaled rig, `panel.py`, which punches whatever list it is given, and
the extracted artwork — now demoted from *layout* to **metric source**. What it
is authoritative about is Nord's own dimensions, and those are what keep a
composed panel credible:

| metric | value | from |
|---|---|---|
| cap | 24.0 x 13.0 mm | `button.py`, against the 19 mm keys |
| knob | 17.3 mm | `knob.py`, against a calibrated cap |
| lamp | 3.2 mm | `led.py` |
| tightest gap between caps | 1.5 mm | `gen_layout.py`, `cap_gap()` |
| silkscreen cap height | 2.90 mm | `extract_legends.py` |
| plate | linear 0.0853 0.1082 0.1425 | `panel_check.py`, nine boxes, five photographs |

Vocabulary from Nord, content from this plugin. That is the acceptance criterion
— *ressemble à un vrai synthé hardware Nord* — met without the panel being a
tracing.

## The instrument, as decided 2026-08-17

**Two layer slots, A and B. Each is assignable to either engine**, so two
pianos, two samples, or one of each. Both sound at once and both keep their own
effects chain, which is what the Stage topology in `docs/effects-spec.md` is for.

**The panel shows one slot at a time, and the mixer shows both.** This is the
one structural decision here that was not stated in the answers, and it is what
keeps the panel readable: two slots edited side by side would double every
section, and a Nord Stage does not do that either — its Layer buttons re-point
the panel while the faders stay live for balancing. Editing is switched;
balancing is not.

**Reverb stays global**, the sole exception, as the manual is explicit about and
`docs/effects-spec.md` records.

**The piano content is still unsolved.** Ticket 04 closed the Nord route for want
of hardware; the section is kept and fed otherwise, and finding workstation
patches of equivalent quality is open work rather than a settled input.

## Sections

    ┌────────────────────────────────────────────────────────────────────┐
    │  PROGRAM            LAYER          MIXER              MASTER       │
    ├────────────────────────────────────────────────────────────────────┤
    │  ENGINE  ·  PIANO block / SAMPLE block   (of the selected layer)   │
    ├────────────────────────────────────────────────────────────────────┤
    │  EFFECT 1 · EFFECT 2 · SPKR/COMP · DELAY · EQUALIZER   (per layer) │
    │                                              REVERB     (global)   │
    └────────────────────────────────────────────────────────────────────┘

## Control table

Types: **K** knob (17.3 mm), **B** button (24 x 13 mm), **Bv** button turned,
**L** lamp (3.2 mm), **D** display. Scope says whether the control edits the
selected layer or the instrument.

### Program and global

| control | type | scope | range | default | notes |
|---|---|---|---|---|---|
| `program.display` | D | global | — | — | current program name |
| `program.prev` | B | global | — | — | PAGE ◀ |
| `program.next` | B | global | — | — | PAGE ▶ |
| `program.store` | B | global | — | — | red cap, the one that overwrites |
| `program.list` | B | global | — | — | opens the browser |
| `layer.select` | B + 2 L | global | A / B | A | which slot the panel edits |
| `mixer.a` | K | global | 0 .. 1 | 0.8 | layer A level, always live |
| `mixer.b` | K | global | 0 .. 1 | 0.8 | layer B level, always live |
| `master.level` | K large | global | 0 .. 1 | 0.8 | 24.4 mm class, no strip yet |

Dropped from the Electro and stated so: POWER ON/OFF, PANIC, MIDI, SYSTEM,
SOUND, PROG INIT, ORGANIZE, LIVE MODE. A plugin's host owns all of them.

### Engine, per layer

| control | type | scope | range | default | notes |
|---|---|---|---|---|---|
| `engine.type` | B + 2 L | layer | Piano / Sample | Piano | which block below is live |
| `engine.sound` | B | layer | — | — | opens the sound list |
| `engine.octave.up` | B | layer | −2 .. +2 | 0 | shared pair |
| `engine.octave.down` | B | layer | — | — | |

**Piano block** — live when the layer's engine is Piano.

| control | type | scope | range | default | notes |
|---|---|---|---|---|---|
| `piano.type` | B + 4 L | layer | Grand / Upright / EP / Clav | Grand | depends on the library eventually chosen |
| `piano.dynamics` | B + 3 L | layer | 1 .. 3 | 1 | velocity curve |
| `piano.timbre` | B + 3 L | layer | soft / mid / bright | mid | |
| `piano.string_res` | B + L | layer | on / off | on | |
| `piano.soft_release` | B + L | layer | on / off | off | |

**Sample block** — live when the layer's engine is Sample.

| control | type | scope | range | default | notes |
|---|---|---|---|---|---|
| `sample.attack` | K | layer | 0 .. 1 | 0 | |
| `sample.decay` | K | layer | 0 .. 1 | 0.5 | DECAY / RELEASE, mode by `sample.sustain` |
| `sample.filter` | K | layer | 0 .. 1 | 1 | |
| `sample.sustain` | B + L | layer | on / off | on | switches decay's meaning |

### Effects, per layer

Chain order from `docs/effects-spec.md`, which reads it off Nord's own panel and
flags it as an inference rather than a stated fact:

    EFFECT 1 → EFFECT 2 → SPKR/COMP → DELAY → REVERB      EQUALIZER

| control | type | scope | range | default | notes |
|---|---|---|---|---|---|
| `fx1.on` | B + L | layer | on / off | off | |
| `fx1.type` | B + 6 L | layer | TREM1 TREM2 PAN1 PAN2 WAH RM | TREM1 | 1+2 lit is the third intensity |
| `fx1.rate` | K | layer | 0 .. 1 | 0.5 | RM has rate only, amount fixed |
| `fx2.on` | B + L | layer | on / off | off | |
| `fx2.type` | B + 6 L | layer | FLANG PHAS1 PHAS2 CHOR1 CHOR2 VIBE | CHOR1 | |
| `fx2.rate` | K | layer | 0 .. 1 | 0.5 | |
| `amp.on` | B + L | layer | on / off | off | |
| `amp.type` | B + 4 L | layer | TWIN JC SMALL COMP | TWIN | SPKR/COMP is one unit |
| `amp.drive` | K | layer | 0 .. 1 | 0.3 | rotary drive follows input level |
| `delay.on` | B + L | layer | on / off | off | |
| `delay.tap` | B | layer | — | — | TEMPO TAP / SET |
| `delay.feedback` | B + 4 L | layer | 1 .. 4 | 2 | four positions, not continuous |
| `delay.mix` | K | layer | dry .. wet | 0.25 | |
| `eq.bass` | K | layer | −15 .. +15 dB | 0 | |
| `eq.freq` | K | layer | 200 Hz .. 8 kHz | 1 kHz | the sweepable mid |
| `eq.gain` | K | layer | −15 .. +15 dB | 0 | |
| `eq.treble` | K | layer | −15 .. +15 dB | 0 | |
| `eq.on` | B + L | layer | on / off | off | |

### Reverb, global

| control | type | scope | range | default | notes |
|---|---|---|---|---|---|
| `reverb.on` | B + L | global | on / off | on | |
| `reverb.type` | B + 3 L | global | ROOM STAGE HALL | STAGE | |
| `reverb.bright` | B + L | global | on / off | off | |
| `reverb.mix` | K | global | dry .. wet | 0.2 | |

## Count and window

| | knobs | buttons | lamps |
|---|---|---|---|
| program and global | 3 + 1 large | 5 | 2 |
| engine | — | 4 | 2 |
| piano block | — | 5 | 12 |
| sample block | 3 | 1 | 1 |
| effects | 7 | 8 | 24 |
| reverb | 1 | 3 | 5 |
| **total** | **15** | **26** | **46** |

Against the Electro crop's 16 knobs, 33 buttons and 63 lamps: the same density,
a fifth fewer parts, and every one of them doing something this plugin has.

The window follows from Nord's metrics rather than being chosen. At the measured
1.5 mm between caps and the section gutters the artwork uses, 26 buttons and 15
knobs in three bands land near **2.2 : 1**, against the Electro crop's 2.60 — a
little squarer, because the organ's long run of drawbar controls is not there to
stretch it. The number is a prediction, and the layout pass is what settles it.

## Open

- **What the Piano block's `piano.type` actually selects.** No content decision
  has been taken and Nord's own is unreachable. Everything above is written so
  the block survives whatever library answers it.
- **Whether the mixer is knobs or faders.** Faders are the last control class
  still drawn as an outline, so a fader here costs a render pass.
- **`master.level` has no filmstrip.** It is the 24.4 mm class and currently the
  17.3 mm strip scaled up.
- **Silkscreen tone.** Both the baked and the live legend variants used an ink
  albedo of 0.75, which is not measured and reads washed against the hardware.
  It applies to whichever variant is chosen, so it is a measurement to take
  rather than a variant to pick.
