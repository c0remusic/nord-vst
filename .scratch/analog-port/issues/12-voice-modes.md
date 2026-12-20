# 12: Voice modes

**What to build:** MONO, LEGATO, GLIDE, UNISON and vibrato play. UNISON uses the firmware unison weights and takes no extra voice, as the manual says.

**Blocked by:** 07 SUPER and MULTI

**Status:** done (2026-12-01)

- [ ] UNISON on keeps the pool's voice count unchanged
- [ ] Glide and vibrato follow the VERIFIED knob laws
- [ ] Every stage ported here is word-identical to nd-matrix-1's per-stage goldens or Python bit-exact models, and the check is seen failing on a known-bad input first
- [ ] `panel_audio_test`: a note sounds, and each new control moves the sound; the check fails with the new unit skipped
- [ ] Latency measured by impulse response, unchanged or re-aligned across the layers
- [ ] Panel gate green (layout_check, painter_check flat and --table, emit_layout --check) and every suite green
- [ ] The worst-case bench (the 46-voice pool at 2F, 48 kHz) stays under the budget fixed by ticket 03, or the overrun goes to the user
- [ ] Before the commit, /code-review and /simplify run on the diff, and when it spans several blocks (voice, filter, decimator, rack, panel) an architecture review too (the codebase-design skill: depth, seams, locality)

Plan: `.scratch/synth-analog/map.md` and its tickets 05, 06, 07, 08 and 09. Source rule: a direct port of nd-matrix-1's firmware routine, held to its goldens; an engine-only part only where ticket 05 takes it.

## Prefactor (from ticket 11's /simplify review, 2026-12-01; not done there)

- `AnalogSection::noteOn` forks on SAMPLES before allocating, and `startStroke` repeats the
  slot setup (`take`, note, held, velocity, age). MONO, LEGATO and GLIDE need one allocation path
  for both modes: fold the two into one before adding the modes.
- A SAMPLES lane has no per-call pitch input: its `nsmp::Playback` increment is fixed at the
  voice's start. Glide, vibrato and a pitch LFO need a base increment times a per-call ratio,
  as ANALOG's `dt` is moved by ENV TO PITCH in `AnalogVoices::process`.
- Deferred, measure first: a vectorised, clamp-free Hermite read in `processSamples` (the review
  estimates 15 to 20 % of a SAMPLES voice's cost).
