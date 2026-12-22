# Effects section — target specification

Source: **Nord Stage 4 User Manual v1.6X Edition N**, chapter 9 *Layer
Effects*, pages 48–53, read in full. Local copy:
`content/manuals/Nord Stage 4 User Manual v1.6X Edition N.pdf`. Published at
<https://www.nordkeyboards.com/products/nord-stage-4/downloads/>.

Rewritten 2026-11-26 (ticket *Record the spec override*,
`.scratch/stage4-3d/issues/06-record-spec-override.md`). The previous text read
the **Nord Electro 6** manual: one knob per unit, a SOURCE assignment, FEEDBACK
as a four-position button, SPKR/COMP merged, WAH and VIBE removed by ticket 12.
The user ruled on 2026-08-20 that the panel reproduces the Stage 4 in function
as well as form, so that text no longer described the instrument. It is in git
history.

**Where the sound comes from is not this document's subject.** The old text
argued for mapping each unit onto a hosted plugin the user owned. That was
reversed twice: ADR 0001 (2026-08-26) ports open-source DSP into the plugin,
and ADR 0002 (2026-11-25) takes the Stage 4 firmware routine as the source
where nd-matrix-1 has ported one. The per-effect state is ticket 21,
`.scratch/nord-plugin/issues/21-port-tous-les-effets.md`. The plugin host was
removed on 2026-11-26.

**The parameter laws are not here either.** How a 0–127 value becomes a DSP
word is in the `.ns4p` field model (ticket 06,
`.scratch/nord-plugin/issues/06-effects-parameter-model-from-ns4p.md`) and in
each nd-matrix-1 port. This document says which controls exist and what the
manual says they do.

## Topology

**Every layer has its own complete chain.** The two Organ layers share one.
The hardware therefore runs six instances of each unit per program. In this
project the Organ section is out of scope, so the chains that matter are the
PIANO and SYNTH layers.

**GROUP mode** (Shift + the Piano or Synth FX FOCUS button) shares one set of
settings across all layers of that section. Entering it copies the focused
layer's settings to the others.

**LAYER EFFECTS ON** turns all effects on or off at once (manual p. 48); each
unit keeps its own ON. In the plugin `fx.on`, the GLOBAL units included (ASSUMED,
patch-nav ticket 26).

**GLOBAL mode** (Shift + ON) exists for DELAY, COMP and REVERB only. It applies
one instance to all layers of all sections. A global REVERB is placed after the
Rotary Speaker and after each layer's level fader.

**LAYER EFFECTS ON** switches every effect on or off at once.

**FX FOCUS** follows the last pressed layer button in the Organ, Piano and
Synth sections. The ORGAN, PIANO and SYNTH focus buttons set it by hand.
**FOLLOW FOCUS** turns that off and on; the manual does not describe it, and the
firmware (OS v1.66, run 2026-12-22) keeps it with the system settings, not in the
program. Off, the layer buttons leave the effects shown alone, and a focus button
pressed again goes to its section's next layer. Turned on, the effects shown go to
the layer each section's panel is on.

**The Rotary Speaker is the one exception to per-layer chains.** There is one
instance per program, with its controls at the far left of the panel. Any
layer reaches it through TO ROTARY in its AMP SIM/EQ unit. Speed and drive are
common to everything that passes through it.

### Chain order

The manual states two facts about order, and only two:

- The Rotary Speaker is the last unit in a layer's chain.
- A layer-level REVERB comes before the Rotary. A GLOBAL REVERB comes after
  the Rotary and after the layer fader.

The rest is from nd-matrix-1 (`docs/ARCHITECTURE.md`): MOD 1, MOD 2, AMP
SIM/EQ, DELAY, REVERB. nd-matrix-1 places the compressor after the amp as an
ASSUMED position (its D173). Its D215 records one hardware clip that
contradicts it. Its place relative to DELAY is not stated either. Read the
compressor's place as unsettled.

```
MOD 1 → MOD 2 → AMP SIM/EQ → DELAY → REVERB → [ROTARY] → fader → [GLOBAL REVERB]
                 COMP: after AMP SIM/EQ (assumed), position against DELAY unknown
```

