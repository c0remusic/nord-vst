# 87 The voice's pitch as a Wave 2 increment

Type: task
Status: resolved
Blocked by: none

Ticket 84 decided one pitch for the `W2` oscillator stage: the Stage 4 ANALOG voice's own (note,
octave, tune, oscillator envelope, LFO, wheel), converted into the Wave 2 pitch increment at the
stage's input. No second set of pitch modulators.

## What to build

A pure conversion from the voice's pitch to the increment `w2::Oscillator::step` takes, so the
`W2` stage of ticket 88 can play at the voice's pitch. Nothing audible yet: the conversion stands
on its own and is held to `w2::Pitch`.

## Acceptance criteria

- [x] Given the voice's pitch for a note with no tune, envelope, LFO or wheel, the conversion
      returns the increment `w2::Pitch::step` returns for that note, equal to the bit, on every
      note of the oscillator goldens.
- [x] Offsets of the voice's pitch (tune, octave, a modulation) land on the Wave 2 pitch table
      the same way `w2::Pitch` would with the equivalent sum; the test covers at least a tune
      offset and the clip at both ends.
- [x] Known gap, recorded in the code next to the conversion, not closed: the Wave 2 adds a boot
      pitch offset per channel (`DM(0xC16B4 + 2N)`, -0.96 to +0.90 cent, ticket 86);
      `w2::Pitch` fixes it at channel 0's `0x24DFE`, and so does this conversion.

## Answer

`w2::Pitch::voiceIncrement(note, semitones)` in `source/synth/w2_pitch.h`, ctest `w2_voice_pitch`.
The ANALOG voice holds an integer key and offsets off it (`AnalogVoices::start`'s `shift` in
semitones for OCTAVE SHIFT and the tune; GLIDE, VIBRATO and the LFO in octaves; ENV TO PITCH in
semitones). So the conversion takes the key and the offsets' sum in semitones, never the float
increment `dt`. The sum is `Pitch::keyTerm(note) + semitones x 0x01000000`, clipped to
`+-0x58000000`, read through the same table read as `Pitch::step` (`Pitch::incrementOf`, split
out of `step`).

- No offset: equal to the bit to `Pitch`'s increment on the 9 notes of `osc.json` and on all 128
  MIDI notes.
- Tune (5 words) and tune with the third envelope's modulation (2), on the 9 golden notes: the
  offset of `Pitch`'s own settled sum gives `Pitch`'s increment, 63 of 63. The clip at both ends
  (note 100 + 64 semitones, note 20 - 64) and 20 semitones past it: equal. +12 semitones equals
  the note an octave up, notes 0..115.
- Seen red: the key term without its offset (192 failures), the cutoff's clip bound at the low
  end (2), a semitone of `2^23` (183).
- Gap recorded in the code and in `docs/references.md`: channel 0's key offset for every voice
  (ticket 86). ASSUMED: the offset rounds to the nearest word (no test can pin it: a word moves
  the increment about 1 step in 24, one-off probe); `|note - 60 + semitones|` stays under 128, where
  the saturating sum and the block's wrapping add agree.
- For ticket 88: the increment is a step per Wave 2 pass, 4 frames at 2F (wave2-firmware.md 2.2.79).
