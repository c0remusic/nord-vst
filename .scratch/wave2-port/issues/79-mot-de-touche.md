# 79 The key word: which note, which velocity bits

Type: research
Status: resolved
Blocked by: none

The oracle itself exists: `tools/wave2/w2_oracle.py` boots the voice core in nd-matrix-1's
`sharc-org`, and the ARM's words replayed as message lines play a note (tickets 03 to 05, 74).
What inventory 24's step 3 still lacks is per function: an input the oracle does not yet model,
or a word nobody has read. This is one of the five tickets cut from that step on the user's
choice "Oracle SHARC Wave 2" (2026-12-12): 78 stream door, 79 key word, 80 dual oscillator,
81 wavetable, 82 sample vibrato.

## Question

Ticket 75 ASSUMED that the Wave 2 key word carries the played MIDI key, not the key after OCTAVE
SHIFT, and that the MIDI velocity is the key word's 7 bits. Both come from the ARM side: what
does the ARM write in a voice's key word for a note on, with OCTAVE SHIFT and transpose set, and
at which velocities do the bits change?

## Done when

- ARM runs (unicorn, `w2_boot.py`) sweep note, velocity, OCTAVE SHIFT and transpose; the key word
  is read per event.
- Ticket 75's two items marked VERIFIED or corrected, with a test change if the plugin's input
  differs.

## Answer

Detail: `docs/research/wave2-firmware.md` 2.2.74 (2026-12-13, runs + listing,
`tools/wave2/w2_keyword.py`, `docs/research/data/wave2/keyword.json`). Both of ticket 75's items
were wrong.

- **The note is the played key plus the shifts.** Byte 2 is the note from 60 for notes 21..108.
  OCTAVE SHIFT (`0x80`) and the global octave (`0x4F`) add 12 a step, up to 24. TRANSPOSE (`0x61`,
  with its Enable) and the system transpose (`0x36`) add 1 a step, up to 6.
- **The velocity is a curve, not the MIDI velocity.** The ARM gives 0 for velocities 1..4, 58 at
  64, 112 at 100, and 127 from 117. It is not the Stage 4 key byte either (32 at 64, 98 at 100).
- **Plugin (test change).** The sample filter now takes `pitchOf(note, octave)` and
  `w2::keyWordVelocity(velocity)`. `samples_section_test` runs at OCTAVE 0 and +1: 0 frames off.
  Seen red on each wrong input, put back in the section one at a time: with the played key, 5996
  frames off; with the MIDI velocity, 5996. The reference with either one differs by 5995 frames
  or more.

## Not done

- The negative octaves and transposes. A carried CC is raw 0..127, and the ids clamp it from 0 up.
- With the global octave's Enable set back to 0, the next note keeps its +24 (not explained).
- Where the ARM computes the curve. No run of the 127 values is in the images.
- Bit 8 flips when a slot gets the same word twice (`0xC0121C40`). The plugin has no slots and
  does not model it.
- Decided 2026-12-13 (the user: "Basculer Wave 2"): SAMPLES feeds its voice the Wave 2 curve
  as its key byte too (amp attack, VEL, amp velocity gain), the envelopes keeping the Stage 4's
  laws on it; ANALOG keeps `keyByteOf`. `samples_section_test`'s reference takes the curve, and
  with the Stage 4 key byte it is 5997 frames off; the section put back on `keyByteOf` fails 5
  checks.
