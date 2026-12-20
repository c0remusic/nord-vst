# 03: A playable ANALOG voice, end to end

**What to build:** Switching the SYNTH section to ANALOG plays a note through the whole architecture:

- one VERIFIED firmware stage (for example SUB OSC 0 Square Saw), LP24, and the amp ADR on the firmware rate tables;
- one voice code, its rate a parameter, running in blocks of 4 stage samples at 2F;
- the 2F to F decimator, then the 0.979 gain smoother at F (ASSUMED on ANALOG);
- the rack at F, with latency aligned;
- the 46-voice pool in plain poly, all of it for the one SYNTH layer;
- the MODE selector (ANALOG / SAMPLES) on the panel.

SAMPLES keeps playing as today. A bench measures the worst case, 46 voices at 2F at 48 kHz, and that figure becomes the performance budget every later ticket is held to.

**Blocked by:** 02 The rack takes a layer already at F, with the layers' latencies aligned

**Status:** done (2026-11-29)

- [x] The stage, LP24 and the ADR step are word-identical to nd-matrix-1's goldens, each check seen failing on a known-bad input
- [x] MODE switches SYNTH between ANALOG and SAMPLES; SAMPLES sounds as before the change
- [x] 47 held notes play 46 voices, and the allocation is the one ticket 05 takes
- [x] The worst-case bench figure is recorded in docs/synth-spec.md as the budget
- [x] Latency measured by impulse response (the rack's F path, ticket 02; the section's 16.5 F frames); panel gate green; every suite green
- [x] Before the commit, /code-review and /simplify run on the diff, and when it spans several blocks (voice, filter, decimator, rack, panel) an architecture review too (the codebase-design skill: depth, seams, locality)

Plan: `.scratch/synth-analog/map.md` and its tickets 05, 06, 07, 08 and 09. Source rule: a direct port of nd-matrix-1's firmware routine, held to its goldens; an engine-only part only where ticket 05 takes it.

## Done

- **Stages** (007af08, by an agent): SUB OSC 0, LP24, amp ADR and gain
  de-zipper under `source/synth/`. Each is word-identical to nd-matrix-1's
  Rust output (`tests/synth_stages_test.cpp`, `tools/ndm1_synth_stages_dump.rs`),
  and each check is calibrated.
- **Voice and section** (this commit):
  - `AnalogVoice` (`analog_voice.h`) runs the strip on 4 stage samples, its
    rate a parameter.
  - `AnalogSection` (`analog_section.h`) holds the pool of 46, renders at 2F,
    brings the sum to F through `RateMatch::Down` at a ratio of 2, applies the
    gain at F and the sustain pedal, and gives `latencyF()` = 16.5.
  - Settings arrive in the firmware's units; the processor converts the knobs.
- **Plugin**:
  - MODE (SAMPLES / ANALOG) sits beside the display, where the hardware has
    it; the panel grows 6 mm.
  - The processor's `applyMode` switches the SYNTH layer's engine and its
    path through the rack (`feedAtF`), and stops the engine left.
  - MIDI notes, sustain and all-notes-off reach the section.
  - The rack asks for each layer through the render callback.
  - Below 44 kHz ANALOG is silent.
- **Checks**:
  - `analog_section_test`:
    - one note is the stages around the decimator, word for word (4000 of
      4000 frames); calibration: the level one call late moves every frame;
    - 47 notes keep 46 voices;
    - a released note falls idle, or waits for the pedal;
    - bench at 19 % of one core.
  - `panel_audio_test`:
    - MODE ANALOG sounds (peak 0.081);
    - FREQ moves it by 0.108;
    - calibration: MODEL, a SAMPLES control, moves it by 0;
    - the sound differs from SAMPLES.
  - Panel gate: layout_check PASS (its SYNTH hole, as before), painter_check
    flat and --table PASS, emit_layout --check matches. Suites 19/19 and
    16/16.
- **Reviews**:
  - `/code-review`:
    - ANALOG at the wrong rate below 44 kHz: fixed, it is now silent there;
    - the ASSUMED maps unlisted: now listed in docs/synth-spec.md.
  - The stages agent's review found the rack's assert firing at 192 kHz: fixed
    (rack.h, ticket 02 corrected).
  - `/simplify`: the voice's dt and OSC CTRL are shared with the test, the
    dead parameter is gone, and the level is read once per render.
  - Architecture review:
    - the voice is extracted with its rate as a parameter;
    - Settings are in firmware units;
    - sustain reaches ANALOG.
- **Deferred**, with reasons:
  - Per-voice filter coefficients: ticket 04, when the filter envelope and
    KBD TRK make them differ; today they would cost without changing a word.
  - One SYNTH-section module owning both engines: ticket 11, which rewrites
    the player's allocation.
  - A mono decimator and an active-voice list: the bench is under budget.
- **ASSUMED in this slice**: listed in `docs/synth-spec.md` (OSC CTRL at
  0.5, linear cutoff index, velocity as key byte, one level per call, idle
  threshold).
