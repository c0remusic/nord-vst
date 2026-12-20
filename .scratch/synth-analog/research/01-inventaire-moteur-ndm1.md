# Inventory of nd-matrix-1's synth engine: firmware or engine, block by block

Ticket: [01](../issues/01-inventaire-moteur-ndm1.md). Source read: `C:\tools\src\nd-matrix-1-fx`
at commit `88cceab` (2026-11-26), read-only, nothing run there. Paths below are relative to
`crates/nord-core/src/` unless they start with `docs/`.

Tags are nd-matrix-1's own (`.agents/rules/provenance-in-code.md`): **VERIFIED** = reproduced
against the SHARC oracle / ARM harness by a named tool, **EMPIRICAL** = measured on hardware
clips or read from the manual, **ASSUMED** = reading. "Firmware" below means a port of a named
DSP (Core2 `0x12xxxx`) or ARM (`0xC0xxxxxx`) routine; "engine" means nd-matrix-1's own DSP.

## 1. What "wired" means: the default configuration

The default every front end gets is `FirmwareOptions::default()` (`render_opts.rs:466-525`) on top
of `SynthLayer::new` (`synth/mod.rs:543-665`). Relevant defaults:

| Switch | Default | Where |
|---|---|---|
| `chain` | `FirmwareStrip` (strip chain on) | `synth/mod.rs:553`, `render_opts.rs:472` |
| `strip_stages` (firmware oscillator stages) | on | `synth/mod.rs:562`, `render_opts.rs` `synth_stages: true` |
| `p_table` | `Some(PTable::FITTED)` (EMPIRICAL rows) | `synth/mod.rs:558` |
| `fw_resonance` | on (D223) | `synth/mod.rs:565` |
| `knob_laws` | on (D57) | `synth/mod.rs:575` |
| `firmware_velocity` | on (D142) | `synth/mod.rs:555` |
| `arp_firmware_walk`, `arp_firmware_gate` | on (D166, D168) | `synth/mod.rs:647,649` |
| `filter_engine` | `Zdf`, but the strip chain forces the firmware family | `synth/mod.rs:595`, `synth/render.rs:559-560` |
| `fw_stage3`, `wave_bank`, `fw_env_law`, `fw_adr_law`, `settled_rates`, `filter_type_gain`, `unison_fw_weights`, `osc_env_fw_pitch`, `measured_laws`, `gain_dezipper` (explicit), `fw_filter_law` | off | `synth/mod.rs:563-574,590,626`; `render_opts.rs:466-525` |
| FM stages (`fw_fm/`) | not reachable from the render at all | `synth/fw_fm/mod.rs:12-14` |

`SynthLayer::legacy` (`synth/mod.rs:520-541`) and `--legacy-all` (`render_opts.rs` `legacy_all`)
turn the whole firmware path off; that is the A/B reference, not the default.

Stale text to beware of: `docs/specs/synth-engine.md` s4.2 still ends with "default stays
`Legacy` (TD-11)", and `synth/fw_adr_chain.rs:1` / `synth/fw_strip_cutoff.rs:1` say "not wired into
the voice render". The code contradicts all three: the strip chain is the default
(`synth/mod.rs:553`), and it steps `fw_adr_step` (`synth/strip_path.rs:267,388`) and the strip cutoff
law (`synth/fw_coef_memo.rs:31-39`, `synth/strip_map.rs:84-91`). The spec's own opening line of
s4.2 ("default since the D22 flip") is the current one.

## 2. Inventory table

"Golden" names the test that holds the Rust to its reference; "oracle" is the SHARC emulator
`sharc-org` running the ORG core 2 image, "Python model" is nd-matrix-1's bit-exact equation model
checked against that oracle.

### 2.1 Oscillators (ANALOG)

The 45 ANALOG waves (8 categories) reach 34 distinct Core2 stage routines
(`docs/research/synth-wave-stages.md` s2, VERIFIED run). `FwStage::from_category_wave`
(`synth/fw_stages/mod.rs:90-121`) maps 24 of them to a modelled stage; SHAPE wave 0 has its own
path (`fw_shape.rs`). 25 of 34 routines are ported; 9 are not.

