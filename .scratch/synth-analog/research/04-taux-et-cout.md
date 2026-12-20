# Research 04: at what rate the voice runs, and what it costs

Ticket: [04 At what rate the voice runs, and what it costs](../issues/04-taux-et-cout.md).
Checked 2026-11-29. Sources: nd-matrix-1 at `C:\tools\src\nd-matrix-1-fx`, rev
`88cceab` (tree clean, read only, nothing written there); nord-vst
`source/fx/rate_match.h`, `source/fx/rack.h`; the Stage 4 manual. Paths under
nd-matrix-1 are given from `crates/nord-core/src/` unless they start with `docs/`.

Tags as nd-matrix-1 uses them: VERIFIED, EMPIRICAL, ASSUMED. "Measured here"
means run in this session from a copy outside nd-matrix-1 (section 5).

## 1. Short answer

| Question | Answer | Source |
|---|---|---|
| Firmware frame rate `F` | 43 402.34375 Hz = 44 444 000 / 1024, VERIFIED | `docs/research/dsp-frame-rate.md` s1; `synth/gain_dezip.rs` `SY_FRAME_RATE_HZ` |
| Firmware rate of the ANALOG oscillator and filter stages | **2F = 86 804.69 Hz**: each stage call handles 4 samples, 16 calls per pass, one pass = 2 SY frames. 2F is VERIFIED through the cutoff law; "a pass is 2 frames on the ear" stays ASSUMED | `synth/fw_cutoff_env.rs` `FW_STAGE_RATE_HZ`; `docs/research/synth-filter-links.md` s3; `synth/strip_map.rs` `STRIP_PASS_FRAMES = 2` |
| Firmware rate of envelopes and the gate smoother | once per pass, F / 2 = 21 701 Hz | `synth/strip_map.rs` (pass rate `F / STRIP_PASS_FRAMES`); `synth/perf.rs` `GATE_FIRMWARE_TAU_S` |
| Where the ANALOG voice runs on the hardware | the Core 2 stage engine of ORG core 2 and PNO core 2, not SY1SY2 (SY1SY2 holds the SAMPLES voices and their resampler) | `docs/research/synth-voice-control.md` s1; `docs/ARCHITECTURE.md` s4.2 |
| Rate nd-matrix-1 runs its synth voices at | **the host rate**, one `render_frame` per host frame, no oversampling, no resampling. Firmware per-frame constants are rescaled to the host rate (`gain_pole_for(fs) = 0.979^(F / fs)`), and the firmware stages take two increments: `dt = f / fs` for the phase, `i_sy = f / F` for the fades | `engine/mod.rs` `Stage4Engine::new` (`SynthLayer::new(fs)`); `synth/render.rs` `render_frame`; `synth/gain_dezip.rs` `gain_pole_for`; `synth/fw_stages/mod.rs` `FwStageState::sample` |
| How nd-matrix-1 brings the synth to the host rate | it does not need to: the synth is already at the host rate. `RateMatch` (`fx/fw_rate_match.rs`) is used only by the FX chains (default on since D176/D180). `sinc/` is the SAMPLES interpolator (12 taps x 256 phases, Kaiser 8.5, SY1SY2 kernels), not a rate converter for the ANALOG voice | `render_opts_fx_rate.rs`; `fx/fw_rate_match.rs` header; `sinc.rs` header; `synth/sample_osc.rs` |
| Block size | nd-matrix-1 synth: one frame per call (`render_frame`). Firmware: 4 samples per stage call at 2F. nord-vst rack: blocks of 4 frames at F | `synth/render.rs`; `synth/fw_filter_law.rs` header; `source/fx/rack.h` `kBlock = 4` |
| nd-matrix-1 voices per layer | 16 (`MAX_SYNTH_VOICES`), 3 layers, so 48 in all. No tag on the constant; the PRD's design target is "46-voice polyphony" over the three layers, no firmware source given | `synth/mod.rs` l.232-233; `docs/PRD.md` l.14, l.57 |
| Cost of one nd-matrix-1 voice at 48 kHz | **about 0.5 % of one core** (median, range 0.1 to 1.4 %), default ANALOG Saw, firmware strip chain, measured here (section 5.1) | measured here |
| Cost of one nord-vst `RateMatch` stereo round trip | **0.40 % of one core at 48 kHz** (0.37 % at 44.1, 0.74 % at 96), measured here (section 5.2) | measured here |
| Stage 4 ANALOG polyphony, from the manual | **The manual gives no voice count.** It says only that Unison and the MULTI / SUPER waveforms cost no polyphony | Nord Stage 4 User Manual v1.6X Edition N, pp. 27, 34, 35 (section 4) |

