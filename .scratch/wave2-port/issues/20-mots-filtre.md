# 20 Port the filter's words

Type: task
Status: resolved
Blocked by: 19

## Question

Ticket 19 ported the filter `0x124D66` fed by its four words as recorded. Can their producers,
the pitch block's PEy half (cutoff, `DM(0xC2C28)`) and the control block (table position,
`DM(0xC2C2A)`), be ported word for word, so the filter runs from the ARM's words alone?

## Answer

**Ported, word for word** (2026-12-04, run). Detail: `docs/research/wave2-firmware.md` 2.2.16.

- `w2::Cutoff` (`source/synth/w2_pitch.h`): the cutoff base smoothed as the tune, plus a fixed
  key term (it does not follow the note), plus twice the second envelope's output through its
  depth, by saturating adds, clipped, read through the image's cutoff table (166 words,
  exponential, `I7 = 0xC0BD3`).
- `w2::Control` (`source/synth/w2_control.h`): CC 60's word smoothed in float
  (`y = 0.995 y + 0.005 x`), then `FIX((clip(y, +-0.5) + 0.5) BY 31)`.
- `filter.json` gained the cutoff table and a case below the clip (19 cases). ctest `w2_filter`
  now drives the filter from the envelopes, pitch, cutoff and control ports and checks the words
  every pass from 17 and the samples from 2496: 19 of 19; seven spoils and three negative
  controls seen failing.

Not modelled: the PEy terms that are 0 in every capture. Not ported: the control block's PEx
half (`DM(0xC23BB)`, the oscillator shape control), the routine after the filter (`0x126ED6`),
and which CC writes the cutoff base word `DM(0xC1CEB)`.
