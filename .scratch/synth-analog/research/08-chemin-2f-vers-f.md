# Research 08: the firmware's path from 2F to F

Ticket: [08 The firmware's path from 2F to F](../issues/08-chemin-2f-vers-f.md).
Checked 2026-11-29. Source: nd-matrix-1 at `C:\tools\src\nd-matrix-1-fx`, rev `88cceab`
(tree clean before and after, read only; nothing built or run there). Paths under nd-matrix-1
are given from `crates/nord-core/src/` unless they start with `docs/` or `tools/`.

Tags in this note: **VERIFIED** = read in code or in a recorded trace and cited here, or
computed here (section 5); **ASSUMED** = a reading, mine or nd-matrix-1's; **UNKNOWN** = no
source found. Where nd-matrix-1 tags a claim itself, its tag is quoted alongside.

## 1. Short answer

| Question | Answer | Tag | Source |
|---|---|---|---|
| Q1. Where the ORG Core 2 stage output goes | Into the per-channel stage record, **4 samples per lane per pass, written in place by the filter stage**, at `DM(0xC1F96 + 0x36 c)` then `0xC2942 + 0x34 c`. On the captured ARM stream no stage moves it on: the pass buffers `0xB0000..0xB2FFF` and every output lane stay silent | VERIFIED (nd-matrix-1 run) | `docs/research/synth-e2e-oracle-vs-native.md` s1 row 1, s4; D132 |
| Q1. Rate of that record | 2F: 4 stage samples per pass, pass = 2 frames of F | VERIFIED via pitch; "pass = 2 frames" EMPIRICAL / ASSUMED in nd-matrix-1 | `synth-super-lp24-clips.md` s7; `synth-e2e-oracle-vs-native.md` s1 row 3 |
| Q1. Rate at which tone chips hand audio on | 2 frames of F per pass, `[L0 R0 L1 R1]` lane pairs (PNO core 1, measured); FX takes 4-frame blocks at F | VERIFIED for PNO core 1 and FX; not observed for the synth | `pno-full-pass.md` s1 row 2; `sharc-audio-bus.md` s3 |
| Q1. Firmware 2F to F routine | **None found, none captured, none ported.** nd-matrix-1 states it as open: "whether a later stage decimates 2:1 to the DAC rate" | UNKNOWN | `synth-super-lp24-clips.md` s7 (end of the paragraph after the table) |
| Q1. Voice gain at F on the ANALOG path | The 0.979 smoother at F is the **SY1SY2** voice loop (56 SAMPLES voice records). No source puts the ORG Core 2 ANALOG voice through it | that smoother VERIFIED; its use on ANALOG ASSUMED (by nd-matrix-1, untagged) | `synth-voice-control.md` s4; `synth/gain_dezip.rs` l.1, 13-17 |
| Q2. nd-matrix-1 at `fs = 2F`: phase, envelope, filter | Phase increment `dt = f / fs` equals the firmware increment `f r / 2` (r = 1) to 1 float32 ulp; envelope period `2 fs / F` is exactly 4.0; filter `R = tan(pi fc / fs)` is the firmware law `tan(pi fc / 2F)` | VERIFIED (code + section 5) | `synth/render.rs` l.356; `synth/strip_path.rs` l.225; `synth/fw_filter.rs` l.166-173; `synth/fw_cutoff_env.rs` l.35-39, 75-79 |
| Q2. What does not land | `i_sy = f / F` stays the same at any `fs`, so every fade, width and sync law sees **twice** the firmware's per-sample increment at 2F (saw knee 5 kHz in nd-matrix-1, 10 kHz under the 2F reading); the de-zipper becomes `sqrt(0.979)` per 2F sample; the control tick is 21.7 kHz, not 24 kHz; the cutoff word still saturates at 10.9 kHz (F law) | VERIFIED (code + section 5); which knee the hardware has: ASSUMED 10 kHz | sections 3.2 to 3.5 |
| Q2. Can a 2F render of nd-matrix-1 be the reference | **Not as a firmware reference.** It is a reference for nd-matrix-1's model only, and it encodes the `i_sy` divergence. The rate-free references already exist: the per-stage golden tables and Python bit-exact models are in stage samples, so they are 2F vectors as they stand | ASSUMED (reading of how the goldens are built) | section 3.6 |
| Q3. How nd-matrix-1 runs envelopes and gain at one rate | Envelopes: a fractional pass clock per voice steps both ADR chains every `2 fs / F` engine frames and holds the level in between. Gain: the de-zipper runs every engine frame with the pole rescaled; its target latches every `round(fs / 24 000)` frames. Gate: a per-frame one-pole with the firmware time constant | VERIFIED (code) | `synth/strip_path.rs` l.302-321; `synth/gain_dezip.rs` l.41-43, 57-70; `synth/perf.rs` l.16-22, 315 |
| Q3. What that means for a port at 2F | Envelope: one record step every 4 samples, which is exactly the firmware cadence; which of the 4 samples it lands on is UNKNOWN. Gain at F: nd-matrix-1 offers nothing to copy (it has no second rate), and the firmware block itself is not shown to be on the ANALOG path. Gate: one step of `c = 0.005` every 4 samples is the firmware law; nd-matrix-1's per-sample form matches it only in time constant | VERIFIED / UNKNOWN as marked | section 4 |

## 2. Q1: where the Core 2 output goes

### 2.1 What is measured

- One ORG Core 2 pass calls each channel's filter stage once, and the stage works on 4
  consecutive samples. The four filtered samples are "written 1:1 to `0xB0000..` (no 2:1
  downsampling)". VERIFIED by nd-matrix-1 re-run (`sharc-org ... --watch 0xC2938:12`).
  Source: `docs/research/synth-super-lp24-clips.md` s5, first bullet, and s7 table row 1.