On the hardware a GLOBAL DELAY or a GLOBAL COMP sits where the layer's own does:
the flag only links settings, it moves no unit (VERIFIED, see GLOBAL DELAY and
GLOBAL COMP below). The plugin departs from it (ticket 23, the user's decision of
2026-12-14): every unit can be GLOBAL, and a GLOBAL unit runs once on the
layers' sum, after the layers, the GLOBAL units in the chain's own order.

## The units

### MOD 1 — six types, RATE and AMOUNT

The selector cycles six types. Shift + selector toggles VARIATION, or PED for
WAH and PUMP.

| type | RATE | AMOUNT | VARIATION / PED |
|---|---|---|---|
| **A-PAN** | pan rate | pan depth | harder pan waveform, the electric-piano "vibrato" |
| **TREM** | tremolo rate | depth; output is at full level at AMOUNT 0 | square wave, gate or slicer at high amounts |
| **RM** | pitch of the sine the signal is multiplied by | ring-modulation amount | stereo ring modulation |
| **A-WAH** | SENS: sensitivity and range of the envelope follower | dry/wet | the same control on a different model |
| **WAH** | LFO rate of a swept resonant lowpass | dry/wet | PED: the Ctrl Ped controls the filter position; with no pedal, RATE sets a static position. RATE stays morphable in PED. |
| **PUMP** | LFO rate of a duck-and-recover | depth | PED: triggered from a pedal (Triple Pedal left or middle, or the Foot Switch jack) |

**PED in the plugin.** The control pedal is CC 11 and PUMP's pedal is CC 87, the
one controller that triggers it in OS v1.66: each press, from 64 up, ducks once,
and the release does nothing.

**Master Clock.** For A-PAN, TREM, LFO WAH and PUMP, turning RATE clockwise
syncs MOD 1 to the Master Clock. The rate then reads as subdivisions of the
clock tempo. The manual does not say where on the dial the switch happens.

### MOD 2 — six types, RATE and AMOUNT

RATE sets the rate for every type. AMOUNT is morphable. Shift + selector
toggles VARIATION.

| type | AMOUNT | VARIATION |
|---|---|---|
| **PHASER** | feedback and colour; zero feedback at minimum (Small Stone) | Bi-Phase, also zero feedback at minimum |
| **FLANGER** | comb depth; static resonant peaks at zero | mono |
| **VIBE** | depth of staggered phasing filters, pitch bend plus phase | mono |
| **CHORUS** | depth; above 50 % an extra delay line fades in | a vintage pedal, from stereo widening to vibrato |
| **ENS** | depth of three modulated, cross-connected delay lines (Eminent organ) | mono |
| **SPIN** | depth of a neutral rotating speaker with no separate rotors; RATE changes ramp | moves the motion from the treble to the low frequencies |

### DELAY

| control | what it does |
|---|---|
| **TEMPO** | delay time; in MST CLK, subdivisions of the Master Clock |
| **FEEDBACK** | a knob: from the first tap only to a very long tail |
| **DRY/WET** | balance between dry signal and repeats |
| **TAP TEMPO** | sets the time from taps; never changes the pitch of sounding repeats, even in ANALOG |
| **PING PONG** (Shift + Filter) | repeats alternate left and right; asymmetrical at short times, like early reflections |
| **ANALOG** (Shift + Tap/Set) | a tempo change bends the pitch of sounding repeats; filters voiced slightly differently; slight distortion added per tap |
| **MST CLK** (Shift + Tempo) | sync to the Master Clock, 1/2 to 1/32, plus swing (S), triplet (T) and dotted (D) |
| **FILTER** | LP, HP or BP applied to each tap, so the sound filters more with each repeat |
| **GLOBAL** (Shift + ON) | one delay on all layers of all sections |

**The effects selector acts inside the feedback loop.** The dry signal is not
affected, and each tap gets more processed. Each type has a VARIATION
(Shift + selector):