| Block | File | Routine | Provenance | Golden / tolerance | Wired |
|---|---|---|---|---|---|
| PURE 6 White Noise | `synth/fw_stages/mod.rs`, `laws.rs` | `0x121FD8` | VERIFIED (320/320 oracle words; LCG bit exact) | `tests_fw_stage_golden.rs` (16 steps) | yes (default) |
| SUB OSC 0 Square Saw | `synth/fw_sub.rs` | `0x12179A` | VERIFIED (320/320) | `tests_fw_stage_golden8.rs`, < 3e-5 | yes |
| SYNC 1 Triangle | `synth/fw_sync1.rs` | `0x1226DD` | VERIFIED (320/320); ratio word 1 ASSUMED (`fw_sync1.rs:12`) | `tests_fw_stage_golden7.rs`, < 3e-5 | yes |
| SYNC 2 Saw (hard sync) | `synth/fw_sync.rs` | `0x122A32` | VERIFIED (960/960) | `tests_fw_stage_golden5.rs`, 4.2e-7 | yes |
| SYNC 3..5 Square/Pulse | `synth/fw_sync3.rs` | `0x122C5C` | stage VERIFIED (960/960); idle pulse word and spread scale ASSUMED | `tests_fw_stage_golden6.rs`, < 2e-5 | yes |
| SYNC 6 / 7 / 8 Chop | `synth/fw_sync6.rs` | `0x1239BE`, `0x123C7C`, `0x123FE9` | VERIFIED (320/320 each) | `tests_fw_stage_golden7.rs`, < 2e-5 | yes |
| SYNC table | `synth/fw_sync_table.rs` | `DM(0xB074C..)` | derived numbers read from the oracle after boot | via the SYNC goldens | yes |
| SHAPE 0 Triangle | `synth/fw_shape.rs` | `0x1212D3` (helper `0x1251D4`) | VERIFIED (320/320 in Python, Rust within 1.9e-6, spec s4.2) | `tests_fw_shape_golden.rs` | yes: default table mode feeds `shape = row.shape x Osc Ctrl` (`synth/render.rs:153-162`) |
| SHAPE 2 Square | `synth/fw_stages/mod.rs` | `0x121AB5` | VERIFIED at the idle shape word only (spec s4.3) | `tests_fw_stage_golden2.rs`, 1.8e-7 | yes |
| SHAPE 3 Half Sine, 4 Parabolic | `synth/fw_shape34.rs` | `0x120F55`, `0x12145E` | stage VERIFIED (320/320); P block ASSUMED | `tests_fw_stage_golden9.rs`, < 2e-5 | yes |
| SHAPE SINE 0, 1, 2, 5 | `synth/fw_sine_warps.rs` | `0x123427`, `0x1235C9`, `0x1232A5`, `0x122F1F` | VERIFIED at the idle shape word; `s5` knob scale ASSUMED to follow Osc Ctrl (`fw_sine_warps.rs:11`) | `tests_fw_stage_golden2.rs`, `golden3.rs`, < 2e-6 .. 2e-5 | yes |
| SHAPE SINE 3 Squeeze | `synth/fw_sine3.rs` | `0x12377D` | VERIFIED (320/320) | `tests_fw_stage_golden5.rs` | yes |
| SHAPE SINE 4 Fold | `synth/fw_sine_hp.rs` | `0x120DAB` | VERIFIED; HP coefficient `c` is the idle value, writer not found: ASSUMED | `tests_fw_stage_golden4.rs`, < 2e-5 | yes |
| MULTI (6 waves) | `synth/fw_stages/mod.rs`, `words.rs` | `0x121C54` | stage VERIFIED; per-wave constants ASSUMED in placeholder mode; VERIFIED P words in `--synth-p verified` | `tests_fw_stage_golden.rs`, `golden11.rs` (3.6e-4) | yes (placeholder constants) |
| SUPER 0 Saw | `synth/fw_stages/mod.rs` | `0x121D6D` | stage VERIFIED; ratios, weights, spread scale ASSUMED (default); VERIFIED words opt-in | `tests_fw_stage_golden.rs`, `golden11.rs` | yes |
| SUPER 1 Square | `synth/fw_super1.rs` | `0x121E9D` | stage VERIFIED; ratios / weights ASSUMED | `tests_fw_stage_golden5.rs`, < 1e-5 | yes |
| SUPER 2..4 Organ, Bright | `synth/fw_super2.rs` | `0x124985` | stage VERIFIED (320/320); sample sign extension, ratios, weights ASSUMED; tables from `docs/research/data/synth-super24-tables.txt` | `tests_fw_stage_golden10.rs` | yes |
| MISC 0 Pink, 1 Red, 2 Bell | `synth/fw_misc.rs` | `0x122030`, `0x122151`, `0x122417` | VERIFIED (320/320 each) | `tests_fw_stage_golden8.rs`, < 3e-5 | yes |
| Saw helper (PURE Saw, SHAPE 1 Saw, SuperSaw partners) | `synth/hw_saw.rs` | helper `0x12501F` (not the stage) | helper VERIFIED (closed form vs oracle 5.9e-8); that PURE Saw *is* this helper with this sign: ASSUMED (spec s3.1) | `tests_hw_saw_golden.rs` (512 points, 2e-6) | yes: strip chain forces `SawModel::FirmwareSy` (`synth/render.rs:190-194`) |
| **Not ported**: PURE 0 Sine, 1 Triangle, 2 Saw, 3..5 Square/Pulse | `synth/render_va.rs` (PolyBLEP / naive sine-tri) | stages `0x120CD0`, `0x121183`, `0x1215FB`, `0x121B99` | engine; follow-up open (`synth-wave-stages.md` follow-up 2) | `render_va.rs` unit tests only | yes, as engine waveforms |
| **Not ported**: SUB OSC 1, 2; SYNC 0; SHAPE 1; SHAPE SINE 6 | `synth/render_va.rs` | `0x121867`, `0x1219C3`, `0x12255D`, `0x12169D`, `0x1230DF` | engine fallback (no `FwStage`, `fw_stages/mod.rs:119`) | none | yes, as the decoded legacy waveform |
| P block of each stage (ratios, weights, gain) | `synth/p_words.rs`, `p_stage_words.rs` | ARM writers `0xC01C72CC`, `0xC01C7550`, `0xC01C94CC` via `0xC01CE7D8` | words VERIFIED by run (`p_words.rs:1-16`); writer for a loaded program OQ22 | `tests_fw_stage_golden11.rs` | opt-in (`--synth-p verified`) |
| Per-wave level / brightness table | `synth/p_table.rs`, `p_block.rs`, `p_type.rs` | none | EMPIRICAL (fitted to hardware clips, `docs/research/synth-validation.md`) | `nord-tools` CSV checks | yes (default `FITTED`) |
| VA waveforms (Saw, SuperSaw 7 voices, Pulse, Triangle, Sine) | `synth/render_va.rs`, `synth/dsp.rs` (PolyBLEP), `synth/mod.rs:263-278` (detunes) | none | engine (PolyBLEP, "Roland/Nord" detune constants) | unit tests | yes for waves without a stage; legacy chain |
| Measured laws (16-voice SuperSaw, env depth, vibrato) | `synth/measured.rs` | none | EMPIRICAL (Audible Genius YouTube clips) | — | opt-in (`--measured-laws`) |

