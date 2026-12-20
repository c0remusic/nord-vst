# Inventory of the Stage 4 SYNTH panel in ANALOG mode against the engine's parameters

Ticket: [02](../issues/02-inventaire-panneau-analog.md). Read-only sources:

- **Manual**: `content/manuals/Nord Stage 4 User Manual v1.6X Edition N.pdf`, chapter 6 *Synth
  Section*, printed pages 28–38, read in full (the copy `docs/effects-spec.md` cites). Cited as
  "M p.NN".
- **Photo**: `content/reference/stage4/stage4_synth.webp` (1200 × 646, the SYNTH section with
  the display on AMP ENVELOPE, wave "Shape Saw"). Cited as "photo". Only what is printed or lit
  on it counts; a photo never says what a control does.
- **nd-matrix-1** at `C:\tools\src\nd-matrix-1-fx`, commit `88cceab` (2026-11-26), nothing run or
  changed. Edit ids, ranges and defaults from `docs/research/arm-edit-params.csv` (the firmware's
  own `Edt_Syn_*` table, OS v1.66). Laws from `crates/nord-core/src/synth/fw_knob_laws.rs` and
  `docs/research/synth-knob-laws.md` s3 ("KL s3"); stored-program decode from
  `crates/nord-core/src/cbin/synth_preset.rs` ("decode") and `cbin/presets.rs` (display tables);
  engine mapping from `synth_params.rs`, `synth_params_arp.rs`, `synth_types.rs`. Tags are
  nd-matrix-1's: **VERIFIED** (reproduced against the ARM harness / firmware tables by a named
  tool), **EMPIRICAL** (hardware clip or manual), **ASSUMED** (reading).
- **nord-vst**: `source/plugin/PanelLayout.h`, the `synth.*` entries (lines 212–262, params
  655–713).

"Law" below is what the 0..127 (or enum) edit value becomes. Two kinds exist and must not be
mixed: the **ARM law** (the DSP word the firmware writes for a knob value, KL s3, VERIFIED run in
the ARM harness, checked for every knob by the tests of `fw_knob_laws.rs`), and the **display
law** (the value the OLED shows, from the firmware string tables in `cbin/presets.rs`, VERIFIED by
`tools/ns4_fw_tables.py`). The engine (`synth_params.rs`) mostly consumes the display value, not
the ARM word.

"nord-vst today": **yes** = a control with that function exists; **SAMPLES** = exists but is the
Electro-style SAMPLES-mode control, not the Stage 4 one; **no** = absent.

## 1. Mode, display and layer controls

| Control (panel) | Stage 4 options | nd-matrix-1 id → law | nord-vst today |
|---|---|---|---|
| MODE button, lamps SAMPLES / ANALOG (photo; M p.29) | SAMPLES, ANALOG; EXTERN = Shift+Mode (photo label under the button; M p.29) | `kMode` 0..1, default 1. Enum, value mapping 0/1 = SAMPLES/ANALOG **ASSUMED** from the default (the decode reads a bool `is_osc_mode`, layer bit +8) | **no** (no `synth.mode`) |
| Display + three dials (photo: ATTACK / DECAY / RELEASE soft labels, LIST printed under dials 2 and 3) | Contextual: the button with a red frame decides what the dials edit (M p.28). Shift + dial = LIST (M p.30) | none (UI) | **SAMPLES**: `synth.envelope` display, `synth.attack/decay/release` knobs, `synth.list` button |
| WAVEFORM SELECT button (photo), Shift = SOUND INIT (photo; M p.38) | Dials = TYPE / CAT / WAVE (M p.30, figure M p.28) | see §2 | **SAMPLES**: `synth.select` rocker (6 Electro categories PADS..MISC) + `synth.model` knob |
| Layer A/B/C faders + ON/OFF (photo) | 3 layers (M p.28) | `kLayerLevelSynA/B/C` 0..127; layer enable `kLayerEnableSyn_*` | **yes**: `synth.a/b/c.level`, `.on` |
| AUX KB lamp per layer (photo) | — | `kAuxKbdControl` 0..7 | no (out of scope, map) |
| SUSTPED (Shift+A), PSTICK/RNG (Shift+B) (photo; M p.29) | Pitch stick range in semitones from a list (M p.29) | `kSustainEnable` 0..1; `kPStickEnable` 0..1; `kPitchStickRange` 0..9 | **yes** (`synth.pedal.sustped`, `.pstick`); range **no** |
| PAN (Shift+C) (photo, "PAN▼") | — | `kLayerPanSynA/B/C` −60..60 → two gain words 1.3333↔0 (KL s3, VERIFIED table) | **no** |
| OCTAVE SHIFT ◀ ▶ (photo; M p.28) | ±12 semitone steps, range depends on zone (M p.28) | `kOctaveShift` −6..6, default 0 (enum, q16-only, VERIFIED run); decode clamps −2..2 | **yes** (`synth.octave.down/up`, −2..+2) |
| KB ZONE (Shift+Octave), 4 green LEDs (photo; M p.28) | the keyboard zones of the split | `kKbZone` 0..11, default 5 (enum, VERIFIED run) | **SAMPLES**: `synth.zone` LO/MID/HI (Electro, 3 lamps) |
| PITCH/SMP button (photo), Shift = ENV TO PITCH (photo; M p.34) | Pitch −24..+24 st, fine ±50 cents (M p.29) | `kOscTuneCoarse` −24..24, `kOscTuneFine` −50..50 → common word 0 `(coarse + fine/100)·2^24` (VERIFIED run, KL s3) | **no** |
| SECTION (Shift on TYPE, LFO WAVEFORM, arp MENU) (photo) | Applies the block to all layers. **Manual says GROUP** (Shift+Type M p.33, Shift+Waveform M p.35, Shift+Menu M p.36): label differs between photo and manual v1.6X | `kMultiLayerFlt`, `kMultiLayerLFO`, `kMultiLayerArp` 0..1 | **no** |