## 2. Firmware rates

- `F = 43 402.34375 Hz`, VERIFIED by the ARM literal `0x47298A58` and five
  independent readouts (FX delay words, SY fade constants, Pipe bank, B3 note 60,
  Vox rate word). SY runs at the same rate (VERIFIED, SY saw fade words
  `5000 / 43 402.0` and `15000 / 43 402.0`). Source:
  `docs/research/dsp-frame-rate.md` s1.
- The ARM control tick is 24 000 Hz, `F / 24 000 = 1.81` frames a tick
  (VERIFIED code and arp law, crystal ASSUMED). Same source, and
  `synth/gain_dezip.rs` `CONTROL_TICK_HZ`.
- ANALOG stages (ORG Core 2): "each call handles 4 samples and the oscillator
  advances `note / (2 F)` per sample, so the stage rate is `2 F = 86,804.69 Hz`";
  every stage entry (LP12, LP24, Ladder24, type 3, BP, HP) runs 16 calls per pass,
  VERIFIED by trace. Source: `docs/research/synth-filter-links.md` s3. `2F` is
  VERIFIED through `fc0 = 2F atan(R) / pi = 13.75 * 2^(knob / 12)`
  (`synth/fw_cutoff_env.rs` `FW_STAGE_RATE_HZ`). What stays ASSUMED: that a pass
  is two frames on the ear (`synth-filter-links.md` s3; `synth/perf.rs` cites
  D121 for the same assumption). The pass = 2 frames reading is VERIFIED for the
  attack ramp by an ARM run (`synth/strip_map.rs` header, `synth-knob-laws.md` s3).
- The SY1SY2 gain smoother runs once per output frame at F, pole 0.979
  (VERIFIED, oracle series). Source: `synth/gain_dezip.rs` `SY_GAIN_POLE`.
- SY1SY2 holds 56 SAMPLES voices (28 SIMD pairs), one ISR per output frame.
  Source: `docs/research/sy-smp-audio.md` (ISR description), `sy-pitch-entry-writer.md`
  (pool of 56 slot objects). That is the SAMPLES engine, not ANALOG.
- What the ORG Core 2 pass costs per slot, as SHARC instructions per pass of 16
  calls: 5 737 (LP12) to 7 113 (Ladder24) steps. Source:
  `docs/research/synth-filter-links.md` s3 table. Whether the 16 slots per pass
  are 16 voices is not stated there; it is not a polyphony figure.

So "running each voice at F" is not the firmware's own arrangement either: the
oscillator and filter run at 2F, the envelopes at F / 2, the voice gain at F.

## 3. nd-matrix-1's arrangement

- `Stage4Engine::new(sample_rate)` builds the three `SynthLayer`s at the host
  rate `fs` (`engine/mod.rs` l.236-248). `SynthLayer::render_frame` renders one
  stereo frame over all 16 voices with `inv_fs = 1 / sample_rate`
  (`synth/render.rs` l.8-10).
- Firmware constants are carried to the host rate rather than run at their own:
  `gain_pole_for(fs) = SY_GAIN_POLE.powf(SY_FRAME_RATE_HZ / fs)`
  (`synth/gain_dezip.rs`); the stage models read `i_sy = freq_hz / SY_FRAME_RATE_HZ`
  for their fades while the phase advances by the host `dt`
  (`synth/fw_stages/mod.rs` `FwStageState::sample`, `synth/render.rs` l.426).