| type | notes |
|---|---|
| **ENS, VIBE, CHOR** | the MOD 2 effects of the same name, variations included |
| **FLAM** | stereo ping pong with offset channels; VARIATION doubles the offset from 20 to 40 ms |
| **SPACE** | reverb-like diffusion growing with each tap; mixed 50 % with the dry sound, VARIATION 100 % wet |

### AMP SIM/EQ

With no amp model and no filter selected, the unit is a neutral EQ plus a
tube-style overdrive.

| control | what it does |
|---|---|
| **DRIVE** | morphable; tube overdrive, or the selected amp's overdrive; the Drive LED shows it is active |
| **BASS** | 100 Hz, ±15 dB |
| **MID** with **FREQ** | sweepable 200 Hz to 8 kHz (FREQ morphable), ±15 dB |
| **TREBLE** | 4 kHz, ±15 dB |
| **AMP MODEL** | TWIN, JC, SMALL, each with a VARIATION (below) |
| **TO ROTARY** | sends the focused layer to the Rotary Speaker, after its other effects |
| **LP 24** | resonant 24 dB/oct lowpass: FREQ (morphable) and RES |
| **HP 24** | resonant 24 dB/oct highpass: FREQ (morphable) and RES |

BASS, TREBLE and DRIVE stay available with LP 24 and HP 24. The tube overdrive is
the firmware's own routine (`source/fx/tube_drive.h`, `docs/references.md`).

| model | what it is | VARIATION |
|---|---|---|
| **TWIN** | classic tube amp and cabinet | less treble boost, a different mid range |
| **JC** | Jazz Chorus cabinet driven by a tube amp | less treble, a different mid range |
| **SMALL** | Wurlitzer 200A internal speaker driven by a tube amp | an even smaller amp and speaker |

The manual warns that TWIN and JC boost the treble a lot, more so without
VARIATION.

### COMP

| control | what it does |
|---|---|
| **AMOUNT** | amount of compression |
| **FAST** (Shift + Amount) | the manual: faster recovery, pumps at high AMOUNT. The firmware ignores kCmpResponse (nd-matrix-1), so the plugin stores FAST and nothing reads it |
| **GLOBAL** (Shift + ON) | one compressor on all layers of all sections |

### REVERB — six types

The six-way selector reads left to right. The three left types have a
VARIATION and the three right types have CHORALE (more pitch modulation). Both
are Shift + selector.

| type | decay | Shift + selector |
|---|---|---|
| **SPRING** | spring tank | VARIATION: another character, a longer spring |
| **BOOTH** | small room, very short | VARIATION: longer pre-delay |
| **ROOM** | room, relatively short | VARIATION: longer pre-delay |
| **STAGE** | medium, natural ambience | CHORALE |
| **HALL** | spacious hall, long | CHORALE |
| **CATH** | cathedral, very long | CHORALE |

- **DRY/WET** is morphable and fully wet at its maximum.
- **BRIGHT** or **DARK** applies to every type. BRIGHT damps the lows slightly
  and keeps more highs. DARK damps the highs.