- The oscillator advances `note / (2F)` cycles per stage sample: `inc = f r 2^31` in Q32, with
  the ARM pitch word `f = DM(0xC1F79) = note / F` (note 60: `0x3bc585c6 = 261.6256 / 43 402.34375`).
  Pitch is right only at a stage rate of 2F, with `r` about 1.0 after the ARM strip apply.
  VERIFIED. Source: `synth-super-lp24-clips.md` s7 rows 2-4.
- On a real ARM stream (five factory programs), the voice "ends in the channel record, 4 samples
  per pass at `DM(0xC1F96 - 13)`, written in place by the B (filter) stage". The pass buffers and
  every output lane (`--lane` sets 0..3) stay silent: "No ARM word in the recall or the key path
  installs a mix or output stage that moves it into `0xB0000..0xB2FFF`". VERIFIED (run). Source:
  `synth-e2e-oracle-vs-native.md` s1 row 1, s4; `docs/DECISIONS.md` D132 (l.1618-1626).
- The ARM sends the key word to **PNO core 2**, not ORG core 2; both images give the same voice
  for the same words. VERIFIED. Source: `synth-e2e-oracle-vs-native.md` s1 row 2. So the
  ANALOG voice of a played note may run on PNO core 2 (same Core 2 program), not ORG core 2.
- The measured pitch agrees with 4 samples per pass at 86 804.69 Hz to under 1 cent on 2 of 5
  programs, within 5 cent on 4. EMPIRICAL in nd-matrix-1, which keeps "pass = 2 frames"
  ASSUMED. Source: `synth-e2e-oracle-vs-native.md` s1 row 3, s5 last bullet.
- A tone chip that does reach an output lane (PNO core 1, organ) hands on **2 frames of a
  stereo pair per pass**, `[L0 R0 L1 R1]` behind the pointers `DM(0xB0159..0xB015E)`. VERIFIED
  for PNO core 1. Source: `docs/research/pno-full-pass.md` s1 row 2. The bus model takes
  "tone chip 2 (PNO lane pair) frames per pass, FX 4" as VERIFIED, and the topology between
  chips as ASSUMED. Source: `docs/research/sharc-audio-bus.md` s3.

