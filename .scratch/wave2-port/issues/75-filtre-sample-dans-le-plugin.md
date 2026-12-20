# 75 The sample filter in the plugin

Type: task
Status: resolved
Blocked by: 74

## Question

Ticket 74 ported the Wave 2's sample filter (`w2::SampleFilter`), but nothing played it. Where
does it go in the plugin, and as which controls?

## Decision

The user's choice (2026-12-12, "Host params SAMPLES"): per-layer host parameters, played by the
SAMPLES voice, no rack part.

- `synth.<l>.smpflt.on` (SMP FILTER ON, OFF by default), `.type` (LP12, LP24: the voice core's
  type 0, one stage, and type 1, two in cascade; the Wave 2's types 1..5 all give the second),
  `.freq` (0..127, default 127), `.kbd` (0, 1/3, 2/3, 1), `.vel` (VEL AMT 0..127, default 0). The
  defaults are the firmware's.
- The type names LP12 and LP24 are this project's: the stages' output is their low state.

## Answer

- `AnalogSection::Settings::sampleFilter` carries the five values. Each SAMPLES stroke (key-off
  strokes too) takes the Wave 2's words and key-on cutoff at its start (`startStroke` ->
  `AnalogVoices::startSampleFilter`), from the played key and the MIDI velocity.
- `AnalogVoices::processSamples` runs the filter on each call's 4 reads, both channels (a mono
  stroke's left in both), before the Stage 4's filter: the Wave 2's order, the voice routine's
  tail then the channel filter. ENABLE off is type -1, which leaves the reads unchanged, so it is
  not run.
- ASSUMED (`analog_section.h`'s header): a call of 4 frames at F is one Wave 2 pass; the played key
  (not OCTAVE SHIFT's) and the MIDI velocity are the key word's; the strokes' full scale is the
  Wave 2's sample words'.
  - Later: the pass "VERIFIED" by ticket 78, then found false: a pass is 4 frames at 2F
    (wave2-firmware.md 2.2.79; corrected by ticket 91, two passes a call behind the interpolator). The key and velocity CORRECTED by ticket 79: the key
    word carries OCTAVE SHIFT's octaves and the ARM's velocity curve; the filter now takes
    `pitchOf(note, octave)` and `w2::keyWordVelocity(velocity)`.
- **Tests.**
  - `samples_section_test`: byHand, the section's stage-by-stage reference, now runs
    `w2::SampleFilter` on the reads. Both types, stereo and mono, KBD TRK 2/3, VEL AMT 64: 0
    frames off. Seen red first: 5997 of 6000 frames off before the voice ran it. Calibration:
    the reference without it differs on every case.
  - `panel_audio_test`: SMP FILTER ON at FREQ 0 takes a SAMPLES note's energy from 1.8e-6 to
    4.8e-13; FREQ alone with the filter off changes nothing; in ANALOG the filter changes nothing.

## Not done

- A rack part: none, by the decision.
- The OCTAVE SHIFT and velocity mappings above stay assumptions: no Wave 2 run ties them.