### 2.2 Other oscillator modes

| Block | File | Routine | Provenance | Golden | Wired |
|---|---|---|---|---|---|
| WAVE bank (46 tables) | `synth/fw_wave.rs`, `fw_wave_tables.rs` | stage `0x1247B6`, registry `0xC02FD4B0` | VERIFIED (320/320; table 0 layout 1970/1970); tables read from the user's OS image at run time, never committed | Python model `tools/synth_stage_wave.py` | opt-in (`--synth-wave-bank` / `NS4_WAVE_TABLES`); default is the engine 64-table placeholder (spec s4.4) |
| Wavetable placeholder | `synth_wavetable.rs` (outside `synth/`) | none | engine (Lanczos Fourier tables, spec s2) | — | yes |
| FM stages 1 / 2 | `synth/fw_fm/stage1.rs`, `stage2.rs` | `0x124269`, `0x12453F` | VERIFIED (1240/1240, 1040/1040 words) | `tests_fw_fm_golden.rs` (20 goldens, 1e-3, measured 6e-7) | **no**: not reachable (`fw_fm/mod.rs:12-14`) |
| FM band tables / generator | `synth/fw_fm/table.rs`, `generator.rs` | ARM `0xC01CB0DC..0xC01CBF38` (strip apply `0xC01CE7D8`) | VERIFIED (30/30 variants, within 1 ulp) | `fw_fm/golden.rs` | no |
| FM voice wiring | `synth/fw_fm/voice.rs` | — | partly VERIFIED; `x = 0.2` ASSUMED; position word / partial ratios open (OQ22) | — | no (`voice.rs:6`) |
| FM default path | `synth/render.rs:453-466`, `synth/dsp.rs` `FM_RATIOS` | none | engine (2/3-op PM, "classic" ratio table) | `tests_osc_lfo.rs` | yes |
| SAMPLES oscillator | `synth/sample_osc.rs`, `crate::sinc` | 12-tap x 256 Kaiser kernels at DM `0xE3400`; key rule | kernels VERIFIED (1 ulp); key rule VERIFIED run; pitch entry ASSUMED (spec s7) | `tests_sample_pitch.rs` | yes (key rule default, `sample_pitch_fw` opt-in) |