## 2. Oscillators

| Control (panel) | Stage 4 options | nd-matrix-1 id → law | nord-vst today |
|---|---|---|---|
| TYPE (left dial under WAVEFORM SELECT) | Analog, FM-H, FM-I, Wave (M p.30) | `kOscBank` 0..3. Decode: 0 Analog, 1/2 FM, 3 Wave (`map_osc_mode_and_wave`; bank 3 = WAVE per `synth/fw_wave.rs:1`); which of 1/2 is H and which I **unknown** here | **no** |
| CAT (middle dial), ANALOG | Pure, Sub Osc, Sync, Shape, Shape Sine, Multi, Super, Misc (M p.30–31) | `kOscCat` 0..7 = the firmware category index (VERIFIED, `docs/research/synth-wave-categories.md` s1, walk of `0xC01ADBC0`) | **no** |
| WAVE (right dial), ANALOG | 45 waves (firmware): Pure 7 (Sine, Triangle, Saw, Square, Pulse 33, Pulse 10, White Noise); Sub Osc 3; Sync 9 (incl. Chop Saw 1/2, Chop Square); Shape 5; Shape Sine 7; Multi 6; Super 5; Misc 3 (Pink, Red Noise, Bell) | `kOscWave` 0..127 → wave id (table, VERIFIED, `docs/research/data/synth-wave-categories.csv`) | **no** |
| CAT / WAVE, Wave type | 5 categories, 46 waves (Bells/Tines, Acoustic, Digital, Organ, Keys) | same ids, bank 3 (VERIFIED, same note) | **no** |
| CAT / WAVE, FM-H / FM-I | Harmonic A..E, partial 0.5..24 (25 items); Inharmonic A..E, pitch −12..48 (61 items) (M p.31–32) | same ids (VERIFIED, `ns4_wave_cats.py --fm`); FM stages **not reachable from the render** (ticket 01, `synth/fw_fm/mod.rs:12-14`) | **no** |
| OSC CTRL knob 0..10 (photo) | Detune / shape / mix / PW / FM amount / bell pitch, per category; no effect on Pure and Wave (M p.29–31). Display caption per wave (`Detune:` in M p.28 figure) | `kOscCtrl` 0..127 → common word 6 = float32 `−0.5 + k/127` (VERIFIED run, KL s3). Engine: `detune = k/127·10`, `set_osc_ctrl` (`synth_params.rs:57`, per-wave use ASSUMED) | **no** |
| Oscillator ENVELOPE button (photo), Shift = VELOCITY (photo; M p.34) | ADR on the three dials; velocity on/off | `kOscEnvAtk/Dcy/Rls` 0..127 → strip words 32..34, rate index `k − 64` (VERIFIED run); display via `ENV_*_MS_TABLE` (VERIFIED); `kOscEnvVel` 0..1 | **no** |
| ENV AMT knob −10..10, bipolar (photo; M p.34) | Amount to OSC CTRL, or to pitch with ENV TO PITCH | `kOscEnvAmt` −60..60 → common word 12: `k/60` (Osc Ctrl) or `sign·T(127|k|/60)/48` (pitch) (VERIFIED run, KL s3); `kOscEnvDst` 0..1 = ENV TO PITCH | **no** |
| UNISON button, two lamps "1" "2" with "3" printed between them (photo: 3 = both lit); M p.36 | Off, 1, 2, 3 | `kOscUnison` 0..3 (silent in the idle harness, KL s5); levels in `docs/research/synth-unison-level.md` | **yes** (`synth.unison` OFF/1/2/3; no SAMPLES/ANALOG distinction) |

