# 78 The sample stream door: rate word, buffer feed, frames per pass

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

Ticket 73 fed the voice's input buffer `DM(0xC0100 + 4 v)` by hand and left two things unread:
the word the voice writes at `DM(0xC0000 + 4 v)` each pass, presumably its request to the
streaming hardware, and the interpolator `DO` loop at `0x1243FB` with its PM coefficients at
`0x96005`. What does the voice ask for each pass, how many source frames does one pass consume
at a given pitch, and what full scale does it expect? The answers settle two of ticket 75's
ASSUMED items ("a call of 4 frames at F is one Wave 2 pass", "the strokes' full scale is the
Wave 2's") and give tickets 81 and 82 an input.

## Done when

- The request word's meaning, VERIFIED on runs at three pitches and two notes.
- A feed in the message script that answers the request the way the hardware would, observed
  failing without it (the voice reads zeros or repeats).
- Ticket 75's two items marked VERIFIED or corrected in `source/synth/analog_section.h`.

## Progress (2026-12-12, listing + run)

- **Head of the sample voice routine (listing `0x1243A9..0x1243F2`).**
  - The voice's step is `FIX(DM(-29, I2) * DM(-32, I4)) BY 31`, stored at `DM(-27, I2)`.
  - The request word is `2 (step + step * DM(-26, I6))`, a 1.31 product. It is written to
    `DM(DM(0xC0204) + v)` = `DM(0xC0000 + v)`: **one word per voice**, `M3` = v (not `4 v` as
    ticket 73 guessed).
  - `request >> 18` is added to the voice's accumulator `DM(-18, I7)`.
  - The buffer is read at `DM(DM(0xC0205) + 4 v)` = `DM(0xC0100 + 4 v)`, words 0 and 2 at the head (`M0`
    = 0, `M2` = 2), each clipped to +-3.0; the answer below shows words 1 and 3 are read too. A three-pass `DO` loop with five PM coefficients per stage
    from `0x96005` follows.
- **The request word scales with pitch (run, trace at `0x1243D4`, voice 0, bank 4, the boot's
  words).** Note 48: `0x00C585DC`; note 60: `0x018B0B8C`; note 72: `0x03161740`. That is a factor
  2 per octave. Idle voices keep `0x018B0B8C`.
- **Two exchange blocks, swapped every pass (listing `0x1254F4..0x125511`).** The mailbox handler
  sets `DM(0xC0204)` / `DM(0xC0205)` to `0xC0000` / `0xC0100`, or to `0xB7000` / `0xB7100` when
  `DM(0xC3A69)` is not `0x28300400`. It reads like a double-buffered link to the sample hardware:
  - the out block holds the 16 request words at `+0..15`, and from `+0x50` the routine at
    `0x1278B5` writes groups of four scaled words (presumably the voice core's audio to the
    hardware);
  - the in block holds 4 words per voice at `4 v` and, from `+0x40`, words the routine at
    `0x1266AD` copies to `DM(0xC227E..0xC22A2)` (four of them also as `FIX .. BY 30`).
  The oracle has no second block: the scripted feed of ticket 74 wrote `0xC0100..3` only, which
  works while `DM(0xC3A69)` stays `0x28300400`.

## Answer

**Corrected 2026-12-15 (wave2-firmware.md 2.2.79): the pass rate is F / 2, so the stream runs at F
and the voice's output at 2F. Where this answer says F / 2 and F, read F and 2F; "a call of 4
frames at F is one Wave 2 pass" is false, not VERIFIED (ticket 91).**

Detail: `docs/research/wave2-firmware.md` 2.2.73 (2026-12-12, listing + run, `tools/wave2/w2_stream.py`,
`docs/research/data/wave2/stream.json`).

- **The request word is the note's frequency over F, in 0.32.** For notes 36, 48, 60, 72 and 84
  it is `0x0062C2EE` .. `0x062C2E58`, and `f 2^32 / word` gives F = 43402.29 .. 43402.37 Hz,
  within 1.2e-6 of the plugin's 43402.34. It carries no sample root: matching a sample's root
  key to the note is the stream hardware's job, which the DSP does not see.
- **The in block gives 2 stereo frames per voice per pass.** An impulse on one word shows it
  (four runs, one per word): word 0 is lane x at the pass's first frame, word 1 lane x two output
  samples later, words 2 and 3 the same for lane y.
- **A fixed x2 interpolator turns them into 4 output frames per pass.** The impulse response is
  the same at notes 36, 60 and 84: 0.0251, 0.1759, 0.5147, 0.7889, 0.6123, 0.1061, -0.1848, ...,
  with each phase summing to 1.0 (unity gain), from the three-stage loop with PM coefficients at
  `0x96005`. So the stream runs at F / 2 per voice, and the voice's output at F.
- **The feed.** An oracle input is 4 words per pass at `DM(0xC0100 + 4 v)`, read as
  `x(2n), x(2n+1), y(2n), y(2n+1)` of a signal at F / 2. With no feed every filter-entry word stays
  0 (seen). The request word does not change what the DSP reads, so a golden may feed any signal.
- **Ticket 75's items.** "A call of 4 frames at F is one Wave 2 pass": VERIFIED (rate and count).
  "The strokes' full scale is the Wave 2's": still ASSUMED. The voice takes the stream's floats at
  unity gain and clips words 0 and 2 at +-3.0 (listing; 1 and 3 not traced), but the hardware's scale is not visible from the DSP.
  `source/synth/analog_section.h` says so.

## Not done

- The plugin feeds the sample filter the strokes' F-rate reads, where the Wave 2 feeds it an F / 2
  stream through the interpolator (band-limited near F / 4). Porting the interpolator, or not, is
  a choice for the plugin, not made here.
- The modulation word `DM(-26, I6)` in the request (zero in these runs), the second exchange
  block `0xB7000 / 0xB7100`, and the out block's words from `+0x50`.
