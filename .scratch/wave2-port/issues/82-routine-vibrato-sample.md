# 82 The sample vibrato DSP routine

Type: research
Status: resolved
Blocked by: 78

The oracle itself exists: `tools/wave2/w2_oracle.py` boots the voice core in nd-matrix-1's
`sharc-org`, and the ARM's words replayed as message lines play a note (tickets 03 to 05, 74).
What inventory 24's step 3 still lacks is per function: an input the oracle does not yet model,
or a word nobody has read. This is one of the five tickets cut from that step on the user's
choice "Oracle SHARC Wave 2" (2026-12-12): 78 stream door, 79 key word, 80 dual oscillator,
81 wavetable, 82 sample vibrato.

## Question

Ticket 76 found the ARM's sample vibrato posts (messages `0x32..0x50`, banks 3 and 4 with
`SmpVibState` set) and their words (the 129-word table `DM(0xC3864..)`, `DM(0xC20BC..C4)`);
ticket 77 found that `sty` 7 does not feed them, so where their values come from on the hardware
is open. Which routine reads these words, and what does it do to a voice playing a sample?

## Done when

- The reading routine (listing + trace) with the ids set through the ARM's words.
- Oracle output with the vibrato on and off on a fed sample (ticket 78's door), kept as a golden
  candidate.
- A statement of whether a factory sound can turn it on at all, since no control and no `sty`
  byte sets `SmpVibState`.

## Answer

Detail: `docs/research/wave2-firmware.md` 2.2.75 (2026-12-13; ARM words
`tools/wave2/w2_smpvib_words.py --vib-words` into `data/wave2/smpvib-core1-words.txt`, oracle
`tools/wave2/w2_smpvib.py` into `data/wave2/smpvib-oracle.json`).

- **The reading routine (listing + trace).** A block of the sample voice routine,
  `0x12444C..0x1245E2`, between the interpolator and the sample filter. The channel record
  `0xC1D52 + 0x16 ch` points at the per-note table (`0xC38A4` = the centre of ticket 76's
  `DM(0xC3864..0xC38E4)`, channel 0). Per pass, per voice: a noise drift, a sine LFO of depth
  `DM(0xC20BC)` with a fade-in, then the table word of the voice's note (index = note - 60 around
  the centre). Its low byte times the LFO is the **pitch** modulation `m`, stored where the next
  pass's stream request `2 (s + s m)` reads it (ticket 78); byte 1 drives a gain, the top half a
  smoothing of the samples (amp and filter, INFERRED), then a packed delay line (resonator,
  INFERRED). Trace at pass 2900, note 60: table word `0x78`, `m = 0x0F000000 * FIX(LFO)` to the bit.
- **The ids through the ARM's words (run).** With `kVibratoMode` (CC 51) on, `SmpVibState` = 1
  writes the LFO depth `DM(0xC20BC)` = 0.992; with the mode off it writes 0. `SmpVibPitchModEnable`
  and `SmpVibPitchModC4` = 127 fill the table's low byte as a tent: 0 at note 36 (C2), `0x78` at
  note 60 (C4), 0 at note 96 (C7). CC 15 carries parameter `0x5B`; no fourth carrier was found.
- **Oracle output (run, golden candidate).** Six cases, vibrato off / on at notes 48, 60, 72,
  8000 passes, a noise fed to voice 0. Off: the request word is constant. On: constant for 2170
  passes (0.10 s) after the key on, then a 5.4 Hz vibrato (rates corrected by 2.2.79) still growing at
  the end, +44 / -59 cents at note 60, half that at 48, two thirds at 72 (the table bytes). The filter-entry samples
  are identical in all cases: the pitch vibrato acts on the stream's read rate only. `--check`
  reruns them; a golden with one word flipped fails.
- **Can a factory sound turn it on? Not decidable here (inferred).** `SmpVibState` is a stored
  program field with no control, no CC and no `sty` byte, and it needs the panel vibrato on too.
  Only a stored Wave 2 program could set it, and none is at hand.

## No port ticket yet

Nothing the plugin plays can set these ids: no control, no CC, no `sty` byte, no Wave 2 program in
`content/programs`. A port would run silent. The pitch path is short enough to port once a
source of the ids exists (the table formula of the ARM, the LFO and the request multiplier).

## Not done

- The amp, filter, resonator and fluctuation paths on a run (each needs its ids carried, three at
  most per run with the carriers found).
- The second per-note table `DM(0xE2F02..0xE2F82)` (`0x0002000A` each), the rate override
  `SmpVibRate` (`0xD7`) through `DM(0xC20BD)`, the delay per vibrato mode, C2 and C7 set with C4.
