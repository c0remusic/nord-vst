# 24: The Wave 2's panel against the SYNTH section

**What to build:** nothing yet. This is the inventory the user asked for on 2026-12-09 ("je veux juste les fonctions et le panel du Wave", three layers kept): every control of the Nord Wave 2's synth panel, set against what the plugin's SYNTH section has today, so the next tickets can be cut from it.

**Blocked by:** none

**Status:** ready-for-human (the inventory is complete; the user picks the order)

Sources: the five Wave 2 photos in `content/reference/NW2_*.jpg` (oscillator section, envelopes angled, layer angled, effects, angled side), the Stage 4 SYNTH photo `content/reference/ns4_synth.jpg`, the Wave 2 v1.24 parameter schema in `docs/research/wave2-firmware.md` s1.4 and s2, and the plugin's parameter list (`source/plugin/PanelLayout.h`, the `synth.a.*` ids). Tags: SEEN (read on a photo), SCHEMA (a Wave 2 v7 id), PLUGIN (a parameter the plugin has).

## Reading of the comparison

The Stage 4's SYNTH section is the Wave 2's engine behind a smaller panel: the Stage 4 reaches the envelopes, tuning and most voice settings through its display and the LIST dials, where the Wave 2 gives each one a knob. So the inventory splits in two:

1. **Controls the Wave 2 shows on the panel for functions the plugin already has** (behind the display). Exposing them is panel work only: no DSP, no firmware.
2. **Functions only the Wave 2 has.** Each needs a port before a control can do anything, and several need a Wave 2 SHARC oracle that does not exist yet.

## 1. Panel controls for functions the plugin has