So the Core 2 synth stage makes 4 samples per lane per pass, and a tone-chip output lane carries
2 frames per pass. If the ANALOG voice reaches a lane at F, a 2:1 step sits somewhere between
the channel record and the lane. **Where, and what filter it uses, is UNKNOWN.** No nd-matrix-1
note or code names a routine for it, no capture shows it, and nothing in `synth/` ports one
(grep of `synth/` for `rate_match|resampl|oversampl|decimat`: only the SAMPLES kernel comment of
`sample_osc.rs`, as research 04 s3 found).

### 2.2 Candidates nd-matrix-1's notes mention

None of these is shown to be the 2F to F step. Each is listed with what is known.

| # | Candidate | What is known | Tag | Source |
|---|---|---|---|---|
| a | A later Core 2 stage (mix / output) that the captured stream never installs | "Output stage: find which ARM message installs the mix / output hand-over for synth layers" is an open follow-up; the stated open item is "whether a later stage decimates 2:1 to the DAC rate" | UNKNOWN | `synth-e2e-oracle-vs-native.md` s6 item 5; `synth-super-lp24-clips.md` s7 |
| b | The layer-mix multiply of the Core 2 pass at `0x1285B8` (`0x1285D2 + 0x24 k`) | Reads the slot buses `0xB135C + 8 s`, multiplies by the smoothed gate, writes the output buffers (`I2 = DM(0xB2EF5)`, `I4 = DM(0xB2EF6)`, here `0xB0000` / `0xB0028`). It is a multiply, not a filter; for the synth chord the bus is **0 in all 700 of 700 passes**, so the synth audio does not pass through it in the replay (OQ43) | VERIFIED (pcs, zero count); its role for the synth UNKNOWN | `docs/research/gate-float-consumer.md` s1 rows 4, 6; s2 |
| c | FX image routines `0x122A1D`, `0x122B1D` | "circular write, FIR with PM coefficient pairs, then a loop of 2nd-order sections ... decimating/interpolating FIR + IIR (oversampling filters)". Shape EMPIRICAL, name ASSUMED; on the FX chip, so after the hand-over | EMPIRICAL shape, ASSUMED role | `docs/research/fx-dsp-map.md` routine table, row `0x122A1D` |
| d | FX fs/4 low-pass banks (`0x120FDB`, `0x12417E`, `0x1247CE`) and the reverb input half-band | Three 4-frame biquads around a modulated delay; the reverb's input biquads are a half-band, then frames 0 and 2 are taken: a decimation **F to F/2** inside the reverb, not 2F to F | EMPIRICAL / VERIFIED as cited | `fx-dsp-map.md` row `0x120FDB`; `docs/research/reverb-stage-gain.md` l.83 |
| e | SY1SY2 resampler `0x1C10EE` and the 12-tap x 256-phase kernels | The SAMPLES voices' interpolator, on SY1SY2; ANALOG voices are not there | VERIFIED (SAMPLES), not applicable | `docs/ARCHITECTURE.md` s4.2; `docs/research/emulation-coverage.md` l.15; research 04 s3 |
| f | No filter: every second sample dropped, or the lane carrying 4 samples per pass | No evidence either way | UNKNOWN | none |

### 2.3 The "voice gain at F" of the ticket

The ticket places the voice gain at F between the Core 2 output and the FX. The only F-rate
gain law in the sources is the **SY1SY2** smoother: the ISR step 4 loop (PC `0x1C06E8..0x1C070B`,
56 iterations) over voice records at `0x92400 + 0x38 k`, `s' = t + 0.979 (s - t)` once per audio
ISR. VERIFIED (oracle). Source: `synth-voice-control.md` s4. Those 56 records are the SAMPLES
voice pool (research 04 s2, `sy-smp-audio.md`). `synth/gain_dezip.rs` l.1 calls it the "Voice
gain de-zipper of the synth DSP (`SY1SY2`)", and nd-matrix-1 applies it to every synth voice of
the strip chain, ANALOG included (`synth/render.rs` l.195-198, 622-626), with no tag on that
choice. That ANALOG voices pass through SY1SY2's gain loop: **ASSUMED** by nd-matrix-1, no
source shown. The gain stages verified on the Core 2 side are the ADR amp chain (once per pass)
and the gate smoother on the slot bus (once per pass, `c = 0.005`; `gate-float-consumer.md`
s1 row 3).