### 2.3 Filter

| Block | File | Routine | Provenance | Golden | Wired |
|---|---|---|---|---|---|
| LP24 / BP / HP (two resonant sections) | `synth/fw_filter.rs`, `fw_filter_tables.rs` | `0x12566E`, `0x125913`, `0x125A50`; tables A/B/C at DM `0xB0D0F`/`0xB1015`/`0xB0D90` | VERIFIED bit exact (0 mismatches, `tools/tests/test_synth_filter_model.py`); stage vs oracle 3.3e-5 .. 1.4e-4 of peak (D122) | `tests_fw_filter_golden.rs` | yes (strip chain forces it, `synth/render.rs:559-560`) |
| LP12 | `synth/fw_filter.rs` (`Lp2`), `fw_filter_table_d.rs` | `0x1253BD`, table D `0xB0F94` | VERIFIED word for word | `table_equals_the_research_csv` | yes |
| Ladder24 | `synth/fw_ladder.rs`, `fw_ladder_tables.rs` | `0x12549D` | VERIFIED (1840/1840 over 40 trials); panel cutoff to position `p` ASSUMED | `tests_fw_ladder_golden.rs`, `tests_fw_ladder_strip.rs` | yes (selected with `strip_stages`, `fw_filter.rs:76-81`) |
| "LP+HP" (raw `kFltType` 3) | `synth/fw_stage3.rs`, `fw_stage3_tables.rs` | `0x1257B2` | VERIFIED (1840/1840) | `tests_fw_stage3_golden.rs` | **opt-in** (`--synth-stage3`); default plays LP12 in its place (61 of 988 factory layers, spec s4.6) |
| Type to stage map | `synth/fw_filter_law.rs` | identity table `bank0_CODE@0x2F72F0` | VERIFIED (18/18 layers) | — | yes |
| Resonance to table position | `synth/fw_filter_law.rs` | smoother `0.995` per pass, `DM(0xC2926)` | VERIFIED oracle (128 knobs, D214) | in-module tests | yes (D223) |
| Strip word 3 to `R` | `synth/fw_strip_cutoff.rs`, `strip_map.rs` | `pc 0x125F80..0x125FEE`, table `DM(0xB0BA2)` | law VERIFIED (19 pairs, 5e-6); closed form EMPIRICAL (1e-6); panel Hz to word ASSUMED | `matches_oracle_pairs` | yes |
| Cutoff factors per wave / type | `synth/p_type.rs`, `p_table.rs` | none | EMPIRICAL (fitted); the derived alternative `fw_filter_law` (one factor 1.015) is opt-in | — | yes (fitted) |
| Filter gain by type | `synth/filter_gain.rs` | none (oracle ratio) | EMPIRICAL / VERIFIED against CSV | `table_matches_the_oracle_csv` | opt-in |
| Envelope / LFO into cutoff, semitone law | `synth/fw_cutoff_env.rs` | ORG core 2 index sum, tap `DM(0xC2925)` | VERIFIED (17 + 8 points within 0.6 %, D207, D236) | in-module tests | **opt-in** (`--synth-fw-env-law`); default is engine `2^(8 amount level)` EMPIRICAL (`synth/mod.rs:244`) |
| ZDF ladder / SVF | `synth/dsp.rs` `ZdfFilter` | none | engine | — | only on the legacy chain |
| Coefficient memo | `synth/fw_coef_memo.rs` | — | perf only, bit identical | in-module test | yes |

