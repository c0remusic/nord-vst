# 88 W2 SAW plays in the SYNTH section

Type: task
Status: resolved
Blocked by: 87

The tracer bullet of ticket 84: the Wave 2 oscillator heard in the plugin for the first time, as
an oscillator stage of the Stage 4 ANALOG voice.

## What to build

OSC TYPE gains a fourth type, `W2` (`ANALOG / WAVE / FM / W2`), on the panel, the host parameter
and the display. Under `W2`, category 1 is SAW: the voice renders `w2::Oscillator` with the Saw
routine, at the voice's pitch through ticket 87's conversion. The stage's output replaces the
Stage 4 oscillator's output only; filter, envelopes, unison and the rest of the voice are shared.
One stage instance per plugin voice (ticket 86); phases reset at note on as the port does.

## Acceptance criteria

- [x] Playing a note with OSC TYPE `W2`, category SAW, sounds, and its oscillator output before
      the filter equals `w2::Oscillator` Saw driven by the same increments (test through the
      voice, not only through the stage).
- [x] Level before the filter: the Wave 2 record's own output gain (0.25), no factor added; the
      empirical per-type level table gets no `W2` row (decided with the user, 2026-12-14).
- [x] OSC CTRL and its modulations do nothing under `W2`.
- [x] The display names type, category and wave for `W2` SAW.
- [x] A Stage 4 program import never selects `W2` (test on the import corpus).
- [x] `W2` is the fourth choice, so saved indices 0..2 load unchanged; a state saved before this
      ticket reloads with the same OSC TYPE (test). The shift of the normalized value seen by host
      automation is noted in the commit.

## Answer

`kTypeW2 = 3` in `source/synth/oscillator.h`, one wave (`kFirstW2`, named `W2 / SAW / Saw`);
`AnalogVoices::processW2` (`source/synth/analog_voice.h`) steps one `w2::Oscillator` per voice,
reset at note on, at `w2::Pitch::voiceIncrement(key, shift + 12 log2(inc / dt))`, and its lane 0
takes the Stage 4 oscillator's place before the shared filter. Gain 1 (`selectedLevel`'s default):
the record's 0.25 is the only level. `OscillatorT` stays silent and skips its tables under `W2`,
so OSC CTRL, its modulations and the WAVE bank reach nothing.

- Through the voice (`analog_section`): 4 lanes, notes 36/52/64/96, one tuned +7.25 semitones,
  one retaken by a new note mid-run, OSC CTRL, the osc envelope on it and the LFO's shape offset moving: 0 of 9600 words off a fresh
  `w2::Oscillator` at `voiceIncrement` through the same filter and amp. Seen red: W2 silent
  (9590 of 9600, the test before the wiring), the tune dropped (2397), the FM level row applied
  (9590), the old phase kept on the retaken lane (1198).
- Through the plugin (`panel_audio`): TYPE W2 moves the render by 0.0225 (peak 0.0173); OSC CTRL
  at 1 moves it by 0.
- Display: `waveNames` gives `W2`, `SAW`, `Saw`; TYPE's choices are ANALOG, WAVE, FM, W2
  (`panel_params`).
- Import: 0 layers on W2 across the 768 factory programs (`stage_import`). Seen red: counting
  ANALOG instead, 3627.
- State: a saved state rewritten to OSC TYPE 0, 1, 2 reloads on 0, 1, 2 (`panel_params`). Seen
  red: a normalized value written instead.
- Host automation: TYPE's normalized value moves, WAVE 0.5 to 1/3, FM 1.0 to 2/3, W2 at 1.0.

The octave (settled 2026-12-15 by measurement, wave2-firmware.md 2.2.79, `tools/wave2/w2_rate.py`):
the Wave 2's voice runs 4 frames a pass at 2F, F / 2 passes a second, so the stage's pass per
Stage 4 call is its own rate and note 60 is 261.76 Hz (oracle and plugin). The rate comes from
the host's vibrato law (seconds per update as a literal) and the oracle's vibrato cycle in
passes; 2.2.73's "at F" was wrong. `analog_section` now measures notes 48, 60 and 72 at the
section's output. Seen red: half the increment.

Open, also in `docs/references.md`: the stage steps on the key on's call (ASSUMED; the Wave 2
skips its routine on that pass); each note starts at phase 0 (ASSUMED; the firmware keeps a
channel's phases across notes); no test compares a modulated increment; UNISON, the per-channel
pitch offset (ticket 86) and a golden of W2 into the Stage 4 filter are not covered.