## 3. Q2: nd-matrix-1's constants at `SynthLayer::new(2F)`

### 3.1 What lands exactly

| Quantity | nd-matrix-1 at `fs` | At `fs = 2F` | Firmware | Tag | Source |
|---|---|---|---|---|---|
| Phase increment | `dt = f_Hz / fs` | `f_Hz / 2F` = 0.0030139573 (note 60) | `inc = f r 2^31` Q32, i.e. `f / 2` cycles = 0.003013957 (r = 1) | VERIFIED, equal to 1 float32 ulp; the firmware phase is Q32 fixed point, nd-matrix-1's is float, so they are not bit-identical | `synth/render.rs` l.356; `synth-super-lp24-clips.md` s7 row 2; section 5 |
| Envelope pass period | `STRIP_PASS_FRAMES * fs / F` | exactly `4.0` in float32 | one ADR step per pass = 4 stage samples | VERIFIED | `synth/strip_path.rs` l.225; `synth/strip_map.rs` l.49 (2.000 frames per pass, D237); section 5 |
| Filter coefficient | `R = tan(pi fc / fs)`, guard `0.49 fs` | `tan(pi fc / 2F)` | `R = min(tan(pi fc / 2F), 1.99)` | VERIFIED law; the guards differ (nd-matrix-1 `0.48 fs` = 41.7 kHz cutoff clamp, firmware `R` clip 1.99 = 30.6 kHz) | `synth/fw_filter.rs` l.98, 166-173; `synth/render.rs` l.547; `synth/fw_cutoff_env.rs` l.10, 42-44 |
| Gate smoother | `c = 1 - exp(-1 / (fs tau))`, tau 9.19 ms, per frame | `c` = 0.0012524 per sample; 4 steps compound to 0.0049999950 | `c = 0.005` once per pass | VERIFIED: same time constant, different step count, not bit-identical | `synth/perf.rs` l.16-22, 315; `gate-float-consumer.md` s1 row 3; section 5 |

### 3.2 `i_sy`: the fade, width and sync laws see twice the firmware increment

- The stage models take two increments: `dt` for the phase and `i_sy = freq_hz / F` for the
  laws (`synth/fw_stages/mod.rs` l.168-169; `synth/render.rs` l.426 for the WAVE bank). VERIFIED.
- In the stage models `i_sy` is the per-sample increment: the fades read `a = 2 i_sy`
  (`synth/fw_stages/laws.rs` l.54-58; `synth/fw_misc.rs` l.67, 75-78), and nd-matrix-1's own
  test of the verified-words path calls the stage with `freq_hz = dt * F`, i.e. `i_sy = dt`
  (`synth/fw_stages/words.rs` l.207). The bit-exact Python model computes
  `a = FLOAT(inc, -31)` from the Q32 per-sample increment `inc = FIX(f P[-32], 31)`
  (`tools/synth_stage_misc.py` l.21-22, 142-144); `FLOAT(inc, -31)` of a Q32 word is 2 x the
  increment in cycles, so `a = f r`. VERIFIED (code).
- In the render, `i_sy = f_Hz / F` at every `fs`. That equals the per-sample increment only at
  `fs = F`. At `fs = 2F` it is **2 x `dt`**, so the fade, the Shape Square width law, the SYNC
  ratios and the MISC 2 modulator limit see an increment twice the firmware's. VERIFIED (code).
- The saw helper follows the same rule: `SawModel::FirmwareSy` fades on `sy_inc = inc * fs / F`
  (`synth/hw_saw.rs` l.27-30, 94-96). The helper is called with `R12` = the per-sample increment
  (`synth-voice-control.md` s5), so in the firmware its fade input is `f / 2` cycles per 2F
  sample. The fade is unity up to `i = (A - B) / 2 = 0.1152` and silent from `0.2304` (section 5).
  At 2F that is a knee at **10.0 kHz** and silence at 20.0 kHz; nd-matrix-1 puts it at 5.0 kHz
  and 10.0 kHz. VERIFIED (arithmetic).