## 3. Filter

| Control (panel) | Stage 4 options | nd-matrix-1 id → law | nord-vst today |
|---|---|---|---|
| FILTER ON button + lamp (photo) | on / off | `kFltEnable` 0..1, default 1; off installs the null stage (index 6) (VERIFIED, `synth-filter-type-map.md` s1) | **no** |
| TYPE button (photo) → display, dial 1 | LP 12, LP 24, LP M, LP+HP, HP, BP (M p.32–33; display figure shows "LP M") | `kFltType` 0..5, default 1. Stage table: 0 Lp12, 1 Lp24, 2 Ladder (= LP M), 3 stage `0x1257B2`, 4 BP, 5 HP (VERIFIED run, `synth-filter-type-map.md` s2). **Raw 3 = LP+HP is an inference** of this note: the manual's sixth type, and the only one left; nd-matrix-1 measured it as "flat, a notch", and its decoder maps 3 to Lp12 (`cbin/synth_raw.rs:45`), `FilterModel` has no LP+HP | **SAMPLES**: `synth.filter.type` LP/BP/HP (3 lamps) |
| TYPE display, dial 2 KBD TRK (M p.32–33) | Off, 1/3, 2/3, 1 | `kFltKbdTrk` 0..3, default 2 → strip word 38 = 0, −1/3, −2/3, −1 Q31 (VERIFIED run, KL s3) | **no** |
| TYPE display, dial 3 DRIVE (M p.33) | Off, 1, 2, 3 | `kFltDrive` 0..3 (silent in the idle harness, KL s5); decode `/3` | **no** |
| FREQ knob 0..10 (photo) | cutoff (M p.33) | `kFltFreq` 0..127 → common word 1 top byte `k − 52` up to 117, `CUTOFF_TOP` above (VERIFIED run). Display Hz `FILTER_CUTOFF_HZ_TABLE` (VERIFIED). With a sounding voice: 12 knobs per octave (`synth-cutoff-voice-law.md`); idle tangent reading vs display **open** (KL s6) | **yes** (`synth.filter.freq`) |
| RES / FREQ HP knob (photo) | resonance; HP cutoff when LP+HP (M p.33) | `kFltRes` 0..127 → common word 7 float32 `−0.5 + k/127` (VERIFIED run). Its HP-cutoff role under LP+HP: **unknown** in nd-matrix-1 | **yes** as RES (`synth.filter.res`) |
| ENV AMT knob 0..10 (photo) | filter-envelope depth (M p.33) | `kFltEnvAmt` 0..127 → common word 13 float32 `k/127` (VERIFIED run) | **yes** (`synth.filter.env`) |
| Filter ENVELOPE button (photo), Shift = VELOCITY | ADR on dials; velocity on/off (M p.34) | `kFltEnvAtk/Dcy/Rls` → strip words 29..31, `k − 64` (VERIFIED run); decay 127 = Hold flag (VERIFIED); `kFltEnvVel` 0..1 (VERIFIED run) | **no** |

## 4. Amp

| Control (panel) | Stage 4 options | nd-matrix-1 id → law | nord-vst today |
|---|---|---|---|
| AMP ENVELOPE button (photo) | ADR on the dials; decay max = sustain (M p.34). Photo display: "3.0 ms  Inf  3.0 ms" | `kAmpEnvAtk/Dcy/Rls` 0..127 → strip words 26..28, rate index `k − 64` (VERIFIED run); decay 127 Hold flag common word 10 (VERIFIED). Display `ENV_ATTACK/DECAY/RELEASE_MS_TABLE` 0.5 ms .. 45 s (VERIFIED) | **SAMPLES**: `synth.attack/decay/release` as dedicated knobs (Electro), not display dials |
| VELOCITY (Shift+Envelope), two lamps "1" and "2" (photo); manual: four settings incl. off (M p.34), so 3 = both lamps (ASSUMED, same scheme as UNISON) | Off, 1, 2, 3 | `kAmpEnvVel` 0..3 → strip word 53 pair table (VERIFIED run, KL s3); engine `n/3` (ASSUMED, `synth_params.rs:27`) | **no** |