- **What the plugin plays** (tickets 21 to 23): every type runs a firmware
  routine. STAGE without CHORALE (kRvbType 6) runs the multi-tap routine on
  words this project builds (ticket 22):
  - its own captured words for the coefficients, the length and the
    non-CHORALE modulation (VERIFIED, ARM capture);
  - type 7's tap block in place of the captured one. The captured block is
    the ARM harness's saturated block, written for types 2 and 7 too, and with
    it the routine is silent (VERIFIED). That type 6's real block is type 7's
    is INFERRED: the CHORALE pairs 8/9 and 10/11 share theirs word for word.
  - Against the sharc-fx oracle run on these words, the port's wet output is
    within 2 % of its peak and its T60 within 3 % (0.985 s; DARK 0.946,
    BRIGHT 0.981; VERIFIED, `fx_reverb_test`). Against the hardware: not
    checked.

  BRIGHT and DARK on STAGE, HALL and CATH with CHORALE (kRvbType 7, 9, 11)
  write their coefficient words only (ticket 23):
  - the six tap words (`0x9438E` .. `0x943A2`) that the colour capture adds on
    these types are not the colour's. The tap builder 0xC020FECC reads a tap
    offset, 0.8 ms, 3.2 ms on CHORALE entries whatever the colour, which its
    caller stores only after the call (`0xC0212164` after `0xC0212038`). So
    the six words follow the CHORALE flag of the build before. In the ARM
    harness, type 7 Normal after type 9 moves them, and type 8 DARK after
    type 3 does not (VERIFIED, ARM listing and run).
  - Against the sharc-fx oracle run on these words, the wet output is within
    2 % of its peak and the T60 within 3 % (7: DARK 0.999 s, BRIGHT 0.990;
    9: 1.332, 1.313; 11: 1.349, 1.327; VERIFIED, `fx_reverb_test`). With the
    six words written, as before, the wet output is off by 96 to 100 % of
    its peak.
  - Not settled: the hardware's tap block on CHORALE types depends on what
    was built before. The port keeps the committed block. The 3.2 ms offset
    moves the six words by ±0x34 (INFERRED: 2.4 ms at the frame rate, the
    harness's difference). In the oracle the two differ by under 0.04 s of
    T60.

  On SPRING too (manual p. 53: "for all Types"), BRIGHT and DARK move the
  words the ARM moves: its core's output filter, and on VARIATION one more
  under BRIGHT (`source/fx/spring_colors.h`). VERIFIED:
  `tools/ndm1_reverb_spring_colors.py` runs the ARM for the words and the
  SHARC routine on them; `fx_reverb_test` holds the port to its output.
  ASSUMED: the same words whatever came before; the ARM was run from Normal,
  the type set first, not from one colour to the next.
- **GLOBAL** (Shift + ON) places one reverb after the Rotary and the layer
  faders.

### ROTARY SPEAKER — one per program

- **SLOW/STOP–FAST** switches rotor speed. **STOP MODE** plus SLOW/STOP stops
  the rotors.
- **ANGLE** (Shift + Stop Mode) fixes where horn and rotor stop. The default,
  FREE, lets the stop position vary.
- **CLOSE MIC** (Shift + Organ) switches to a model with the microphones closer
  to the horn. It is stored per program.
- **DRIVE** sets the preamp overdrive.
- The horn and rotor acceleration rates are Sound menu settings (manual p. 58).
- Speed can be morphed continuously. A sustain pedal or footswitch on the Rotor
  input switches speed.
- **ORGAN** routes the organ section in. Piano and synth layers reach it through
  TO ROTARY.

## Behaviours that are not parameters

The manual states these as characteristics. Each one decides whether a port
sounds like the instrument, and none of them is a knob:

- **A-WAH follows the envelope.** The filter sweep range follows the signal's
  amplitude, so the effect responds to velocity.
- **Rotary drive depends on the processed layer's level.** A quiet layer gets
  much less drive, as a swell pedal does on the real speaker.
- **TREM is at full level at zero AMOUNT.**
- **SPIN ramps its rate changes** instead of jumping.
- **Delay effects compound per tap.** The dry path stays clean.
- **Tap tempo never re-pitches the repeats already sounding**, even in ANALOG
  mode, where a tempo change from the knob does.

## What changed from the Electro reading

- **Every modulation unit has two knobs.** RATE and AMOUNT replace one knob
  per unit. The Electro's DEEP switch has no counterpart: AMOUNT is a knob.
- **FEEDBACK is a knob**, not a four-position button.
- **SPKR/COMP is three things.** AMP SIM/EQ (amp models, EQ, drive, LP/HP 24),
  a separate COMP, and the Rotary Speaker as its own program-wide unit.
- **The SOURCE assignment is gone.** Each layer has its own chain, with GROUP
  and GLOBAL modes for sharing.
- **WAH and VIBE are back.** Ticket 12 removed them because no owned plugin
  covered them, and the Stage 4 ruling reverses that.
- **New on the Stage 4:**
  - MOD 1: A-WAH, PUMP and PED mode.
  - MOD 2: ENS and SPIN, plus VARIATION on every type.
  - DELAY: FLAM and SPACE in the feedback loop, the FILTER, ANALOG and MST CLK.
  - AMP SIM/EQ: LP 24 and HP 24.
  - REVERB: SPRING, BOOTH and CATH, plus CHORALE and BRIGHT/DARK.

## What this project takes

- **The Organ section is out of scope.** The shared Organ chain and the Rotary's
  ORGAN input do not apply.
- **The panel carries the six per-layer units.** They are MOD 1, MOD 2, AMP,
  DELAY, COMP and REVERB, in `_FX_BLOCKS` of `tools/compose_panel.py`. Their
  type lists are `MOD1_TYPES`, `MOD2_TYPES` and `DELAY_FX` there.
- **The Rotary Speaker's own controls are not on the panel today.** Its DSP is
  in scope on setBfree (ADR 0002), reached from a layer through TO ROTARY.
- **GROUP, GLOBAL and FX FOCUS are built** for the SYNTH layers (ticket 21, the
  user's decisions of 2026-12-03) and for PIANO A and B (two-pianos ticket 02),
  GLOBAL for every unit since ticket 23. See the next section. LAYER EFFECTS ON is
  not built.

## What the plugin builds (ticket 21)

Each statement carries its tag: VERIFIED (read in the firmware, the manual or
the programs), INFERRED (follows from verified facts), ASSUMED (a choice the
sources do not make).

- **Five chains: PIANO A and B, SYNTH A, B and C** (`fx::Rack::kLayers`). Each SYNTH
  chain is fed by its own layer alone. One FX part per SYNTH layer is VERIFIED
  (nd-matrix-1 `docs/research/fx-contexts.md`; the programs store `synthAFx`,
  `synthBFx` and `synthCFx`, 54 bytes each, one layout). Layer A alone at the
  defaults sounds word for word as the single summed chain did
  (`panel_audio_test`, hashes from master a80a6bf).
- **A SYNTH layer's chain is skipped once no voice sounds there and its tail
  is silent** (one rule for an OFF layer and an ON layer between notes,
  `Rack::setLayerVoiced`, ticket 21 follow-up): input and output under 1e-6
  for twice the delay's longest time (122 876 F frames). The threshold and the
  window are ASSUMED. A layer holding a voice is never skipped, however quiet,
  and its tail plays out word for word until the window ends (VERIFIED:
  `fx_rate_match_test`). While skipped, the units' state stands still, their
  LFOs included, so a note after a rest of the whole window meets MOD 1 and
  MOD 2 at the phase where they stopped, not where free-running LFOs would be:
  those words change, and only those (the user's decision of 2026-12-04).
  The resume is clean: no NaN, nothing let out before the new input, and the
  peak within 6 dB of a chain that never rested (0.94 and 1.05 measured;
  VERIFIED by the same test, seen failing on a NaN, a stale -80 dB frame, a
  0 dB burst and a layer that stays silent). PIANO's chain rests by the same
  rule, from the piano player's sounding voices (the user's decision of
  2026-12-04); under GLOBAL REVERB an idle PIANO chain still lets out the bus
  word for word (VERIFIED: `fx_rate_match_test`).
- **SPRING runs in lanes across the SYNTH chains** (ticket 21 follow-up): the
  SYNTH layers step a host frame at a time each, so their blocks fill
  together, and the chains on REVERB SPRING run their SPRINGs side by side on
  one 4-lane machine (`SpringLanes`, `rvb_lanes.h`). Each lane's words are its
  SPRING's alone: VERIFIED by `fx_reverb_lanes_test` (0 of 126 400 words off
  over loads, amounts, both types, an idle lane and a reload; two lanes'
  frames swapped on one call: 42 433 off) and by the unchanged layer-A hashes.
  A lane loaded while others run starts its empty rings at their positions;
  that an empty ring's phase changes no output word is VERIFIED by the same
  test. PIANO keeps its own SPRING (INFERRED: its blocks come on the host
  rate's schedule, not the SYNTH layers'), and under GLOBAL REVERB no layer
  runs a REVERB, so no lane runs.
- **PIANO A and B** (two-pianos tickets 01 to 03, the user's decision of
  2026-12-16) have a chain each, as the firmware has (`pianoAFx`, `pianoBFx`),
  with `piano.fx.focus` (A, B) and `piano.fx.group` beside SYNTH's two below, by
  the same rules: GROUP shares in its own section, GLOBAL in all five layers. The
  import reads `piano.fxLayerFocusPno` and `piano.effectsSectionModePno`
  (VERIFIED fields, the latter's default 1). `two_pianos_test`. The rack's PIANO
  keys A and B work as SYNTH's: a press focuses the layer and its effects, a hold
  flips its ON, and the focused one's lamp blinks beside the other lit. The A and B
  lamps and SECTION over and under PIANO's FX FOCUS key are its FX layer focus and
  its GROUP (ticket 04).
- **FX FOCUS for SYNTH** is a host parameter, `synth.fx.focus` (A, B, C), with
  no control on the panel. A press of a SYNTH layer button moves it, and moves
  FX FOCUS to SYNTH (VERIFIED: the manual, "follows the last pressed layer
  button"). The import reads `synth.fxLayerFocusSyn` (VERIFIED field). The
  panel's effect knobs edit the focused layer's chain.
- **GROUP**, the panel's SECTION, is `synth.fx.group` for SYNTH. It and PIANO's are OFF
  in a new instance, each layer with its own effects: a departure from the Stage 4,
  whose defaults are on (`synth.effectsSectionModeSyn`, `piano.effectsSectionModePno` 1,
  VERIFIED), by the user's choice of 2026-12-16. A program or a preset brings the flag it
  stores; a project keeps its own, and one saved before the flag was opens with it on, as
  it sounded (`two_pianos_test`). An edit writes every SYNTH
  layer's chain. Turning it on copies the focused layer's chain to the others
  (VERIFIED: the manual). The import reads each layer's block as stored, even
  under GROUP, since factory programs store differing blocks under it (Tines
  Layer, Broken Chip).
- **The Morphs go with the values** under GROUP and GLOBAL, when either is put on
  and when a Morph is edited under it. VERIFIED by run (OS v1.66, 2026-12-16):
  PIANO's and SYNTH's GROUP, and GLOBAL DELAY for GLOBAL. `two_pianos_test`.
- **GLOBAL REVERB** is one shared REVERB after the layers' chains and faders,
  set from the FX-focused layer's REVERB, PIANO's when FX FOCUS lights PIANO
  (which layer supplies it is ASSUMED: the one the panel shows, ticket 23).
  Switching it leaves the level as it is. VERIFIED by run (2026-12-16, the
  ARM's row sender `0xC022EF08` and FX core 1 of the DSP image): the gains 2.5
  (PIANO) and 3.25 (SYNTH) ahead of the last effect stages are there with GLOBAL
  off too, and GLOBAL only moves the fader's word from after those stages to
  before them; from the layer's input to the master sum the gain is the same
  either way. Until then the plugin raised PIANO by 2.5 and SYNTH by 3.25 under
  GLOBAL, from nd-matrix-1's `piano-receiver-scale.md` s6.2, which lists only
  the row that carries the fader in each state. `panel_audio_test` holds the
  level, seen failing with the gains. A layer fed at F reaches the bus a whole
  number of F frames late (rounded from its fractional read-back, ASSUMED: under
  0.5 F frame of error).
- **PIANO's level** (`kPianoIn`, `kPianoOut`; the user's decision of 2026-12-16)
  is the Stage 4's from the stroke to the converter word. In the firmware's order:
  - 2 x 0.21875 on the stroke: the record's gain is VERIFIED in nd-matrix-1's
    `piano-release-voice.md`, its scale against the sample (the 2, from the ring's
    2^-29, `piano-bus-convention.md`) EMPIRICAL, held by the two pianos below;
  - 1.14 ahead of the effects (FX core 1 rows 0 and 1) and 2.5 ahead of the last
    two effect stages (rows 5 and 6), VERIFIED by run, 2026-12-16;
  - 0.1866 at the master (`DM(0xB651A)`), doubled at the converter, read in
    disassembly.

  Against the plugin's earlier 0.25, PIANO enters its effects 6.0 dB higher and
  leaves 5.4 dB higher. `panel_audio_test` holds C4 at velocity 100 of Velvet
  Grand and White Grand to the peak nd-matrix-1's run of the firmware gives at the
  FX core's input; `panel_bridge_test` holds each of the two gains. Both pianos are
  6.x files: on the 5.x, whose velocity scale is a hypothesis, the level is
  ASSUMED. Departures:
  - 2.5 comes after the layer's whole chain here, not ahead of its last two stages
    (the DELAY and the REVERB, INFERRED from their count). A DELAY on ANALOG, whose
    tanh is not the firmware's, then hears PIANO 8 dB lower than it would there;
  - the hard clips after MASTER are not applied (below). The five layers together
    pass 0 dBFS, as they did before (measured ahead of SYNTH's own level, below, which
    lowers its layers): Velvet Grand and White Grand over 12dB
    Sweep's three SYNTH layers, eight keys at velocity 127, every level and MASTER
    full, peak at +6.5 dBFS (+4.7 before), and stay under 0 up to MASTER 0.73 (computed
    from the peak at full).
- **MASTER LEVEL** (`source/fx/master.h`; the user's decision of 2026-12-16) acts on the
  layers' sum, after every effect, fader and GLOBAL unit, as on the Stage 4: no effect
  hears it, and the level ladders, which show each layer ahead of the sum, stay where
  they are when it moves. Before, it was a straight line ahead of the effects.
  - The knob's 128 gains are the firmware's, VERIFIED by run
    (`tests/master_taper_cases.inc`): 0 dB at full, -6.0 at 96, -12.5 at half, -24.0 at
    32, 0 at the bottom. That the panel's knob is this table is INFERRED: the firmware
    multiplies it by a volume event's (v / 127)^2, not modelled, and nd-matrix-1 is of two
    minds on which of the two is the panel's (-12.5 dB at half, or -11.9).
  - A change goes through the firmware's one pole, 0.995 a pass, 18.4 ms at four frames
    a pass (INFERRED; two would make it 9.2 ms), stepped here at every host frame, with
    the same duration at every rate. It starts at the sample the change arrives at: a Morph's at its message, a parameter's
    at the block, where a host's value is read. The sum is latencyFrames() behind the keys,
    40 frames at 48 kHz, and the gain is not held back by them: it acts 0.8 ms early
    (ASSUMED harmless).
  - The first block after a prepare or a loaded state is on the value. The firmware
    fades in from silence.
  - No clip and no limiter: the firmware clips after this gain at four times it and at 0.999
    of the converter's full scale. Not built; the user has not been asked. Above 0 dBFS the
    host's output clips.
  - BYPASS still silences the layers ahead of their effects, whose tails ring out.
  - `tests/master_level_test.cpp` holds half against full times the gain, sample by
    sample, with AMP and COMP driven, in the layers and GLOBAL.
- **SYNTH's level is the Stage 4's** (the user's decision of 2026-12-16), by run of
  the two DSP cores and the ARM (OS v1.66):
  - The bus (VERIFIED): a layer's bus goes to the FX core at unity (PNO core 2
    `0xB135C` to `0xB0000`, 0.99998), then 0.25 ahead of the effects (`kSynthIn`),
    3.25 and 2 x 0.1866 after them (`kSynthOut`, 1.213).
  - ANALOG (VERIFIED on the PURE saw and SHAPE 0, INFERRED for the other waves): the
    oscillator at its P[16], 0.25 for a saw, reaches the bus times the amp and nothing
    else at DRIVE 0. nd-matrix-1's 1.6 is gone (synth-spec, the level table).
  - SAMPLES: the sample over 8192, at its stored level (`Instrument::levelOf`: the
    sound's, the key's and the stroke's), clipped at 3 and times 0.54942 into the voice
    record (`AnalogVoices::sampleIn`). VERIFIED stage by stage; that the SY chip's
    frames reach the voice core unscaled INFERRED. What is not ported is in
    references.md, "A sample's level".
  - OSC TYPE W2 keeps its record's 0.25 (the user's choice of 2026-12-14) and has no
    Stage 4 reference: its saw plays at the ANALOG saw's level.
  - The 3.25 comes after the layer's whole chain, as PIANO's 2.5 (above): a DELAY on
    ANALOG hears SYNTH 10.2 dB lower than it would there. INFERRED, as PIANO's.
  - A GLOBAL unit hears the layer after `kSynthOut`, 1.7 dB hotter than the layer's own
    unit does (PIANO's 0.6 dB lower, `kPianoOut`): the plugin's own routing.
  - The runs are `tools/ns4_synth_level_oracle.py` and `ndm1_sample_unison_oracle.py`;
    `tests/panel_audio_test.cpp` holds the two saws at the output, `sample_unison_test`
    the stored levels on the ARM's words, bit for bit.
- **GLOBAL DELAY and GLOBAL COMP on the hardware** copy the source layer's
  settings into every chain, PIANO included, in each chain's own place
  (VERIFIED, ARM harness run 2026-12-05, ticket 21): the flag links the block's
  ids across layers in the edit model (COMP: ON, AMOUNT, FAST; DELAY: its ten
  ids), each layer keeps its own unit fed by its own signal, and setting it
  sends no DSP word and no routing flag, where GLOBAL REVERB's flag does. The
  plugin built that form until ticket 23.
- **GLOBAL for every unit, on the sum** (ticket 23, the user's decision of
  2026-12-14, a routing departure from the hardware): MOD 1, MOD 2, AMP, COMP,
  DELAY and REVERB each have a flag, `fx.global.<unit>`. A GLOBAL unit runs
  once, on the sum of the layers' chains, in place of every layer's own, with
  the FX-focused layer's values (`fx::Rack::setGlobal`). The units that are not
  GLOBAL run in the layers; the GLOBAL ones run after the sum in the chain's
  order, so a GLOBAL MOD 1 follows a layer's own COMP. The units are the ported
  ones, unchanged: `fx_rack_global_test` holds GLOBAL to block(sum) word for
  word, and seen red with a unit per layer (AMP TWIN 0.40 off, COMP 0.12, the
  linear units by rounding). Putting a flag on or off copies the FX-focused
  layer's unit into every layer, its ON too. VERIFIED by run for DELAY, COMP and
  REVERB (OS v1.66, 2026-12-16, its own keys): pressed where the focused layer's
  unit is off, GLOBAL puts it off in every layer, and the unit's ON, pressed next,
  puts it on in all of them; put off, the layers keep what they share, as the
  manual says. `fx_global_test` holds the plugin to that by the rack's clicks. The
  118 GLOBAL units of the 1151 programs here are stored alike in the five layers
  (their values; Morphs not compared), so moving the focus changes nothing there.
  The Stage says "Reverb Global", then "On" or "Off", on its display; this panel
  says nothing yet. A program carries the
  DELAY, COMP and REVERB flags; the import writes the others off. On the
  panel each unit's GLOBAL lamp shows its flag and a click flips it (a Shift
  function's lamp), and Shift + the unit's ON does too (the manual's gesture).
  The Stage 4 prints those lamps for DELAY, COMP and REVERB only; MOD 1's,
  MOD 2's and AMP's are this panel's own, placed on the user's choice of
  2026-12-16.
- **The import's type numbering** is read from the firmware's value-name lists
  in the OS image (v1.66: kFx1Type, kFx2Type, kAmpTypeNew, kDlyFbFxType,
  kDlyFbkFilt, kRvbType, kRvbColor). The type lists hold two values a name, the
  second its VARIATION (VERIFIED by the lists). Clean and TO ROTARY import as
  AMP OFF; TO ROTARY is not ported (its note names it). The golden
  `tests/golden/ns4p_import_fx.tsv` comes from `tools/ns4_import_fx_expect.py`,
  which names the stored values with the image's lists.
- **Saved states break.** The FX ids of SYNTH moved from `synth.mod1.on` to
  `synth.a.mod1.on` (and B, C). A state saved before ticket 21 loads with the
  SYNTH effects at their defaults (state version 4).