### 2.4 Envelopes and velocity

| Block | File | Routine | Provenance | Golden | Wired |
|---|---|---|---|---|---|
| ADR record step `[a, b, thr, link]` | `synth/fw_adr_chain.rs` | `pc 0x1274EB..0x127AFF` | VERIFIED bit exact (`golden_*`, `tools/synth_adr_oracle.py`); one step per pass ASSUMED, later pass = 2 frames VERIFIED (D237) | `golden_*` tests | yes (`synth/strip_path.rs:267,388`) |
| Rate tables (default) | `synth/fw_env_rates.rs` | installer `0x12720F..0x127281` | VERIFIED against a CSV that is **STALE**: read after 3 passes, 104/129 indexes off > 2 % (`fw_env_rates.rs:10-13`) | `tables_equal_the_research_csv` | yes (`DEFAULT_TABLES = LEGACY_TABLES`, `fw_env_rates.rs:122`) |
| Rate tables (settled) | `synth/fw_env_settled.rs` | same installer, after the 16-pass refresh | VERIFIED; interpolation between indexes ASSUMED | `tables_equal_the_settled_csv`, `tests_pass_period.rs` | opt-in (`--synth-settled-rates`, owner flip pending) |
| Knob to rate index (`knob - 64`) | `synth/fw_knob_laws.rs` | ARM edit ids | VERIFIED run (`synth-knob-laws.csv`) | in-module tests | yes (D57) |
| Panel seconds to index (layers without knobs) | `synth/strip_map.rs` | inverse of the DSP law | ASSUMED mapping; decay 0.18 x display EMPIRICAL | `tests_strip.rs` | yes (fallback) |
| Amp attack x velocity, decay stops at 0.5 | `synth/fw_adr_law.rs` | ORG core 2 amp chain, `DM(0xC0DCE)` | VERIFIED oracle (256/256 + 80/80 rows); audio keeps 0.5 ASSUMED | `tests_fw_adr_law.rs` | **opt-in** (`--synth-fw-adr-law`) |
| Osc env to pitch, firmware law | `synth_osc_env_word.rs` (outside `synth/`) | ARM word taper | VERIFIED per layer (D217, D222) | — | opt-in (`--synth-osc-env-morph`); default EMPIRICAL linear depth |
| Amp velocity `V`, filter env factor `F = G/128` | `synth/fw_velocity.rs` | ORG core 2 slot words `DM(0xC10B4)`, `DM(0xC2723)` | VERIFIED (768 rows, 1 ulp); how `V`, `F` multiply ASSUMED | `tests_fw_velocity.rs` | yes (D142) |
| Key velocity byte `g(vel)` | `synth/key_velocity.rs` | ARM key handler `0xC01EC690`, curve table `0xC02B3128` | table VERIFIED; S-curve fit EMPIRICAL (97/127 exact); linear use ASSUMED | `--check` in `tools/synth_velocity.py` | yes |
| Legacy one-pole ADSR | `synth/render.rs:205-225` | none | engine | `tests_envelope.rs` | legacy chain only |
| Gain de-zipper | `synth/gain_dezip.rs` | SY `SY1SY2` slew, pole 0.979 per SY frame | VERIFIED (2e-6); target latch at every 24 kHz tick ASSUMED | in-module tests | yes (forced by the strip chain, `synth/render.rs:195`) |

### 2.5 LFO, voices, glide, unison