- No `rate_match`, resampler or oversampler appears in `synth/` (grep of
  `synth/` and `sinc/` for `rate_match|resampl|oversampl`: only the SAMPLES
  kernel comment in `sample_osc.rs`).
- `RateMatch` in nd-matrix-1 is the FX one (`fx/fw_rate_match.rs`): Blackman
  sinc, 16 zero crossings a side, 256 phases, ring of 128 frames (host rates 44 to
  about 169 kHz), latency about 0.8 ms at 48 kHz, kernel shape ASSUMED. Applied
  to the seven FX chains only (`render_opts_fx_rate.rs` `apply_fx_rate_match`).
- `synth/perf.rs` and `synth/tests_perf.rs` are the *performance features*
  (Gate, Pattern, KB Hold, KB Sync, Master Clock sync), not CPU measurements.
  The CPU benches are `bench.rs` (`ns4 bench`), `bench_gui*.rs`
  (`ns4 bench --gui`) and `bench_fw_mod2.rs` / `bench_organ_fw.rs` (FX and
  organ scenarios).

## 4. Stage 4 ANALOG polyphony in the manual

Source: **Nord Stage 4 User Manual v1.6X Edition N**,
`content/manuals/Nord Stage 4 User Manual v1.6X Edition N.pdf` (PDF page =
printed page, checked with `pdftotext -f N -l N`).

- p. 27, *About the Synth Section*: Unison and the Multi or Super analog
  waveforms use many oscillators "without any loss of polyphony".
- p. 34, *Voice*: with neither Mono nor Legato lit, the section is "in its
  default polyphonic mode".
- p. 35, *Unison*: "Using Unison does not reduce the polyphony".

A search of the whole manual text for `polyphon`, `voices`, `notes` and
`specification` finds no voice count for the Synth section, ANALOG or otherwise
(the only "full polyphony" is the Organ, p. 19). **The ANALOG polyphony is not
in the manual.** Not checked: Nord's product specification page, which the brief
did not name as a source.

What can stand in until a source is found, each with its own status:

| Figure | What it is | Source |
|---|---|---|
| 16 per layer, 48 in all | nd-matrix-1's allocation, untagged | `synth/mod.rs` `MAX_SYNTH_VOICES` |
| 46 over three layers | nd-matrix-1's PRD target, no firmware source | `docs/PRD.md` l.14, l.57 |
| 16 calls per pass | stage slots per ORG Core 2 pass, not shown to be voices | `docs/research/synth-filter-links.md` s3 |

## 5. Measurements

Both ran on this development machine (Windows 11, x86-64) with other jobs
running; times vary between runs, so ranges are given.

### 5.1 nd-matrix-1 voice, `ns4 bench --gui`

Binary: `target/release/ns4.exe` of nd-matrix-1, built 2026-11-29 09:07, after
HEAD `88cceab` (2026-11-26) on a clean tree; copied to the session scratchpad and
run there. Command, three repeats of each key count:

```
ns4 bench --gui --layers 7 --keys {1,16} --blocks 1000 --breakdown
```

The breakdown row "Synth X only, FX off" plays one synth layer, the other
layers off, FX racks reset (`bench_gui_breakdown.rs`). The GUI start-up options
(`FirmwareOptions::default()`, `render_opts.rs` l.467) put the synth on
`SynthChain::FirmwareStrip`; `SynthLayer::new` sets ANALOG Saw
(`synth/mod.rs` l.548-553). 128-frame blocks at 48 kHz, deadline 2.667 ms. The
same pair was also run with `--synth-chain strip`, which is the default, so the
six runs are six samples of one configuration.

Mean ms per block, keys 16 minus keys 1, for Synth A / B / C (18 samples):
0.044 to 0.564 ms, median **0.207 ms for 15 voices**. Per voice:
0.207 / 15 = 0.0138 ms per 2.667 ms of audio = **0.52 % of one core**
(range 0.11 % to 1.41 %). The floor shared by every row (FX chains reset but
still running, master) is 0.8 to 0.9 ms a block and cancels in the difference.

