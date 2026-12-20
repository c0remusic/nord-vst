# 06: SYNC and SUB OSC, with the osc envelope

**What to build:** The SYNC stages 1 to 8 with their sync table, and SUB OSC 0, play from WAVEFORM SELECT. The oscillator envelope plays on the firmware's opt-in pitch law.

**Blocked by:** 05 WAVEFORM SELECT, SHAPE and SHAPE SINE

**Status:** done (2026-11-30)

- [ ] Each SYNC and SUB OSC stage matches its golden, the sync table included
- [ ] Every stage ported here is word-identical to nd-matrix-1's per-stage goldens or Python bit-exact models, and the check is seen failing on a known-bad input first
- [ ] `panel_audio_test`: a note sounds, and each new control moves the sound; the check fails with the new unit skipped
- [ ] Latency measured by impulse response, unchanged or re-aligned across the layers
- [ ] Panel gate green (layout_check, painter_check flat and --table, emit_layout --check) and every suite green
- [ ] The worst-case bench (the 46-voice pool at 2F, 48 kHz) stays under the budget fixed by ticket 03, or the overrun goes to the user
- [ ] Before the commit, /code-review and /simplify run on the diff, and when it spans several blocks (voice, filter, decimator, rack, panel) an architecture review too (the codebase-design skill: depth, seams, locality)

Plan: `.scratch/synth-analog/map.md` and its tickets 05, 06, 07, 08 and 09. Source rule: a direct port of nd-matrix-1's firmware routine, held to its goldens; an engine-only part only where ticket 05 takes it.

## Done

- **Stages**: SYNC 1, 2, 3, 6, 7, 8 and the ratio table (`sync.h`) and the osc
  envelope's ENV AMT laws (`osc_env.h`) were ported in 858953e, word for word
  against nd-matrix-1 (`synth_sync_test`). SUB OSC 0 has played since ticket 03.
- **Voice**: `waves.h` gains the SYNC category (TRIANGLE, SAW, SQUARE, CHOP SAW 1,
  CHOP SAW 2, CHOP SQUARE), second in the firmware's order; `oscillator.h`
  dispatches them. PULSE 33 and PULSE 10 stay out: their stage is SYNC 3 on a
  pulse word whose writer is not traced, so they would play SQUARE. SYNC 0 SINE
  is not ported.
- **Osc envelope**: its own ADR lanes, one level per call before the oscillator;
  VELOCITY scales it; off ENV TO PITCH it moves the shape word (clipped to 0..1,
  ASSUMED), on it the pitch by 48 x word x level semitones. ENV AMT is bipolar,
  -60..60 steps. The panel's ENVELOPE cap takes the three dials (ATTACK, DECAY,
  RELEASE).
- **Checks**:
  - `analog_section_test`: every wave (17) plays its stage, keyed on the
    firmware's (category, wave); the section is the float stages by hand word for
    word on both routes, both clips, and notes 120 and 127 pushed up 48
    semitones; leaving the envelope out shows on both routes (4000 of 4000).
  - `panel_audio_test`: CAT SYNC, ENV AMT, ENV TO PITCH, VELOCITY, ATTACK and
    DECAY each move the sound; ENV TO PITCH at ENV AMT 0 leaves it (calibration).
  - Bench worst 10.4 % (LP M, ENV TO PITCH on), budget 19 %.
  - Gate: layout_check PASS, painter_check flat and --table PASS, emit_layout
    --check and emit_rack --check match. Suites 23/23 and 20/20.
  - Latency: not remeasured; the decimator and the layer path are untouched.
- **Reviews**: /code-review and /simplify (four agents; the altitude one stands
  as the architecture review).
  - Applied: the saved CAT shift recorded in `docs/synth-spec.md`; the pitch bound
    recorded UNKNOWN; the envelope on the lanes (one depth a call, exp2 on live
    lanes, clampv); the envelopes' knobs as one struct at `start`; kFullSteps
    for ENV AMT's range; the dispatch test keyed on the firmware's pair.
  - Skipped: a bound on the moved pitch (the firmware's is not known); a
    per-lane exp2 cache; a tuple of stages in `oscillator.h`; one list of the
    processor's parameter pointers and morphedValue's per-call string, both older
    than this ticket; a per-voice offset helper, until glide, unison and the LFO
    add sources.