## 5. LFO

| Control (panel) | Stage 4 options | nd-matrix-1 id → law | nord-vst today |
|---|---|---|---|
| WAVEFORM button (photo) → display | Triangle, Sawtooth 1 (down), Sawtooth 2 (up), Square, S&H (M p.35) | `kLFOWave` 0..4 (enum, VERIFIED run as q16-only). Decode: 0 Tri, 1 SawDown, 2 Saw (up), 3 Square, 4 S&H (`synth_preset.rs:466`) | **no** |
| Destination button, lamps OSC PITCH / OSC CTRL / FILTER (photo; M p.35) | Off (no lamp), Osc Ctrl, Pitch, Filter | `kLFODst` 0..3. Decode: 0 Off, 1 OscCtrl, 2 Pitch, 3 Filter | **no** |
| RATE/TIME knob 0..10 (photo), Shift = MST CLK (photo; M p.35) | free Hz, or a Master Clock subdivision | `kLFORateClkDiv` 0..127, default 64 → exponential, ≈0.074 oct/step (VERIFIED run, shape); display `LFO_RATE_HZ_TABLE` (VERIFIED). `kLFOClkEnable` 0..1. Subdivision list under MST CLK: **not traced** for the LFO | **no** |
| MOD AMT knob 0..10 (photo; M p.35) | depth | `kLFOAmt` 0..127, default 32; silent in the idle harness, applied ARM-side (KL s5); decode `k/127` (ASSUMED) | **no** |

## 6. Voice and vibrato

| Control (panel) | Stage 4 options | nd-matrix-1 id → law | nord-vst today |
|---|---|---|---|
| VOICE button, lamps MONO / LEGATO (photo; M p.35) | Poly (no lamp), Mono, Legato | `kVoiceMode` 0..2 (enum, VERIFIED run). Value order Poly/Mono/Legato **ASSUMED**; the stored program keeps two bits (`legato`, `mono`, decode) | **yes** (`synth.voice` OFF/MONO/LEGATO) |
| LO / HI (Shift+Voice) (photo; M p.35–36) | Last, Lo, Hi priority (mono/legato only) | `kVoicePrio` 0..2; decode 1 Lo, 2 Hi | **no** |
| GLIDE knob 0..10 (photo; M p.36) | constant-rate glide, mono/legato | `kGlideRate` 0..127 → strip word 55, rate index `k − 64` (VERIFIED run). Engine instead uses `(k/10)²·2 s/oct` (**ASSUMED**, `synth_params.rs:19`) | **yes** (`synth.glide`) |
| VIBRATO button, lamps ON / DLY / WHL / A.T. / PED (photo; M p.38) | Off, On, Dly, Wheel, Aftertouch, Pedal | `kVibMode` 0..5; decode 1 On, 2 Delay, 3 Wheel, 4 AT, 5 Pedal (`synth_params.rs:137`) | **SAMPLES**: `synth.vibrato` DLY 1 / DLY 2 / WHEEL (Electro set) |
| Vibrato MENU (photo) → RATE / AMOUNT / DLY TIME (M p.38) | Rate 2.0..8.0 Hz; Amount 0..10; Dly Time: **manual lists 0.2 / 0.7 / 1.2 / 2.0 s** | `kVibRate` 0..127 → linear 2.0..7.9 Hz (VERIFIED run, KL s3); `kVibAmt` 0..50 (display 0..10), depth 92 cents at 10 (EMPIRICAL, one clip); `kVibDly` 1..30 → 0.1..3.0 s in 0.1 s (VERIFIED vs firmware display list, `synth_preset.rs:142`). **Manual and firmware disagree** on Dly Time; `kVibDly_obsolete` 0..3 is the four-option form | **no** |

## 7. Arpeggiator / Gate

