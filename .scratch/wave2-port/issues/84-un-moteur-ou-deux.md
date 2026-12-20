# 84: One engine or two: how the Wave 2 voice shares the SYNTH section

Type: grilling
Status: resolved
Blocked by: none

## Question

The plugin's SYNTH section plays the Stage 4 ANALOG voice (`source/synth/analog_voice.h`), with
the Stage 4 oscillator stages (`oscillator.h`). Wave 2 pieces are already grafted into it: the
envelopes (`w2::AdEnv`, `w2::AdsrEnv`), the sample filter (`w2::SampleFilter`, ticket 75), the
wheel targets (`w2_wheel.h`) and the velocity curve as key byte (ticket 79).

The Wave 2 oscillator (`w2::Oscillator`, `w2_osc.h`: saw, sine, triangle, dual mode, wave
tables of ticket 83) is ported and held to its goldens, but plays only in tests. Dual (ticket
80) and WAVE TABLES (ticket 83) are inaudible until it plays in a voice.

Decide how the Wave 2 voice reaches the plugin:

- one engine: the ANALOG voice keeps growing Wave 2 options, the Wave 2 oscillator being one
  more oscillator stage beside the Stage 4's;
- two engines: a separate Wave 2 voice (oscillator, envelopes, filter, out stages all `w2::`)
  chosen per layer, beside the Stage 4 ANALOG voice;

and what follows: which panel mode or control picks it, what a Stage program import does, what
happens to the Wave 2 pieces already grafted into the ANALOG voice.

## Answer

Decided with the user, 2026-12-13 (grilling in the parent session). This supersedes the
"second engine" entry of commit 69c74f1 on `claude/epic-easley-3ba9e7`, never merged: asked with
both choices side by side, the user chose one engine.

- **One engine.** The Wave 2 oscillator (`w2::Oscillator`) becomes an oscillator stage of the
  Stage 4 ANALOG voice. Filter, envelopes, output, unison and the rest of the voice are shared.
  Each stage stays held to its own goldens. No golden covers the chain "Wave 2 oscillator into
  the Stage 4 filter": the hybrid is accepted, as the plugin already is one. Rejected: a separate
  Wave 2 voice (a second voice pool, a second import path, envelopes and sample filter twice,
  and no existing program to fill it).
- **Selection.** OSC TYPE gains a fourth type, `W2` (`ANALOG / WAVE / FM / W2`); CAT and WAVE
  stay positions read in its context through `selectedWave`.
- **Routines.** Under `W2`: category 1 = SAW, the only wave where dual is held to a golden
  (ticket 80); category 2 = WAVE TABLE, 55 positions (ticket 83). The Wave 2 sine and triangle
  stay out: ANALOG has them.
- **Pitch.** One pitch, the voice's (note, octave, tune, oscillator envelope, LFO, wheel),
  converted into the Wave 2 pitch increment at the stage's input, with a test of the conversion
  against `w2::Pitch` on the golden's notes. No second set of pitch modulators.
- **Import.** A Stage 4 program never selects `W2`; it exists through the panel and host
  parameters only. Wave 2 native programs stay off this map.
- **DUAL.** A page 2 of the WAVEFORM cap (`synth.w2.osc`, through `kDialPages`) with a DUAL dial
  0..3, plus a host parameter; ignored outside `W2` SAW, where the display shows "—".
- **Table position.** OSC CTRL drives the position under `W2` WAVE TABLE, and the Stage 4
  modulations of OSC CTRL (oscillator envelope, LFO, wheel) follow it. The ARM's scaling from
  OSC CTRL to OscPos is read in the firmware first (ticket 85); without it, no wiring.
  **Settled by ticket 85:** the Wave 2 has no table position. OSC CTRL (CC 38) writes only
  `DM(0xC1CF0)`, which the wave table routine never reads, and the 55 tables are picked as
  waves. So under `W2` WAVE TABLE, OSC CTRL and its modulations do nothing, as on the hardware;
  the WAVE dial picks the table.
- **Channels.** One stage instance per plugin voice, as ported for channel 0, once a `w2_osc`
  oracle case on another channel is equal to the byte (ticket 86).
- Defaults recorded without a question: the `W2` stage replaces the Stage 4 oscillator's output
  only; OSC CTRL does nothing under `W2` SAW.
