# 04: Filters

**What to build:** Every filter type of the ANALOG panel plays on the firmware laws: LP12, Ladder24, BP, HP and LP+HP (the opt-in stage 3), with the filter envelope, cutoff, resonance and KBD TRK. The semitone cutoff law is the firmware's opt-in one, not the engine default.

**Blocked by:** 03 A playable ANALOG voice, end to end

**Status:** done (2026-11-30)

- [x] Each filter type and the LP+HP stage 3 match their goldens
- [x] Every stage ported here is word-identical to nd-matrix-1's per-stage goldens or Python bit-exact models, and the check is seen failing on a known-bad input first
- [x] `panel_audio_test`: a note sounds, and each new control moves the sound; the check fails with the new unit skipped
- [x] Latency measured by impulse response, unchanged or re-aligned across the layers
- [x] Panel gate green (layout_check, painter_check flat and --table, emit_layout --check) and every suite green
- [x] The worst-case bench (31 % at first; 9 % after the performance passes, under the 19 % budget) (the 46-voice pool at 2F, 48 kHz) stays under the budget fixed by ticket 03, or the overrun goes to the user
- [x] Before the commit, /code-review and /simplify run on the diff, and when it spans several blocks (voice, filter, decimator, rack, panel) an architecture review too (the codebase-design skill: depth, seams, locality)

Plan: `.scratch/synth-analog/map.md` and its tickets 05, 06, 07, 08 and 09. Source rule: a direct port of nd-matrix-1's firmware routine, held to its goldens; an engine-only part only where ticket 05 takes it.

## Done

- **Stages** (c63feb6, by an agent): the six filter types (LP12, LP24, LP M
  ladder, LP+HP stage 3, BP, HP), the filter envelope and the cutoff, KBD TRK,
  ENV AMT, velocity and resonance laws, word-identical to nd-matrix-1
  (`tests/synth_filters_test.cpp`, 63 checks, each calibrated).
- **Voice and section** (this commit):
  - each voice sums its own cutoff index every call, in the firmware's form:
    FREQ's knob law, KBD TRK for its note, ENV AMT times its filter envelope's
    level of the call (times the velocity factor when VEL is on), then builds
    that call's coefficients;
  - the section turns its Settings (firmware units) into the filter knobs the
    voices share.
- **Plugin**:
  - FILTER lists the six types; FILTER ENV has ATTACK, DECAY and RELEASE knobs
    of its own; KBD TRK (OFF, 1/3, 2/3, 1) and VEL (OFF, ON) are stepped lists,
    the user's choice of separate knobs. They take a row under FILTER: the panel
    grows from 651 to 669 mm.
  - The processor reads every knob as its 0..127 byte and every list as its
    index.
- **Checks**:
  - `analog_section_test`: one note through the section is the stages by hand,
    word for word, for each of the six types; calibrations: the level one call
    late, the envelope one call late, KBD TRK left out and VEL left out each
    move every frame. Latency unchanged at 16.5 F frames.
  - `panel_audio_test`: FREQ, RES, type, ENV AMT, KBD TRK, VEL and the filter
    envelope's three knobs each move the ANALOG sound; DECAY read 0 until the
    render reached it, which is the check seen failing; MODEL still moves it by 0.
  - Panel gate: layout_check PASS in both modes (the SYNTH hole down from
    22.5 % to 18.9 %), painter_check flat and --table PASS, emit_layout --check
    matches. Suites 20/20 and 17/17.
- **Bench**: worst case 31 % of one core (LP M), against the 19 % budget of
  ticket 03; per type in `docs/synth-spec.md`. Every word-identical saving left
  (a per-voice memo of the coefficients while the index holds) does not move the
  worst case; what does (coefficients every 2nd or 4th call, tables for
  exp2 / tan) changes the firmware's cadence or words, so it goes to the user.
- **Reviews**:
  - `/code-review`: defaults, FREQ's semitone steps, ENV AMT unipolar and the
    saved-state remap recorded as ASSUMED in `docs/synth-spec.md`; the filter
    envelope's RELEASE now tested. Skipped: the host shows ATTACK / DECAY /
    RELEASE twice and KBD TRK as `1 3` (the generated names come from the
    silkscreen).
  - `/simplify`: one table of types and names in the test, the calibration out
    of the type loop. Skipped: the processor's pointer list (one struct would
    touch the whole parameter plumbing), the coefficient memo (see Bench).
  - Architecture review: the type clamped in the section, not the processor;
    each parameter pointer asserted once. Kept: Settings and FilterSettings
    mirror each other so the knob laws stay out of the processor.

## Performance pass (2026-11-30)

The user asked for everything to be optimised. The worst case went from 31 % to
13 % of one core, every word unchanged (`docs/synth-spec.md`):
- the voices run four to an SSE register, with the oscillator and the filters
  written once as templates on the sample type;
- the oscillator's floor is inline, and the ladder's shaper runs in the
  register;
- the resonance-only prologue words are read once per block;
- a voice keeps its coefficients while its index holds (8 to 10 % with ENV AMT
  at 0).

Each lane is held to the float stages: `testLanes` (shaper over 486 016
inputs, six types on four lanes) and `analog_section_test` (six voices on two
groups, the kept coefficients, a reused lane). Reviews: /code-review, /simplify
and an architecture review ran. The voice group now owns its gate, activity and
idle threshold. Deferred, with reasons:
- coefficient words templated on T (removes FilterCoefs4) and an AVX 8-lane
  F8: the budget is met;
- rendering on worker threads with a block of latency, gearmulator's design:
  it moves the cost off the audio thread, not down, and is the user's call.

## Second pass: AVX2 and the envelopes (2026-11-30)

The user asked for AVX2 and the envelopes on the lanes. The worst case went from
13 % to 9 %, every word unchanged:
- eight voices per register, with /arch:AVX2 and /fp:precise for the whole
  build;
- both ADR chains run on the lanes (`adr_lanes.h`: 2.1 % down to 1.0 %);
- the shaper's table reads are gathers.

Every check is held in both MXCSR modes, the default and FTZ / DAZ (the plugin's
audio thread). Skipped, with reasons: a resident packed coefficient set and the
record choice in the register are worth tenths of a percent.