| Control (panel) | Stage 4 options | nd-matrix-1 id → law | nord-vst today |
|---|---|---|---|
| ARP RUN (photo), Shift = KB SYNC (photo; M p.36, p.38) | run on/off; keyboard sync | `kArpRun` 0..1; `kArpKbdSync` 0..1 | **no** |
| Mode button, lamps POLY / ARP / GATE (photo; M p.36) | Arp, Poly, Gate | `kArpMode` 0..2; decode 0 Arp, 1 Poly, 2 Gate (`synth_params_arp.rs:24`) | **no** |
| PATTERN (Shift+mode) (photo; M p.36) | on / off | `kArpPtnEnable` 0..1 | **no** |
| RATE/TIME knob 0..10 (photo), Shift = MST CLK | 16..1200 BPM display (quarter notes; plays 1/8) (M p.37); or clock subdivision 1/2..1/32 incl. T | `kArpRateClkDiv` 0..127, default 54 → firmware table `R[v]` at `0x2BC3F0`, display `R/2` (VERIFIED, `synth/arp_rate.rs`); `kArpClkEnable` 0..1; 9 subdivisions `floor(9v/128)` (EMPIRICAL) | **no** |
| RANGE / ENV knob 0..10 (photo, red arc 1 2 3 and "ENV") | octave range 0..4 with in-between steps; Gate hardness (M p.36) | `kArpRange` 0..127 → `range_thirds` (decode); morph law measured (`morph-fw-law*.csv`) | **no** |
| MENU (photo), 5 pages (M p.36–37) | Direction Up/Down/Up-Down/Random + Zig Zag; Pattern preset + length 2..16; edit gate; accent; pan | `kArpDir` 0..3, `kArpZigZag` 0..1, `kArpPtnPreset` 0..28 (table VERIFIED, `synth-arp-patterns.md`), `kArpPtnLen` 1..15, `kArpPtnAcc/Dur/Pan` (32-bit words) | **no** |
| KB HOLD (photo), Shift = EXCLUDE (photo; M p.37) | hold all layers; exclude this layer | `kKbdHoldEnableCommon` 0..1, `kKbdHoldEnableLayer` 0..1 | **no** |

## 8. What the photo shows that the manual does not, and the reverse

- Photo only: the **SECTION** shift labels (manual: GROUP); the two-lamp encoding of AMP
  VELOCITY and UNISON (two LEDs for three levels, "3" printed between them on UNISON). nord-vst's
  `synth.unison.1/2/3` draws three lamps.
- Manual only: the six filter type names, the waveform lists, KBD TRK and DRIVE values, the
  vibrato menu, the arpeggiator menu pages: all on the display, invisible on a photo.
- The photo was not compared against `stage4_panel_flat.png` here; positions are the design
  session's (`.scratch/stage4-3d/`).

## 9. Unknowns

1. `kFltType` raw 3 = LP+HP: inferred (sixth manual type, only stage left); nd-matrix-1 does not
   model it, and how RES becomes the HP cutoff there is not traced.
2. `kOscBank` 1 vs 2: which is FM-H and which FM-I.
3. `kVoiceMode` value order, and `kMode` 0/1 against SAMPLES/ANALOG: read from defaults, not traced.
4. Vibrato Dly Time: firmware 0.1..3.0 s (30 steps) against the manual's four values.
5. `kLFOAmt`, `kFltDrive`, `kOscUnison` laws: silent in the idle harness (KL s5); only the decode's
   linear reading exists.
6. Glide: the ARM rate index is VERIFIED, but the seconds-per-octave behind it are not; the engine's
   `(k/10)²·2 s` is ASSUMED.
7. LFO and arp MST CLK subdivision lists: the arp's nine are EMPIRICAL (third-party decoder); the
   LFO's are not read.
8. FM: ids and lists VERIFIED, but nd-matrix-1's firmware FM stages are not wired (ticket 01).

## 10. Count against nord-vst

Of the ANALOG panel's controls, nord-vst has today, with the Stage 4 function: layer levels and
on, SUSTPED/PSTICK, octave, FREQ, RES, filter ENV AMT, UNISON, MONO/LEGATO, GLIDE. In
Electro/SAMPLES form only: category select + model knob, ADR knobs, filter type (3 of 6), vibrato
(3 of 5 modes), KB zone. Absent: MODE, WAVEFORM SELECT with TYPE/CAT/WAVE, OSC CTRL, PITCH/SMP and
tuning, oscillator envelope and its ENV AMT, FILTER ON, KBD TRK, DRIVE, filter and amp envelope
selection and velocity, the whole LFO, LO/HI, vibrato menu, the whole arpeggiator / gate, KB HOLD,
SECTION/GROUP, PAN, pitch-stick range.