| Block | File | Routine | Provenance | Golden | Wired |
|---|---|---|---|---|---|
| LFO oscillator (5 shapes, S/H hash) | `synth/render.rs:21-40` | none | engine; shapes and rate EMPIRICAL (DSoundman clip, rate within 2 %) | `tests_osc_lfo.rs` | yes |
| LFO to cutoff depth | `synth/render.rs:50-60` | — | engine `1 + 0.8 a lfo`, known too shallow (spec s5, OQ7); firmware `128 a lfo` semitones in `fw_cutoff_env.rs` opt-in | — | yes (engine) |
| LFO / vibrato pitch depth table | `synth_tables.rs` | firmware `0x2ca2c0` | VERIFIED (spec s6) | — | yes |
| Vibrato delay ramp 0.45 s | `synth/mod.rs:260` | none | EMPIRICAL (one clip) | — | yes |
| Voice allocation (16 voices, retrigger / first free / steal oldest-quietest) | `synth/voice_alloc.rs:82` | none | engine | `tests_osc_lfo.rs` | yes |
| Mono / Legato / priority | `synth/voice_alloc.rs` | none | EMPIRICAL (manual p.35) | `voice_alloc.rs` tests | yes |
| Glide | `synth/voice_alloc.rs:61-75`, `render.rs` | none | rate law EMPIRICAL (manual), scale `(k/10)^2 x 2 s/oct` ASSUMED (`synth/mod.rs:432-436`) | `glide_is_constant_rate_...` | yes |
| Unison ratios | `synth_tables.rs` `UNISON_VOICES` | firmware `bank0_CODE@0x2f9ee8` | VERIFIED ratios; voice count / panning EMPIRICAL; level `1/sqrt N` engine (3..6 dB low, VERIFIED gap) | — | yes; firmware lane weights opt-in (`--synth-unison-weights`) |
| Unison start phases | `synth/mod.rs:235-236` | none | ASSUMED | — | yes |

### 2.6 Arpeggiator, gate, pattern

| Block | File | Routine | Provenance | Golden | Wired |
|---|---|---|---|---|---|
| Arp walk pool Up/Down/UpDown | `synth/arp_pool.rs`, `arp.rs` | ARM pattern player (replays) | EMPIRICAL span fit to 14 ARM captures (`arp_pool.rs:7-11`) | `tests_arp_walk.rs` | yes (D166) |
| Gate length 2/3 step | `synth/arp_gate.rs` | pattern grid `0xC02BC1A0`, flag `[obj+0xC]` | VERIFIED by ARM execution; no hardware clip (OQ32) | `tests_perf.rs` | yes (D168) |
| Rate dial / step length | `synth/arp_rate.rs` | table `bank0_CODE@0x2BC3F0`, Glue `0xC011A51C`, player `0xC023B3EC` | VERIFIED (D66) | in-module tests | yes |
| Pattern presets 1..28 | `synth/pattern_presets.rs` | `GlueArpPtnPreset` table `0xC02BA860`, routine `0xC010FF50` | VERIFIED (ARM emulator) | `tests_pattern_tie.rs` | yes |
| Pattern tie rule | `synth/perf.rs:220` | compiler `0xC02424DC` | port of the rule | `tests_pattern_tie.rs` | yes |
| Gate smoother tau 9.19 ms | `synth/perf.rs` | ORG / PNO core 2 pass preamble | VERIFIED SHARC replay; pass length ASSUMED | `tests_perf.rs` | yes |
| ZIG ZAG, fractional RANGE | `synth/arp_order.rs` | none | EMPIRICAL (manual p.35-36); 4 semitones per third ASSUMED | `tests_pattern_edit.rs` | yes |
| Random, Poly, custom pattern, accent +32, KB Hold, KB Sync, clock sync | `synth/arp.rs`, `pattern.rs`, `perf.rs` | none (pan lane switch VERIFIED at `DM(0xC1F89..)`) | engine / ASSUMED (accent, division list) | `tests_perf.rs`, `tests_pattern_edit.rs` | yes |

### 2.7 Render paths

| File | Role | Wired |
|---|---|---|
| `synth/render.rs` | the per-frame loop: LFO, arp, envelopes, oscillator dispatch, filter, velocity, mix | yes, the only render entry (`render_frame`, line 9) |
| `synth/strip_path.rs` | firmware strip chain: saw / stage -> ADR records -> four-pole stage -> de-zipper; panel values via ASSUMED `strip_map.rs` | yes (default `chain`) |
| `synth/render_va.rs` | engine VA waveforms; also hosts the SHAPE 0 stage call and the firmware saw switch | yes |
| `synth/hw_saw.rs` | firmware saw helper `0x12501F` | yes in the strip chain |
| `synth/measured.rs` | EMPIRICAL clip laws | opt-in |

## 3. Counts