- nd-matrix-1's 5 kHz reading is older than the 2F finding: `docs/research/dsp-frame-rate.md`
  l.95 reads the constants with "increments `i` in cycles per frame", and the 2F result is
  `synth-super-lp24-clips.md` s7. The "round numbers" argument of `dsp-frame-rate.md` (5 and
  10 kHz appear only for F = 43 402) works just as well at 2F (10 and 20 kHz), so it does not
  pick between the two. Which knee the hardware plays: **ASSUMED 10 kHz** (follows from the
  VERIFIED pitch law; no hardware sweep of a high note is cited).

For a port at 2F: pass `i_sy = dt` (the increment per 2F sample), not `f / F`, to stay on the
firmware law. That is a deviation from nd-matrix-1's render, and it changes the sound above
about 5 kHz fundamental.

### 3.3 The gain de-zipper

`gain_pole_for(2F) = 0.979^(F / 2F) = 0.98944426`, exactly `sqrt(0.979)` in float32; two steps
give 0.9789999 (section 5). It keeps the 1.08 ms time constant (`synth/gain_dezip.rs` l.38-43,
test l.93-100) but steps at 2F, so its sample series is not the firmware's 0.979 per F frame.
VERIFIED. That the block belongs on the ANALOG path: ASSUMED (section 2.3).

### 3.4 The control tick

`period = round(fs / 24 000)` frames (`synth/gain_dezip.rs` l.64). At 2F: round(3.617) = 4, a
21 701 Hz tick; at F: round(1.808) = 2, the same 21 701 Hz; at 48 kHz exactly 24 000 Hz
(section 5). The ARM timer is 24 kHz VERIFIED, and that the ARM latches the target at each
interrupt is ASSUMED in nd-matrix-1 (`synth/gain_dezip.rs` l.26-32). So at 2F the tick is 10 %
slow; it is not firmware-locked at any rate. VERIFIED (code).

### 3.5 The cutoff word law uses F

`strip_map.rs` maps panel Hz to strip word 3 through `fc = F atan(R) / pi` (l.10, 62-79) and back
(l.81-86); the render quantises every cutoff through that round trip (`fw_coef_memo.rs` l.31-40;
`render.rs` l.562-577), then forms `R` from the resulting Hz at `fs`. nd-matrix-1 tags the Hz to
word mapping ASSUMED (`strip_map.rs` l.10, 65). Two effects at 2F, VERIFIED from the code:

- the filter `R` is still the 2F law of section 3.1, because it is recomputed from Hz;
- the cutoff still saturates where the word does under the F law: "cutoffs above `0.2517 F`
  (10.9 kHz) ... saturate" (`strip_map.rs` l.65-66). Under the VERIFIED 2F law
  (`fw_cutoff_env.rs` l.35-39) the same `R` ceiling is `0.2517 x 2F` = 21.8 kHz (ASSUMED that
  the ceiling is an `R` limit, as the comment states).

The two nd-matrix-1 modules disagree on the rate behind the cutoff word: `fw_cutoff_env.rs`
(D207, VERIFIED, opt-in) uses 2F; `strip_map.rs` (default, ASSUMED) uses F.

### 3.6 Can a 2F render of nd-matrix-1 serve as reference vectors?

Not as a firmware reference. At `fs = 2F` the render carries the divergences of 3.2 to 3.5,
plus everything research 01 lists as engine or ASSUMED (LFO, voice allocation, glide, P table,
panel mappings). Its vectors would hold the port to nd-matrix-1, `i_sy` included.