Cross-check, from nd-matrix-1's own record of 2026-11-14 on the same kind of
machine (`docs/HOST_COMPATIBILITY.md` s7.1): "Synth 0.39 to 0.43 ms" for one
layer with 88 keys held and FX off, idle floor of the other layers included, and
"the synth voice recursion and supersaw (about 0.15 ms per layer)" from a
sampling profile. 0.15 ms for 16 voices is 0.35 % of a core per voice, the same
order as the measurement above. (`ns4 bench --breakdown` today gives 1.17 to
1.26 ms for the same row, with a floor of about 1.1 ms; the floor has grown since
the FX rate match became the default, so that row no longer isolates the synth.)

Not measured: a voice with Unison 3, SUPER or MULTI (`synth/fw_stages`), the
ladder filter, or at 2F. Not measured either: nd-matrix-1 at F; one voice at F
would do `F / 48 000 = 0.904` times the frames of 48 kHz, before any resampling.

### 5.2 nord-vst `RateMatch`, round trip

`source/fx/rate_match.h` included unchanged in a scratch program (scratchpad,
not in the repo), MSVC `/O2`, one `RateMatch` on a stereo stream with an empty
stage, 20 s of audio per rate, three repeats:

| Host rate | `hd` | Latency (host frames) | Stage calls / s | CPU, one core |
|---|---|---|---|---|
| 44 100 | 18 | 34 | 43 401.5 | 0.366 to 0.367 % |
| 48 000 | 19 | 36 | 43 401.5 | 0.398 to 0.406 % |
| 96 000 | 37 | 72 | 43 401.6 | 0.731 to 0.740 % |

By tap count at 48 kHz: the down kernel is `2 hd = 38` taps per F frame, the up
kernel `2 x 16 = 32` taps per host frame (`rate_match.h` `Tables`), about 3.3 M
and 3.1 M stereo multiply-adds a second. A source with no input (a voice) would
need the up half only, about half the round trip by that count; `RateMatch` has
no up-only entry today.

### 5.3 What the two give the later decision

Arithmetic on the numbers above, at 48 kHz:

| Arrangement | Resampling cost | Voice cost |
|---|---|---|
| One `RateMatch` round trip per voice, 16 voices a layer | 16 x 0.40 = 6.4 % a layer | 16 x ~0.47 % (0.52 x 0.904) at F |
| One `RateMatch` per section (voices summed at F) | 0.40 % | same |
| nd-matrix-1 today (host rate, no resampling) | 0 | 16 x 0.52 % = 8.3 % a layer |

A per-voice round trip roughly doubles the cost of a voice; one per section
adds less than one voice. Neither row includes the firmware's 2F stage rate,
which would double the oscillator and filter work again.

## 6. nord-vst's rack, as it stands

- `Rack` owns two layers (PIANO, SYNTH). Where `RateMatch::supports(fs)`
  (44 kHz up to about 700 kHz, ring of 512), each layer is resampled to F, its
  chain runs there in blocks of 4 frames, and is resampled back
  (`source/fx/rack.h` header and `process`; `rate_match.h` header).
- Latency: `RateMatch::latencyFrames(fs) + lround(4 x fs / F)`, so 36 + 4 = 40
  host frames at 48 kHz (`rack.h` `latencyFrames`, values of section 5.2).
- The rack's seam takes host-rate audio (`layer(i)` buffers). A voice rendered at
  F and handed to that seam would be resampled F to host by the section, then host
  to F again by the rack's own `RateMatch` for the SYNTH layer.

## 7. Open

- The ANALOG polyphony: not in the manual; nd-matrix-1 has an allocation (16 a
  layer) and a target (46), neither sourced to the hardware.
- Whether a pass is two frames on the ear (2F stage rate): ASSUMED in
  nd-matrix-1, one hardware corner sweep would settle it
  (`synth-filter-links.md` s3).
- Cost of the heavy cases (Unison 3, SUPER, ladder) and of a voice at 2F: not
  measured.