Oscillator stages: of the 34 ANALOG stage routines, **25 are ported and wired** (24 through
`FwStage`, plus SHAPE 0) and **9 are not** (`0x120CD0`, `0x121183`, `0x1215FB`, `0x121B99`,
`0x121867`, `0x1219C3`, `0x12255D`, `0x12169D`, `0x1230DF`): PURE Sine / Triangle / Saw / Square
/ Pulse 33 / Pulse 10, SUB OSC 1-2, SYNC 0, SHAPE 1 and SHAPE SINE 6 play engine waveforms.

Other blocks (one count per row of tables 2.2-2.6 plus the non-stage rows of 2.1; data tables and
the perf memo left out):

- **Firmware, wired by default: 19** — saw helper `0x12501F`, LP24/BP/HP, LP12, Ladder24,
  type-to-stage map, resonance position, strip cutoff law, ADR record step, knob-to-index law,
  velocity `V` / `F`, key-velocity byte, gain de-zipper, LFO pitch depth table, unison ratios, arp
  gate, arp rate, pattern presets, pattern tie rule, gate smoother.
- **Firmware, present but opt-in or unreachable: 8** — FM stages + generator + voice (unreachable),
  WAVE bank, stage `0x1257B2`, semitone cutoff law, amp-attack / sustain law, settled rate tables,
  osc-env pitch law, VERIFIED P words.
- **Engine-only: 18** — VA waveforms, engine FM, wavetable placeholder, LFO oscillator, LFO cutoff
  depth, voice allocation, mono / legato / priority, glide, unison level and start phases, vibrato
  ramp, per-wave P table and cutoff factors (EMPIRICAL), filter gain by type, panel-to-strip-word
  mapping, arp walk pool (fit to ARM replays), ZIG ZAG / fractional RANGE, Random / Poly / pattern
  extras, legacy ZDF + ADSR, measured laws.

Several "wired firmware" blocks still carry ASSUMED inputs (P block, `s5` scale, panel mapping),
and the default envelope tables are the stale ones; section 4.

## 4. What is unknown

- **OQ22, the P-block writer of a loaded program**: ratios, weights, gain and shape words that
  the stages read (`p_block.rs:3-8`, `fw_stages/mod.rs:8-10`). Every stage is exact for a given
  P block, but the block the hardware uses for a program is not reachable; the level and brightness
  per wave are therefore EMPIRICAL fits (`p_table.rs`). Spread / shape knob scale `s5` is ASSUMED
  to follow Osc Ctrl for most stages.
- **The 9 unported stage routines** above; follow-up 2 of `docs/research/synth-wave-stages.md`.
- **Panel value to strip word for cutoff** (ASSUMED inverse, `strip_map.rs:10,21`), the Ladder
  cutoff-to-position law (ASSUMED, spec s4.1), and the `1.971 x` display unit (ASSUMED,
  `fw_filter_law.rs:23-26`).
- **Envelope default tables are stale** (`fw_env_rates.rs:10-13`); the settled ones are VERIFIED
  but not the default because the 17-clip score is worse (spec s4.8, D237). Which to port is a
  decision for this map, not a fact.
- **The semitone cutoff law** (VERIFIED) is off by default for the same reason: the fitted cutoff
  factors it multiplies were fitted without it (spec s4.7, D236).
- **FM**: voice wiring (position word, partial ratios `bank0_CODE@0x2D82A8`, `x = 0.2`) open,
  OQ22 (`fw_fm/voice.rs:16`); the default FM is engine.
- **WAVE bank**: only the boot table is derived without the user's OS image; per-wave loader
  transform open (`fw_wave.rs:10-11`). Tables are firmware rodata: nd-matrix-1 never commits them.
- **LFO**: no firmware routine located; cutoff depth scale open (OQ7, spec s5).
- **Voice allocation, glide scale, unison level**: no firmware routine named anywhere in
  `synth/`; all engine.
- **Arp walk span** is a fit to ARM replays, not a port of the walk routine (`arp_pool.rs:7`);
  gate 2/3 has no hardware clip (OQ32).
- **Sample rate**: the strip runs at the engine rate with the SY knee rescaled (`hw_saw.rs`,
  spec s3.1); the stage rate `2F` and "pass = 2 frames" are partly ASSUMED (spec s4.6) — feeds
  ticket 04.
- Polyphony: `MAX_SYNTH_VOICES = 16` per layer (`synth/mod.rs:233`) against the spec's "46-voice"
  (spec s1); the hardware count per layer is not established in `synth/`.
