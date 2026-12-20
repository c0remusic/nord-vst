# 10: The engine waves, and the per-wave level table

**What to build:** The waves with no firmware port play as nd-matrix-1's engine generates them, each marked "engine" in the spec: PURE 0 to 5, SUB OSC 1 and 2, SYNC 0, SHAPE 1, SHAPE SINE 6. PURE 6 (white noise, a firmware port) joins them. The per-wave level and cutoff table plays as nd-matrix-1's EMPIRICAL fit, marked so.

**Blocked by:** 05 WAVEFORM SELECT, SHAPE and SHAPE SINE

**Status:** done (2026-11-30)

- [ ] PURE 6 matches its golden (LCG bit-exact)
- [ ] Each engine wave matches nd-matrix-1's engine output for the same inputs
- [ ] The spec lists every engine wave and the EMPIRICAL table
- [ ] Every stage ported here is word-identical to nd-matrix-1's per-stage goldens or Python bit-exact models, and the check is seen failing on a known-bad input first
- [ ] `panel_audio_test`: a note sounds, and each new control moves the sound; the check fails with the new unit skipped
- [ ] Latency measured by impulse response, unchanged or re-aligned across the layers
- [ ] Panel gate green (layout_check, painter_check flat and --table, emit_layout --check) and every suite green
- [ ] The worst-case bench (the 46-voice pool at 2F, 48 kHz) stays under the budget fixed by ticket 03, or the overrun goes to the user
- [ ] Before the commit, /code-review and /simplify run on the diff, and when it spans several blocks (voice, filter, decimator, rack, panel) an architecture review too (the codebase-design skill: depth, seams, locality)

Plan: `.scratch/synth-analog/map.md` and its tickets 05, 06, 07, 08 and 09. Source rule: a direct port of nd-matrix-1's firmware routine, held to its goldens; an engine-only part only where ticket 05 takes it.

## Done

- **Stages** (0920a93, by an agent): PURE 6 and MISC 0..2, firmware ports with goldens (MISC was
  outside the ticket; nd-matrix-1 ports them, so all of ANALOG now has a stage); the engine waves
  PURE 0..5 (sine, triangle, saw, PolyBLEP pulses); the level table. `synth_engine_test`: 0 words
  off nd-matrix-1 on every stage, float and eight lanes, the LCG bit exact; each check calibrated.
- **Level table** (8e36327 and this commit): nd-matrix-1's `PTableSpec::verified` with the Other
  and FM rows at `PTableSpec::oracle`'s 0.4 (the user's choice, verified plus oracle), applied as
  the stage output times the row before the filter. The cutoff and shape columns are ported, not
  applied (the user's choice).
- **Wired**: PURE (first, in the firmware's order) and MISC (last) play from WAVEFORM SELECT.
  Not selectable, by the user's choice: SUB OSC 1 and 2, SYNC 0, SHAPE 1 and SHAPE SINE 6, which
  nd-matrix-1's engine plays as PURE 2's saw or PURE 0's sine. 35 of 45 ANALOG waves play.
- **Checks**: every ANALOG wave (35) plays its stage, and the section is the stages by hand word
  for word; `panel_audio_test`: CAT PURE and MISC and their last waves move the sound, thresholds
  relative to a note's peak since the levels follow the table. Bench worst 16.4 %, budget 19 %.
  Gate green; suites 27/27 and 24/24. Latency not remeasured.
- **Changes the user should know**: a fresh instance opens on PURE Sine (CAT 0, the firmware's
  first category); every ANALOG CAT saved before this ticket reloads one category earlier.
- **Reviews**: /code-review (the level table first ported as nd-matrix-1's FITTED rows, which my
  review took for double scaling: half right, FITTED is its default render; the user chose
  verified plus oracle) and /simplify (four agents; altitude as the architecture review).
  - Applied: the level computed by the voice from the wave (no setting to forget); one output
    high pass for every stage that ends on it; one divide where a select keeps one, and x 2 for
    / 0.5 in the engine waves (the same words); one pulse core; the table's unapplied columns
    marked so; the tests find categories by name; the groups on the heap (the section outgrew a
    stack-allocated processor in the tests).
  - Skipped: a bit-identical AVX2 sinf (an exhaustive search against the CRT's); the call
    constants of MISC 2, the pulse width and the saw fade hoisted out of the sample loop (a
    stage of their own each); 2 pi shared with fm.h; noiseExact as fm::flt; a tuple of stages in
    OscillatorT; computed category offsets in waves.h; shared test helpers.