| Wave 2 section | Control (SEEN) | Plugin parameter (PLUGIN) | On the plugin's panel today |
|---|---|---|---|
| OSC MOD ENV | ATTACK knob | `osc.env.attack` | display (ENVELOPE) |
| OSC MOD ENV | DEC/REL knob | `osc.env.decay`, `osc.env.release` | display |
| OSC MOD ENV | OSC PITCH / OSC CTRL destination | `osc.env.pitch` | button ENV TO PITCH |
| OSC MOD ENV | VEL | `osc.env.vel` | button |
| OSC MOD ENV | AMOUNT knob | `osc.env.amt` | knob ENV AMT |
| OSCILLATORS | CATEGORY (endless) | `osc.cat` | LIST dial |
| OSCILLATORS | WAVEFORM (endless, LIST) | `osc.wave` | LIST dial |
| OSCILLATORS | SEMITONES knob | `osc.tune.coarse` | display |
| OSCILLATORS | FINE TUNE knob | `osc.tune.fine` | display |
| OSCILLATORS | type ANALOG / W TABLE / FM / SAMPLE | `osc.type` (ANALOG, FM; SAMPLES as the mode) | MODE button + display |
| OSCILLATORS | OSC CTRL knob | `osc.ctrl` | knob |
| OSCILLATORS | UNISON 1 / 2 | `unison` (1..3 on the Stage 4) | button UNISON |
| AMP ENV | ATTACK, DECAY, RELEASE knobs | `attack`, `decay`, `release` | display |
| AMP ENV | AMP VEL | `ampenv.vel` | button VELOCITY |
| FILTER | ATTACK, DECAY, RELEASE knobs | `fenv.attack`, `fenv.decay`, `fenv.release` | display |
| FILTER | VELOCITY | `filter.vel` | button |
| FILTER | KB TRACK (off, 1/3, 2/3, 1) | `filter.kbd` | button |
| FILTER | FREQ, RES / FREQ HP, ENV AMT knobs | `filter.freq`, `filter.res`, `filter.env` | knobs |
| FILTER | FILTER TYPE (LP M, LP24, LP12, HP, BP, one more; read at an angle, not certain) | `filter.type` (the Stage 4's list) | button |
| FILTER | DRIVE | `filter.drive` | display |
| FILTER | ON | `filter.on` | button FILTER ON |
| LAYER CONTROL | faders A..D, LAYER buttons, SOLO, PAN | `level`, `on`, `pan` per layer A..C | faders A..C, ON/OFF, PAN |

"display" above means the Stage 4's way, read in the code on 2026-12-09 (`kDialContexts`): a cap lights and gives the three dials under the SYNTH display its values. ENVELOPE (osc), FILTER TYPE (type, KB TRACK, DRIVE), FILTER ENVELOPE and, with no cap lit, the amp envelope were all reachable that way. Only SEMITONES and FINE TUNE had no cap: PITCH / SMP was inert. It now gives dials 1 and 2 PITCH and FINE, as the Stage 4's page does (nd-matrix-1 `synth_dials.rs`, `pitch_smp.analog`); its third dial, SAMPLE OPT, is not built and moves nothing (`rack_gesture_test`, seen failing with the third dial falling back to the amp's RELEASE). Giving each of these a knob of its own, as the Wave 2 does, would mean re-rendering the rack: a design choice, not taken.

## 2. Functions only the Wave 2 has

From `docs/research/wave2-firmware.md` s2 (SCHEMA ids, v1.24), with the control that shows them when SEEN:

| Function | Wave 2 id | Control (SEEN) | Where its logic is | Port path |
|---|---|---|---|---|
| ADSR sustain, amp and filter | `AmpEnvSus 0xB2`, `FltEnvSus 0xBE` | SUSTAIN knobs, AMP ENV and FILTER | DSP: the decay record's threshold, from the ARM's word (wave2-firmware.md 2.2.4, 2.2.5) | amp and filter: **done** 2026-12-09 (below) |
| filter envelope invert | `FltEnvInv 0xC1` | INV ENV | DSP: the amount stage, |amount| (1 - level) (wave2-firmware.md 2.2.11) | **done** 2026-12-09 (below) |
| fast attack / skip attack | `AmpEnvAtkFast 0xB0`, `SmpFastAtk 0xE8` | ATTACK shift TRANSIENT, SKIP ATK | `0xB0` DSP: CC 81, the fast attack table and a gain boost (wave2-firmware.md 2.2.62); `0xE8` DSP: the key-on start flags `DM(0xC20BA/BB)`, bank 4 only (2.2.64) | `0xB0` ported (wave2-port 64, `w2::AdsrEnv`), plugin control `ampenv.transient` (wave2-port 68: acts once AMP SUSTAIN is set); `0xE8` ported (wave2-port 67: clears the key-on start flags in bank 4), plugin control `skipatk` (wave2-port 72: the flag set in SAMPLES unless SKIP ATK, never in ANALOG) |
| mod envelope modes | `OscEnvMode 0xA3` | AR lamp in OSC MOD ENV | DSP: the third envelope's hold mode (wave2-firmware.md 2.2.10) | **done** 2026-12-09 (below) |
| wavetable oscillator and position | `OscPos 0xA9`, `OscMainCat 0xA6` | W TABLE | DSP (inferred) | needs a Wave 2 SHARC oracle |
| dual oscillator | `OscDualMode 0xAD` | (the display's "Dual Saw") | DSP, messages 6, 7, 0x25 | needs the oracle |
| sample filter | `SmpFlt* 0xC3..0xC7` | not seen | DSP, message 0x51 and three words; the cutoff is set at the key on, two cascaded state-variable stages close the sample voice routine (wave2-firmware.md 2.2.69) | ported (wave2-port 74): `w2::SampleFilter`, word for word against the oracle and the ARM (2.2.70); in the plugin as SAMPLES host parameters `synth.<l>.smpflt.*` (wave2-port 75) |
| sample vibrato, loop fluctuation | 32 ids `0xC8..0xE7` | RAW SMP (shift), not seen otherwise | DSP, messages 0x32..0x50, in banks 3 and 4 with `SmpVibState` set; the values' source open: not the sample's `sty` (wave2-firmware.md 2.2.71, 2.2.72) | read (wave2-port 76, 77): gate, posts, words, `sty` parser; the source of the values and the DSP routine not read |
| wheel / LFO direction | `WheelDirect 0x83`, `LFOWhlDir 0x9F`, `FltWhlDir 0xC2`, `OscWhlDir 0xAE` | not seen | ARM: at 1 a direction makes the wheel move its knob's word (osc shape, cutoff base, LFO amount); `0x83` writes nothing (wave2-firmware.md 2.2.63); never read through the getter (2.2.65) | read (wave2-port 65): the wheel moves the knob from k toward 127 by w / 128, then the knob's own encoding; all three laws read; built (wave2-port 66): host toggles `synth.<l>.*.wheel`, no rack part |
| gate sequencer divider, targets | `GateSeqDivider 0x96`, `*Target 0x69..0x6C` | not seen | targets: a slot-group rule on the wheel directions; divider: no DSP word with the arpeggiator off (2.2.63) | wave2-port 65, 69: no edit case for `0x96`, `0x6A`, `0x6C`; `0x6A` shares a part's arpeggiator in a slot group; `0x96`, `0x6C` never read through the getter; wave2-port 70: the divider changes no arp event with the arpeggiator on |
| a fourth layer | `SingleA..D` | fader D, LAYER D | ARM | **out**: the user keeps three layers |
| GROUP on the layer section, LAYER ENABLE, LOCK, KB SPLIT, MULTI EDIT | | SEEN | ARM | panel and voice-allocation work, to decide one by one |

The Wave 2's own effects (EFFECTS, EQ, DELAY, REVERB, SEEN on `NW2_-_Effects_1Wave_2.jpg`) are not in this list: the plugin already has the Stage 4's per-layer chain, which holds the same blocks and more (ticket 21).

## The left side, from the manual (2026-12-09)

No photo shows it; the Nord Wave 2 English User Manual, OS v1.2x, Edition G (nordkeyboards.com, downloaded with the user's go, 40 pages, kept out of the repository in the session scratchpad) does, pages 16 to 19. Tag MANUAL with its page.

| Wave 2 section | Control (MANUAL) | Plugin today |
|---|---|---|
| MORPH (p16) | VELOCITY, WHEEL, PEDAL, A TOUCH sources; hold and turn to assign; Shift clears; double-click latches | WHEEL, A.T., CTRLPED buttons on the panel; no VELOCITY morph button |
| IMPULSE MORPH (p17) | a button that jumps every assigned parameter at once, buttons included (filter type, arp on/off, LFO waveform, octave shift...) | **absent** |
| VIBRATO (p17) | DLY1 / DLY2 / DLY3 (0.25, 1.0, 1.5 s), WHEEL, AT; Shift: RATE 2.0..8.0 Hz, AMOUNT 0..10 | `vibrato`, `vibrato.rate`, `vibrato.amount`, `vibrato.delay` (the Stage 4's set) |
| VOICE (p17) | MONO, LEGATO, GLIDE knob | `voice`, `glide` |
| ARPEGGIATOR / GATE (p18) | RUN (Shift: GROUP), mode ARP / POLY / GATE (Shift: PATTERN), direction UP / DN / U/D / RND (Shift: ZIG ZAG), TEMPO knob (Shift: MST CLK), RANGE / ENV knob (Shift: KB SYNC), pattern editor in the menu | `arp.run`, `arp.mode`, `arp.pattern`, `arp.dir` (4), `arp.zigzag`, `arp.rate`, `arp.range`; KB SYNC and the pattern editor not on the panel; GATE mode is ticket 18 |
| LFO (p19) | RATE knob 0.03..523 Hz (Shift: MST CLK), AMOUNT knob, destination OSC PITCH / OSC CTRL / FILTER / off (Shift: GROUP), waveform triangle, square, saw, inverted saw, S/H; monophonic | `lfo.rate`, `lfo.amount`, `lfo.dest`, `lfo.wave` (5 values) |
| OSC MOD ENV (p19) | ATTACK, DEC/REL, AMOUNT knobs; destination PITCH / OSC CTRL; Shift: VEL, AR mode (attack-release instead of attack-decay) | see section 1; the AR mode is `OscEnvMode`, section 2 |
| OSCILLATORS (p20-22) | ANALOG, WAVETABLE, FM (Harmonic A..E: 2-, 3- and 4-operator algorithms; Inharmonic), SAMPLE; UNISON / RAW SAMP / SKIP ATK | ANALOG, FM and SAMPLES; WAVETABLE, RAW SAMP and SKIP ATK absent (section 2) |

So the left side adds little that is new: the arp, LFO, vibrato and voice are the Stage 4's and the plugin has them. What is new there is **IMPULSE MORPH**, a **VELOCITY morph** source on the panel, and **KB SYNC** and the **pattern editor** as controls. The user ruled IMPULSE MORPH and the VELOCITY morph out on 2026-12-09.

## Proposed order (to confirm with the user)

1. ~~**Panel only:** move the envelopes' times, SEMITONES, FINE TUNE and DRIVE from the display onto knobs.~~ Done 2026-12-09 the Stage 4's way: everything was on the dials but the tuning, which PITCH / SMP now gives them. Knobs of their own stay a design choice (a new rack render).
2. **The envelope generator:** find where the Stage 4 / Wave 2 envelope runs, then port SUSTAIN, INV ENV, TRANSIENT and the mod envelope modes from it.
   Found: the Wave 2 voice core runs it (wave2-port tickets 07 to 13, `w2_env.h`, VERIFIED against the Wave 2 oracle), merged 2026-12-09 on the user's word. **Amp SUSTAIN done** the same day: the host parameter `synth.ampenv.sustain`, OFF (the default, and every imported Stage program) keeps the Stage 4's ADR; a value 0..127 runs the Wave 2's ADSR on the layer's notes (the user's choice: the Stage 4's programs stay bit for bit). Held by `analog_section_test` (`sustainLevelsOff`, the Stage 4's ADR as its failing calibration). ASSUMED: the ADSR steps at the Stage 4's pass rate (the Wave 2's frame rate is not established). **Filter SUSTAIN and INV ENV done** the same day: `synth.fenv.sustain` runs the Wave 2's second envelope (its attack stops at 1; research 2.2.12 reads it as the filter's) the same way, and `synth.fenv.inv` puts the envelope's 1 - level on the cutoff, as the Wave 2's inverted amount stage gives |amount| (1 - level); that it goes through the Stage 4's ENV AMT law, before VEL, is ASSUMED. **OSC ENV MODE done** the same day, on the user's word after being told the Stage 4's ADR at DECAY 127 (Hold) already behaves as AR: `synth.osc.env.mode` OFF keeps the Stage 4's ADR; AD and AR run the Wave 2's third envelope (`w2::AdEnv`, VERIFIED 56 of 56 in hold mode), what the Stage 4 lacks being AD's decay to 0 under a held key. AD takes the DECAY dial, AR the RELEASE dial (the Wave 2 has one DEC/REL knob: the plugin's choice). **TRANSIENT done** 2026-12-11 (wave2-port 68, the user's choices): `synth.ampenv.transient`, per layer, OFF, gives the amp lanes the fast attack and its boost (up to 2.5), on the Wave 2's envelope only, so it acts once SUSTAIN is set. Open: no rack part for the SUSTAINs, INV ENV or OSC ENV MODE (the three dials are taken: a design choice), and the Stage 4's attack velocity scaling, which the ADSR lane drops.
3. **A Wave 2 SHARC oracle:** the precondition for W TABLE, dual oscillator, sample filter and sample vibrato (wave2-firmware.md s2.1: the cores run in nd-matrix-1's SHARC runner; the message stream and device registers are the missing part).
4. Wheel direction and the gate sequencer's open ids on the ARM harness (ticket 18).
5. ~~IMPULSE MORPH and a VELOCITY morph source.~~ Out (the user, 2026-12-09).

## The Wave 2's functions on the dials (2026-12-13)

The user's choice: the display's dials, the Stage 4's way, no new rack part. A second press of a
lit cap turns to its next page (`tools/emit_layout.py` `DIALED_PAGES`); the Stage 4 has no such
pages, so the assignment is the plugin's, by the section the Wave 2's panel puts each function in:

| Cap pressed again | Dial 1 | Dial 2 | Dial 3 |
|---|---|---|---|
| AMP's ENVELOPE (no cap) | AMP SUSTAIN | TRANSIENT | SKIP ATK |
| FILTER ENVELOPE | FILTER SUSTAIN | INV ENV | FREQ WHEEL |
| OSC ENVELOPE | OSC ENV MODE | OSC CTRL WHEEL | LFO AMOUNT WHEEL |
| FILTER TYPE (2nd press) | SMP FILTER ON | SMP FILTER TYPE | SMP FILTER FREQ |
| FILTER TYPE (3rd press) | SMP KBD TRK | SMP VEL AMT | nothing |

Held by `rack_gesture_test` (seen failing with the page turn spoiled). The dual oscillator was
asked for with them and is **not** built: the ported `w2::Oscillator` that plays the dual record
(wave2-port 80) is not the plugin's voice, which plays the Stage 4's oscillator stages
(`source/synth/oscillator.h`); a dual control needs the Wave 2 oscillator in the voice, which is
the open "one engine or two" question of the wave2-port map.

- [x] The left side of the Wave 2 panel read (manual, 2026-12-09)
- [x] The Wave 2's ported functions reachable on the rack (the dials' pages, 2026-12-13)
- [ ] The user chooses which of the five steps to cut into tickets, and in which order
