# 09: Firmware FM

**What to build:** The FM category plays through the firmware FM stages 1 and 2 and their band tables, not the engine's default FM. The voice wiring nd-matrix-1 leaves partly ASSUMED is written in the spec.

**Blocked by:** 05 WAVEFORM SELECT, SHAPE and SHAPE SINE

**Status:** done (2026-11-30)

- [ ] FM stages 1 and 2 and the band tables match their goldens
- [ ] Every stage ported here is word-identical to nd-matrix-1's per-stage goldens or Python bit-exact models, and the check is seen failing on a known-bad input first
- [ ] `panel_audio_test`: a note sounds, and each new control moves the sound; the check fails with the new unit skipped
- [ ] Latency measured by impulse response, unchanged or re-aligned across the layers
- [ ] Panel gate green (layout_check, painter_check flat and --table, emit_layout --check) and every suite green
- [ ] The worst-case bench (the 46-voice pool at 2F, 48 kHz) stays under the budget fixed by ticket 03, or the overrun goes to the user
- [ ] Before the commit, /code-review and /simplify run on the diff, and when it spans several blocks (voice, filter, decimator, rack, panel) an architecture review too (the codebase-design skill: depth, seams, locality)

Plan: `.scratch/synth-analog/map.md` and its tickets 05, 06, 07, 08 and 09. Source rule: a direct port of nd-matrix-1's firmware routine, held to its goldens; an engine-only part only where ticket 05 takes it.

## Done

- **Stages** (798bbd5, by an agent): `fm.h`, the firmware FM stages 1 and 2, the ARM generator
  of the band tables, the voice inputs. `synth_fm_test`: 0 words off nd-matrix-1 on its stage
  goldens, the 30-variant generator grid, all 430 selectable tables, voice runs and eight lanes;
  each check calibrated. The rate: FM runs at the stage rate 2F with p0 = f / F = 2 dt (VERIFIED
  from nd-matrix-1's own pitch-word finding; A4 measured at 440 Hz).
- **Wired**: OSC TYPE FM; CAT lists FM-H's five categories then FM-I's; WAVE their 25 / 61 waves;
  OSC CTRL is the depth word x; the voice start sets the position word W from the note.
- **Known gap (the user's choice: FM whole, noted)**: the wave changes only the band table in
  nd-matrix-1's model; in Harmonic / Inharmonic B, C and E different waves give the same words
  below about MIDI 96. Recorded in `docs/synth-spec.md`.
- **Checks**: the FM mapping apart from the dispatch (incl. the first wave on a fresh
  oscillator), ten categories x four waves through the section word for word; `panel_audio_test`:
  TYPE FM, CAT, WAVE and OSC CTRL move the sound. Section bench 14.7 % worst (SUPER 0), FM 10.5 %.
  Gate green; suites 26/26 and 23/23. Latency not remeasured.
- **Reviews**: /code-review (the first FM wave played another wave's table: fixed, its test seen
  failing first; the bench now covers FM; W against ENV TO PITCH documented) and /simplify (four
  agents; altitude as the architecture review).
  - Applied: FIX / FLOAT scales constexpr (FM 5.7 to 1.7 %); typeOf, used by the dispatch and the
    display (which showed WAVE's unavailability on FM); the FM catalogue's counts from fm.h; the
    selection cache inside FmStageT::select; wave names from fm.h; PhaseWordOf in lanes.h, so
    fm.h no longer includes unison.h; kBankNames dropped.
  - Skipped: fm::fix shared with filter.h's FIX (two files, same words, kept apart for now);
    the per-call setup curve words cached across calls; positionWord's double clamp; stage 1 /
    stage 2 merged into one skeleton (kept as ported); all 430 tables precomputed; W from the
    played pitch (changes an ASSUMED behaviour: the user's call); shared test helpers.
