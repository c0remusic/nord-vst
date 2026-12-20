# 23 Port the fade

Type: task
Status: resolved
Blocked by: 22

## Question

Ticket 22 found that the bus reader's gain `DM(0xC19B8)` is a fade written by `0x125533`. What
is the fade, and can it be ported word for word?

## Answer

**Ported, word for word** (2026-12-09, run). Detail: `docs/research/wave2-firmware.md` 2.2.19.

- `0x12553D..0x125579` is a SIMD crossfade with one lane per routine word of channel 0
  (`DM(0xC1B0A)`, the oscillator `0x12142D`; `DM(0xC1B0B)`, the filter `0x124D66`). When a word
  changes, its lane fades out by 1/217 per pass, the boot word runs while a counter goes from -16
  to 0, the new routine is swapped in, and 16 passes later the lane fades back in. The gain is the
  product of the two lanes' levels; at boot both rise together, so the gain is a squared ramp.
- Broadcast loads through `I1` write PEx's register into both lanes, cut to 32 bits: a PEy change
  alone never swaps its routine in (its counter is PEx's), a PEx word with the top bit clear
  silences both lanes for good, and the gain after a copy is the product of 32-bit levels.
- `tools/wave2/w2_fade.py` captures `fade.json`, seven cases of routine word writes, the twelve
  state words per pass to 899. `w2::Fade` (`source/synth/w2_fade.h`). ctest `w2_fade`: 7 of 7;
  two negative controls and six spoils seen failing. `w2_out` takes its frame gain from it.

Not ported: the three other instances (the other buses' gains), and what writes the routine
words.