What already is a 2F reference: the per-stage goldens. They are made from the bit-exact Python
models in stage samples (for example `synth/tests_fw_stage_golden.rs` header: "made by
`python tools/synth_stage_golden.py 1`"), with inputs `dt` per sample and no rate in them, and
the Python models were checked word for word against the oracle (research 01 s2). Taken as
4-sample-per-pass sequences, they are vectors at 2F as they stand. ASSUMED: that none of these
tables encodes an `i_sy = f / F` convention; the `words.rs` test (l.207) passes `i_sy = dt`,
which supports it. For the envelope, `fw_adr_chain.rs` goldens are per pass (research 01 s2.4),
so they are rate-free too.

Not checked: whether `ns4` exposes a sample-rate option for a 2F render; building or running
nd-matrix-1 was out of scope.

## 4. Q3: two rates in a one-rate engine, and what a port at 2F does

How nd-matrix-1 does it, VERIFIED (code):

- **Envelopes.** Each voice keeps a float clock. `StripVoice::advance` adds 1 per engine frame,
  and while `clock >= period_frames` it subtracts the period and steps the amp and filter ADR
  records once (`synth/strip_path.rs` l.302-321). Between steps the level is held. At 48 kHz the
  period is 2.2118 frames, so steps fall on a beat pattern of 2 and 3 frames; at 2F the period is
  exactly 4.
- **Voice gain.** One de-zipper step per engine frame with the rescaled pole (`render.rs`
  l.195-198, 622-626; `gain_dezip.rs` l.41-51), target latched by the control tick (3.4).
- **Gate.** One per-frame step with `tau = 9.19 ms` (`perf.rs` l.315), `tau` derived from the
  firmware's per-pass `c = 0.005` (`perf.rs` l.16-22).
- **Oscillator and filter.** At the engine rate, with the `dt` / `i_sy` split (3.2).

What it means for a port that runs the section at 2F:

| Block | At 2F | Tag |
|---|---|---|
| ADR chains | step once every 4 samples: the firmware cadence. nd-matrix-1's clock steps on the 4th sample of each group (first step after 4 increments); where in the pass the firmware updates the level relative to the 4 stage samples is UNKNOWN | cadence VERIFIED, phase UNKNOWN |
| Gate smoother | one `g += 0.005 (G - g)` per 4 samples reproduces the VERIFIED law exactly; nd-matrix-1's per-sample form matches the time constant only | VERIFIED |
| Voice gain at F | nd-matrix-1 has no F-rate stage to copy. If the gain smoother is kept, stepping it every 2nd sample with 0.979 reproduces the SY1SY2 series; whether it belongs to the ANALOG path is ASSUMED (2.3) | ASSUMED |
| 2F to F | nd-matrix-1 has nothing to port (it never runs two rates in the synth); the firmware step is UNKNOWN (2.1). Any decimator chosen here is a DSP of this project and needs the explicit justification the project rule asks for | UNKNOWN |
| Stage laws | feed `i_sy = dt` per 2F sample (3.2) | VERIFIED (code), knee ASSUMED |

## 5. Arithmetic run here

`py -3.13 -I` with numpy float32, script in the session scratchpad (outside both repos). Inputs:
`F = 43 402.34375` (bits `0x47298A58`), `fs = 2 F`, the saw constants `A = 0x3EB0F34D`,
`B = 0x3DEBEF11` (`synth/hw_saw.rs` l.33-39).

| Quantity | Value |
|---|---|
| `2 fs / F` at 2F / at F | 4.0 exactly / 2.0 |
| `0.979^(F / 2F)` | 0.98944426 = `sqrt(0.979)` in float32; squared 0.9789999 |
| control tick period at F / 2F / 48 kHz | 2 / 4 / 2 frames: 21 701.17 / 21 701.17 / 24 000 Hz |
| note 60: `f / fs`, `f / F`, `f / F / 2` | 0.0030139573, 0.006027914, 0.003013957 |
| fade knee `(A - B) / 2`, end `(A + B) / 2` | 0.1152021, 0.2304042 cycles per sample: 5 000.0 / 10 000.1 Hz per F increment, 10 000.1 / 20 000.2 Hz per 2F increment |
| gate `c` per 2F sample, 4 steps compounded | 0.0012523532, 0.0049999950 |

## 6. Open

- The 2F to F step of the firmware (Q1): needs the ARM message that installs the synth layer's
  mix / output stage (`synth-e2e-oracle-vs-native.md` s6 item 5) or the slot-bus source data of
  OQ43 (`gate-float-consumer.md` follow-up 1), then a `--lane` capture of a synth note.
- Whether the SY1SY2 gain smoother acts on ANALOG voices (2.3).
- The saw / stage fade knee on the hardware, 5 or 10 kHz (3.2): one high-note hardware clip of a
  firmware saw would settle it.
- Where in the pass the ADR level changes relative to the 4 stage samples (4).
