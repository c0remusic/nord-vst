# 03 What ANALOG and SAMPLES share in nd-matrix-1's voice: findings

Ticket: [03-chemin-commun-samples](../issues/03-chemin-commun-samples.md).
Sources read 2026-11-29. Paths below are relative to
`C:\tools\src\nd-matrix-1-fx\crates\nord-core\src\` (Rust), to
`C:\tools\src\nd-matrix-1-fx\docs\research\` (notes), and to
`C:\dev\misc\nord-vst\source\` (nord-vst).

## Short answer

In nd-matrix-1, SAMPLES is **one oscillator branch inside the same voice** as
ANALOG, not a separate path. `SynthLayer::render_frame` runs one loop over the
16 `SynthVoice`s. The only mode switch is a `match self.osc_mode`, and it
chooses only the raw oscillator sample. Everything before that match
(LFO, arpeggiator, envelopes, glide, voice allocation) and everything after it
(filter, velocity, amp envelope, gain de-zipper, pan, arp gate) is shared code.
The SAMPLES branch replaces the oscillator. Inside that branch it adds its own
zone lookup, resampler, loop and timbre filter.

The firmware notes describe the same split on the hardware. The sample voice
plays on SY1SY2 (resampler plus a 1 ms gain smoother, and no filter or
envelope). The VA oscillators and the filter run in the Core2 strip engine.
The notes give a sample synth voice as `resampler -> (strip filter) -> gain`
(`synth-voice-control.md:127`, `:139`; `sy-dsp-map.md:17`). In that formula the
strip filter is written in parentheses. A SAMPLES layer has never played in
the harness, so this is not proven (see Unknowns).

## Call path in nd-matrix-1

Note-on:

1. `synth/voice_alloc.rs:7` `note_on` -> `:11` `note_on_with_gain` (held keys,
   `:18` the arpeggiator takes the note, `:22` mono note priority) -> `:36`
   `trigger_voice`. All modes go through this path.
2. `voice_alloc.rs:37-40` computes velocity and `freq` (octave, `pitch_cents`).
   `:42-80` handles mono, legato and glide. `:83-98` picks the voice (retrigger,
   free voice, or steal the lowest `amp_env`).
3. `voice_alloc.rs:100-122` runs only when a sample is loaded:
   `SynthSampleSound::zone_for_note` (`synth_sample.rs:146`, by key only, with a
   nearest-root fallback). The step comes from either `sinc::step_join::output_step`
   (`sample_pitch_fw`) or `2^((note-root)/12) * sr_zone/sr_engine`. Then `* 2^oct`.
4. `voice_alloc.rs:124-161` resets one `SynthVoice` (`synth/voice.rs:7`). The
   voice holds both the VA state and the sample state
   (`sample_zone_idx/pos/step/lp_state`, `voice.rs:51-55`).

Per frame (`synth/render.rs:9` `render_frame`):

| Lines | Stage | Shared? |
|---|---|---|
| 11-18 | strip parameters, `control_tick` (`gain_dezip.rs:57`) | shared |
| 20 | `update_hold` (KB Hold, `perf.rs:359`) | shared |
| 22-42 | LFO (`lfo_hz`, `perf.rs:210`) | shared |
| 45 | `tick_arpeggiator` | shared |
| 51-76 | LFO to cutoff, LFO to pitch, bend + master tune -> `pitch_mod` | shared |
| 78-200 | VA/wavetable/FM preparation (wavetable position, FM ratios, unison, p_block, shape stage, saw model) | ANALOG/WT/FM only |
| 208-233 | amp envelope (firmware strip `v.strip.advance` or legacy ADSR), voice end | shared |
| 236-246 | glide on `freq_hz`, `age_sec` | computed for all modes, but the SAMPLES pitch does not read it |
| 248-302 | osc envelope -> `env_pitch` / `osc_ctrl_mod` | computed for all modes, read only by VA/WT/FM |
| 304-322 | vibrato -> `vib_pitch` | same: SAMPLES does not read it |
| 324-353 | filter envelope | shared |
| 355-357 | `eff_freq = freq * pitch_mod * env_pitch * vib_pitch` | VA/WT/FM only |
| **359-516** | **`match self.osc_mode`**: Analog 360-422, Wavetable 423-452, Fm 453-466, **Sample 467-515** | mode-only |
| 518-522 | `table_gain`, phase advance | shared (no effect for SAMPLES when no table is set) |
| 524-547 | KB track and filter env -> `voice_cutoff` | shared |
| 549-608 | filter (firmware `fw_filter` or ZDF), left; 629-645 right | shared |
| 609-627 | velocity (`key_velocity_gain` / `fw_velocity::amp_gain`), de-zipped voice gain, `amp_env * 0.25 * type_gain` | shared |
| 646-652 | pattern pan, mix | shared |
| 655-662 | arp Gate mode (level, pan) | shared |

SAMPLES branch, `render.rs:467-515`:
`render_sample_zone_stereo` (`synth/sample_osc.rs:61`) takes
`step = v.sample_step * pitch_mod` (`render.rs:474`). It uses a 12-tap sinc
(`interp_pcm`, `sample_osc.rs:128`), with the kernel chosen by key when
`sample_kernel_by_key` is on (`render.rs:476-477`). The loop wraps with an
optional linear crossfade (`sample_with_loop`, `sample_osc.rs:39`). The voice
ends at the end of the sample when there is no loop (`:116-118`). Then
`apply_sample_timbre` runs per channel (`sample_osc.rs:158`). With no sample
loaded, the branch falls back to `render_va` (`render.rs:495-513`).

## Shared stages and mode-only stages

Shared by every mode (one implementation):

- voice allocation, polyphony (16), mono, legato, note priority, KB Hold
  (`voice_alloc.rs`, `perf.rs`)
- arpeggiator and the arp Gate output (`render.rs:45`, `:655`)
- LFO: rate, shape, destinations Pitch and Filter (`render.rs:22-76`)
- pitch stick and master tune (`render.rs:70-76`)
- amp envelope: legacy ADSR, or the firmware ADR strip chain when
  `SynthChain::FirmwareStrip` is set (`render.rs:208-233`, `strip_path.rs:233`)
- filter envelope, filter (type, cutoff, resonance, drive, KB track), firmware
  filter family (`render.rs:324-353`, `:524-608`)
- velocity to amp and to the filter envelope (`render.rs:325-330`, `:609-621`)
- voice gain de-zipper (`gain_dezip.rs`, `render.rs:195-200`, `:622-626`)
- layer octave (in `freq` for VA, in `sample_step` for SAMPLES, `voice_alloc.rs:116`)

ANALOG only (not read in SAMPLES mode):

- waveform, Osc Ctrl, pulse width, supersaw detune, shape stage, p_block and
  table gain, firmware stages (`render.rs:134-194`, `render_va.rs:12`)
- unison (`render.rs:118-132`, `:367-399`); the SAMPLES branch has no unison
- LFO to Osc Ctrl (`render_va.rs:68`)
- osc envelope to pitch or to Osc Ctrl (`render.rs:248-303`)
- vibrato (`render.rs:304-322`) and glide (`:236-245`). Both act on `freq_hz`
  and `eff_freq`, and the SAMPLES branch does not read either one
- fine `pitch_cents` (`voice_alloc.rs:40`). It is folded into `freq` but not
  into `sample_step`

SAMPLES only:

- sample sound and zone map (`synth_sample.rs:31`, `zone_for_note` `:146`)
- pitch step from root key and sample rate, firmware step law opt-in
  (`voice_alloc.rs:103-113`)
- sinc resampler with the key-ruled kernel (`sample_osc.rs:61`,
  `synth-sample-kernel-rule.md:15`)
- loop and loop crossfade (`sample_osc.rs:39`). `.nsmp4` loading sets
  `loop_crossfade: 0` (`synth_sample.rs:118`)
- stereo sample source: the right channel runs through the shared filter's
  right state (`render.rs:629-645`)
- `SampleTimbre` Off/Soft/Bright one-pole filter (`sample_osc.rs:158`, BRIGHT
  dial per `docs/specs/synth-engine.md:284`)

## nord-vst's SAMPLES player against the shared voice

nord-vst today: `NordVstProcessor::renderSections`
(`plugin/PluginProcessor.cpp:183-198`) calls `player_.render` into rack layer 1
(SYNTH). Note-ons are gated by SYNTH's zone (`:363-367`, `noteIsOurs` `:227`).
`applyPanel` (`:236-263`) writes MASTER gain and ATTACK/DECAY/RELEASE.
`player_` is an `nsmp::Player` (`plugin/PluginProcessor.h:174`). The same class
also runs PIANO (`:204`).

`nsmp::Player` (`nsmp/player.hpp`), stage by stage:

| nord-vst stage | Where | In a shared voice |
|---|---|---|
| zone choice by note **and velocity** | `player.hpp:125` `zoneFor(note, velocity)` | **kept, SAMPLES-only**. The nd-matrix-1 zone choice is by key only (`synth_sample.rs:146`) |
| key-off strokes, released at pedal up | `:133-165`, `:197-201` | kept, SAMPLES-only (nd-matrix-1 has none) |
| pitch from Nord's per-note ratio map, then root key, then stroke rate | `:237-251` | kept, SAMPLES-only (nd-matrix-1 uses `2^(n/12)` or the firmware step law) |
| octave | `:80`, `:249` | **replaced** by the layer octave (`voice_alloc.rs:116`) |
| voice allocation, 64 voices, steal oldest/releasing | `:38`, `:253-264` | **replaced** by the shared allocator (16 voices, steals the lowest amp_env, mono/legato, arp) |
| sustain pedal | `:150-165` | replaced by the shared hold path (`update_hold`), and the key-off stroke hook has to move with it |
| 4-point Hermite interpolation | `:269-284` | SAMPLES-only either way. nd-matrix-1 uses a 12-tap sinc |
| loop with crossfade (a quarter of the loop, capped at 1024) | `:224-233`, `:331-341` | SAMPLES-only either way |
| **amp envelope** A/D/R, decay to 0 or held | `:77-83`, `:293-324`, `:360-370` | **replaced** by the shared amp envelope (`render.rs:208-233`) |
| **velocity gain** `(v/127)^2` | `:216-219` | **replaced** by the shared velocity law (`render.rs:609-621`) |
| **master gain ramp over the block** | `:106`, `:174-186` | **replaced** by the shared de-zipped voice gain plus layer gain. The MASTER ramp may stay as a section output stage |
| headroom `0.25` and `/kFullScale` | `:343-344`, `:374` | the `0.25` matches the shared `* 0.25` (`render.rs:627`). `kFullScale` stays as source scaling |
| (none) filter, filter envelope, LFO, glide, arp | | **added** by the shared voice |

So the shared voice would replace the player's envelope, velocity gain, voice
allocation, octave, sustain and gain stages. The player would keep its stroke
source: velocity-layered zones, key-off strokes, the per-note pitch ratio,
interpolation and the loop. That part becomes the SAMPLES oscillator branch.
`nsmp::Player` cannot just be swapped out, because PIANO uses the same class
(`PluginProcessor.h:204`).

## Unknowns

- **The hardware path of a SAMPLES voice through the strip filter.** It is
  written as `(strip filter)` (`synth-voice-control.md:127`). No SAMPLES layer
  has played in the ARM harness, and the voice start was not captured
  (`synth-sample-kernel-rule.md:95`, superseded only for the kernel store by
  its section 12). Whether the Core2 filter and the ARM-side envelope apply to
  SAMPLES on the Stage 4 is inferred from the layout of the shared voice, not
  observed.
- **Where the envelopes run.** The note says "Not found on any DSP". It may be
  ARM-side at 1 kHz, but that is unproven (`synth-voice-control.md:17`). The
  firmware ADR chain (`fw_adr_chain.rs`) is a strip model. Whether the
  hardware drives it the same way for SAMPLES is not known.
- **The pitch modulators in SAMPLES.** In nd-matrix-1, SAMPLES ignores glide,
  vibrato, osc envelope pitch and `pitch_cents` (`render.rs:474`, which reads
  only `pitch_mod`). A legato retrigger keeps the old `sample_step`
  (`voice_alloc.rs:70-79` returns before `:100`), so a legato note in SAMPLES
  mode keeps the previous note's pitch. These look like gaps in the engine, not
  firmware behaviour. Nothing in the notes says the Stage 4 drops vibrato or
  glide on SAMPLES.
- **The provenance of `SampleTimbre`.** It is a one-pole filter with fixed
  coefficients 0.25, 0.18 and 0.55 (`sample_osc.rs:165-171`). No firmware
  routine is cited for it, so it falls under the engine-only rule (ticket 05).
- **What the second read position of the SY resampler does** (crossfade or loop
  splice). It is still open (`sy-dsp-map.md:111`, `:121`), and it bears on
  whether the loop crossfade is firmware or engine.
- **`.nsmp4` velocity layers and key-off strokes.** nd-matrix-1's
  `SynthSampleSound` carries neither. Where they enter the shared voice is a
  nord-vst design question, with no source in nd-matrix-1.
- Not read here: how `cbin/synth_preset.rs` stores per-mode fields in a program
  (`is_osc_mode` bool, `:351`, `:555`). That belongs to the program-import
  question on the map.
