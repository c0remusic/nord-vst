# 05: WAVEFORM SELECT, SHAPE and SHAPE SINE

**What to build:** The panel picks TYPE, CAT and WAVE, and OSC CTRL moves the shape. The SHAPE and SHAPE SINE stages that nd-matrix-1 ports from the firmware play (SHAPE 0, 2, 3, 4; SHAPE SINE 0 to 5); the others of those categories stay for the engine-waves ticket.

**Blocked by:** 03 A playable ANALOG voice, end to end

**Status:** done (2026-11-30)

- [x] Each SHAPE and SHAPE SINE stage ported here matches its golden
- [x] A wave without a port yet is not selectable, or plays silence, and says so in the spec
- [x] Every stage ported here is word-identical to nd-matrix-1's per-stage goldens or Python bit-exact models, and the check is seen failing on a known-bad input first
- [x] `panel_audio_test`: a note sounds, and each new control moves the sound; the check fails with the new unit skipped
- [x] Latency measured by impulse response, unchanged or re-aligned across the layers
- [x] Panel gate green (layout_check, painter_check flat and --table, emit_layout --check) and every suite green
- [x] The worst-case bench (the 46-voice pool at 2F, 48 kHz) stays under the budget fixed by ticket 03, or the overrun goes to the user
- [x] Before the commit, /code-review and /simplify run on the diff, and when it spans several blocks (voice, filter, decimator, rack, panel) an architecture review too (the codebase-design skill: depth, seams, locality)

Plan: `.scratch/synth-analog/map.md` and its tickets 05, 06, 07, 08 and 09. Source rule: a direct port of nd-matrix-1's firmware routine, held to its goldens; an engine-only part only where ticket 05 takes it.

## Done

- **Stages** (8cf85fe, by an agent): SHAPE 0, 2, 3, 4 and SHAPE SINE 0..5 in
  `source/synth/shapes.h`, word-identical to nd-matrix-1's Rust and within its
  Python tolerances. Each stage is also checked on the eight lanes, in both MXCSR
  modes, and each check is calibrated (`tests/synth_shapes_test.cpp`).
- **Voice** (this commit):
  - `oscillator.h` plays the stage of the panel's wave, chosen by its firmware
    category and index;
  - `waves.h` lists the waves that play, with the category runs checked at
    compile time;
  - the section takes the wave and the OSC CTRL shape word.
- **Panel**, as the user chose:
  - a WAVEFORM cap with its lamp makes the three dials under the display pick
    TYPE, CAT and WAVE, as on the hardware, and the display names the wave;
  - OSC CTRL is a knob; both sit in an OSCILLATORS block;
  - only the 11 waves that play can be picked.
  - The SYNTH section now takes four rows: the panel is back to 651 mm wide,
    10 mm taller, and its worst hole drops from 18.9 % to 9.3 %.
- **Checks**:
  - `analog_section_test`: each wave plays its own stage, against an oracle
    written out by hand (calibrated: two waves swapped show). Ten voices through
    the section are the stages by hand for every wave. The worst-case bench
    reads 9.1 %, under the 19 % budget.
  - `panel_audio_test`: OSC CTRL, CAT and WAVE each move the ANALOG sound.
  - `panel_gesture_test`: the dials pick TYPE, CAT and WAVE only while WAVEFORM
    is lit, and only for that cap.
  - `panel_params_test`: the CAT list is `waves.h`'s; this check was seen
    failing with the order swapped.
  - Gate: layout_check PASS in both modes, painter_check flat and --table PASS,
    emit_layout --check matches. Suites 21/21 and 18/18.
- **Reviews**: /code-review, /simplify (four agents) and an architecture review.
  - Applied:
    - the dial context is keyed by its cap;
    - each stage names its own state (forEachState);
    - one category table;
    - the editor looks its caps up once;
    - the host names are OSC TYPE, OSC CAT and OSC WAVE;
    - the ASSUMED items are in `docs/synth-spec.md`.
  - Skipped, with reasons:
    - the WAVE dial's dead positions in small categories, a documented UX
      choice;
    - emit_layout reading the category list from C++: three categories, and a
      test ties them;
    - morphedValue's per-block string lookup, which predates this ticket.
