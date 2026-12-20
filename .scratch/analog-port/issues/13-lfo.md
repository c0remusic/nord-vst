# 13: LFO

**What to build:** The LFO plays from the panel, as nd-matrix-1's engine LFO (an explicit exception of ticket 05), on its targets.

**Blocked by:** 04 Filters, 05 WAVEFORM SELECT, SHAPE and SHAPE SINE

**Status:** done (2026-12-02)

- [ ] The LFO matches nd-matrix-1's engine output for the same settings
- [ ] Every stage ported here is word-identical to nd-matrix-1's per-stage goldens or Python bit-exact models, and the check is seen failing on a known-bad input first
- [ ] `panel_audio_test`: a note sounds, and each new control moves the sound; the check fails with the new unit skipped
- [ ] Latency measured by impulse response, unchanged or re-aligned across the layers
- [ ] Panel gate green (layout_check, painter_check flat and --table, emit_layout --check) and every suite green
- [ ] The worst-case bench (the 46-voice pool at 2F, 48 kHz) stays under the budget fixed by ticket 03, or the overrun goes to the user
- [ ] Before the commit, /code-review and /simplify run on the diff, and when it spans several blocks (voice, filter, decimator, rack, panel) an architecture review too (the codebase-design skill: depth, seams, locality)

Plan: `.scratch/synth-analog/map.md` and its tickets 05, 06, 07, 08 and 09. Source rule: a direct port of nd-matrix-1's firmware routine, held to its goldens; an engine-only part only where ticket 05 takes it.

## Firmware first (user, 2026-12-01)

The user proposed porting the Nord Lead's LFO. That was set aside: the Stage 4's synth is the Nord Wave 2 engine (`DSPS`, nd-matrix-1 `ns4-firmware-teardown.md:52`), not the Lead A1, and no Lead source exists locally. Before falling back on nd-matrix-1's engine LFO, phase 1 looks for the Stage 4's own LFO routine in `DSPS` (`content/firmware/ns4_bank0_CODE.bin` and the oracle). What is already known is in nd-matrix-1 D207 (`audio-remaining.md:63`): the cutoff term is `512 depth lfo`, with depth word `kLFOAmt / 127 * 0x40000000`. The LFO is clocked by DSP frames, not the ARM tick. Still open: the waveform, the rate law and the running scale.

A second image of the same engine is local: `C:\Users\LEETJ\Downloads\Update Nord Wave 2 OS v1.24.exe` (11.9 MB) and `.zip` (6.5 MB). Use it to cross-locate the shared synth routines, the LFO and the unison stages (ticket 12's wall) included, by scoring the routines in both images, as nd-matrix-1 did across the FX cores. The user vouches for the file (official Nord update). It is only read, never run: running the `.exe` would only start the USB updater for a Wave 2. Extract it into its own folder. An engine-only part needs the user's agreement, block by block.


## Prefactor (from ticket 12's review, 2026-12-01; not done there)

- Cutoff and amp have no per-call seam yet: generalise `PitchMods` (analog_voice.h) into a
  per-call mods struct (pitch octaves, a cutoff index offset per nd-matrix-1 D207 `512 depth lfo`,
  an amp factor) read in `pass<>`. A global free-running LFO fits beside `vibratoCalls()`
  (analog_section.h): generalise it into one modulation-sources step computed for a chunk's calls
  before the groups run (the renderChunk invariant).
- `applyPanel`'s `morphedValue` builds a juce::String on the audio thread for every `byte()`:
  pre-existing; resolve the morph entries to pointers off the audio thread (a separate follow-up).

## Built (2026-12-02)

The Stage 4's own LFO was found in the firmware. The port is the firmware's, not nd-matrix-1's
engine LFO. Commits:
- 4c9b8da and 9839a51: the prefactor
- c1403de: `lfo.h` and the oracle
- f83735e: the destinations
- then the panel and the docs

The details are in `docs/synth-spec.md`, section "LFO, ticket 13".

- The amp is not an LFO destination: the ARM's kLFODst is OFF, OSC CTRL, PITCH, FILTER. The
  prefactor's amp seam was dropped.
- PITCH plays nd-matrix-1's engine law, 2^(T[amt] y / 12), with y bipolar. This is ASSUMED, taken
  with the user's agreement. **Open:** the firmware's reader of the LFO's pitch output is not
  located.
- **Open:** whether a note-on resets the phase. There is no capture of one; the LFO runs free.
- ASSUMED: the S/H word starts on the image's 0x1267, and the smoother's state starts on 0. The
  shaper reads the phase of the same pass; the bus between the cores may lag it by one pass.
- Not ported: MST CLK (no master clock), the LFO's SECTION (multi-layer), the WAVEFORM display.
- The follow-up above still stands: `morphedValue` builds a juce::String per knob on the audio
  thread, and the LFO adds two more.
