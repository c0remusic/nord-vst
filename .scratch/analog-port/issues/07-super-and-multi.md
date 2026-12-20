# 07: SUPER and MULTI

**What to build:** The SUPER (0 to 4) and MULTI stages play on the VERIFIED P words nd-matrix-1 keeps opt-in, not its placeholder constants. Where a word is still ASSUMED, the spec says so.

**Blocked by:** 05 WAVEFORM SELECT, SHAPE and SHAPE SINE

**Status:** done (2026-11-30)

- [ ] Each SUPER and MULTI stage matches its golden on the VERIFIED words
- [ ] Every stage ported here is word-identical to nd-matrix-1's per-stage goldens or Python bit-exact models, and the check is seen failing on a known-bad input first
- [ ] `panel_audio_test`: a note sounds, and each new control moves the sound; the check fails with the new unit skipped
- [ ] Latency measured by impulse response, unchanged or re-aligned across the layers
- [ ] Panel gate green (layout_check, painter_check flat and --table, emit_layout --check) and every suite green
- [ ] The worst-case bench (the 46-voice pool at 2F, 48 kHz) stays under the budget fixed by ticket 03, or the overrun goes to the user
- [ ] Before the commit, /code-review and /simplify run on the diff, and when it spans several blocks (voice, filter, decimator, rack, panel) an architecture review too (the codebase-design skill: depth, seams, locality)

Plan: `.scratch/synth-analog/map.md` and its tickets 05, 06, 07, 08 and 09. Source rule: a direct port of nd-matrix-1's firmware routine, held to its goldens; an engine-only part only where ticket 05 takes it.

## Done

- **Stages** (f232756, by an agent): SUPER 0, SUPER 1, SUPER 2..4 and MULTI 0..5 in
  `unison.h`, on the verified P words (`StageWords`, generated with SUPER 2..4's
  tables into `unison_tables.h` by `tools/ndm1_synth_unison_dump.rs`).
  `synth_unison_test`: 0 words off nd-matrix-1 on its golden11 rows, on running
  rows at 2F for all 11 waves, and on eight lanes against float (default mode and
  FTZ / DAZ, a lane restarted); each check calibrated on a bad input.
- **Wired**: MULTI 0..5, SUPER 0 and SUPER 1 play from WAVEFORM SELECT, the two
  categories appended in the firmware's order (saved CATs keep their meaning).
  SUPER 2, 3 and 4 are not selectable (the user's choice): identical words and one
  table, so one sound under three names. The voice start resets the unison phases
  to their staggered start through `OscillatorT::startLane`.
- **Checks**: every wave (25) plays its stage, keyed on the firmware's pair, and
  the section is the float stages by hand word for word; `panel_audio_test`: CAT
  MULTI and its last wave move the sound. Bench on SUPER 0: 14.5 % (budget 19 %).
  Gate green; suites 24/24 and 21/21. Latency not remeasured: the decimator and
  the layer path are untouched.
- **Reviews**: /code-review, /simplify (four agents; altitude as the architecture
  review).
  - Applied: CAT picked by name in `panel_audio_test`; the unison increments,
    fades and gains formed once a call (18.0 to 14.5 %); one spread law with its
    scale; one start-phase helper; `kLanesOf`, `IV` and `setWord` in `lanes.h`;
    the zeroing inside `OscillatorT::startLane`; MULTI's words indexed, not
    searched; the biquad words constexpr; the dispatch test's MULTI cases flat.
  - Skipped: the wrapped-phase fast path for sawDiff and wrap1 (about 25 % of the
    stage, not needed under the budget now); words passed to process instead of
    held by the stage; SUPER 2..4 split into a header of its own; shared test
    and dump helpers (older pattern); the stage level against the other stages
    (P[16] x mix, nd-matrix-1's 1.6 EMPIRICAL not applied, docs/synth-spec.md).
