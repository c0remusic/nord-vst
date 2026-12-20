# 94 W2 ANALOG: bank 0 waves 41 to 44

Type: task
Status: resolved (2026-12-19)
Blocked by: 83, 93

Ticket 93 left 10 layers of the corpus silent on bank 0 waves 41 (4), 42 (4) and 43 (2): the
routines `0x1241F5` (catalog types 20, 21, 22: waves 41, 42, 44) and `0x121C68` (type 44: wave 43)
were not ported and their edits' words never captured.

## What to build

- The words each edit writes (ARM run), the two routines (listing), goldens in the oracle.
- Port both into `w2_osc.h`, held word for word; add the waves to `w2_bank0.h`, W2 ANALOG and the import.

## Acceptance criteria

- [x] Each wave's words are the ARM's run (`w2_bank0.h`, held by ctest `w2_osc` / `w2_ensemble`).
- [x] Each routine equals the oracle at every pass, with controls that fail.
- [x] Through the voice, each wave equals `w2::Oscillator` with its words; the census counts what sounds.

## Answer

**The words (run, `tools/wave2/w2_ensemble.py`'s selection: bank 0 wave N after a note on, every
core-1 word against the boot's).** Waves 41, 42, 44 write the routine word `0x861241F5`, wave 18's
eight ratio pairs `DM(0xC1D8A..0xC1D99)`, every mix weight 0.70711, the output gain 0.125, for
channels 0..2, and upload a wave table record into the voice's directory and data, as a bank 2
selection does: 41 record 8 FullOrganPlus, 42 record 24 SawBright, 44 record 25 SqrBright (every
record word captured as the image's, 0 lost). Wave 43 writes the routine word `0x86121C68` only.

**`0x121C68`, smoothed noise (listing, wave2-firmware.md 2.2.81).** White noise's LCG on the shared
state; each draw through a one-pole low-pass `y += (x - y) * 0.0005` (`DM(-5 + l, I2)`), the sample
`64 y`; white noise's mix. Goldens `wave43,*` (5 cases, `osc.json`): the first run failed at the key
on's pass + 1: the key on routine zeroes `DM(-5, I2)` (`0x1206CC`, run with `--watch`), now in
`noteOn`. 5 of 5; controls: the saw core, the state and smoother unseeded (both fail at pass 2496).

**`0x1241F5`, the table ensemble (listing, 2.2.81).** 0x12406F's table read, 8-tap interpolation,
mix and half-band filter, on four oscillators per lane detuned as wave 18's ensemble:
`s = 0.75 (c' + 2 c'^4)`, `c' = c + 0.06`, c the shape word `DM(0xC23BB)`; increment `(r s + 1 - s) 2p`,
stored as a float, `FIX BY 31`; each oscillator samples its stack phase (`DM(0xC26E2 + 2o + l)`, the
stacked routines' table) after one and two increments. Goldens `ensemble.json` (12 cases: the three
waves at notes 36, 60, 96; wave 42 with OSC CTRL's base at 0.8 and -0.3; wave 44 with it moved at pass
600), ctest `w2_ensemble`: 12 of 12, 703 passes each, every increment, half-rate sample, sample,
filter state, stack phase and the shape word (from `w2::Control`). Controls: the image's next record,
the shape word at 0, the boot's record, oscillator 3 of lane 1 behind: 12 of 12 each. Seen red: the
spread at 0.35 (wave 18's) in place of 0.75, 12 of 12 failed.

**In the plugin.** `w2_bank0.h`: waves 41..44 and `bank0Table`; `OscWords::table`. W2 ANALOG lists 41
waves (41..44 appended: no position moves). `processW2` gives waves 41, 42, 44 their record, silent
without the image, as WAVE TABLE. `analog_section`: 41 waves through the voice, 0 words off; seen red
with the next record (61090 off). `wave2_import`: **555 W2 ANALOG, 97 silent** (545 and 107 before):
the 10 layers sound; the 97 are FM. Seen red: the old counts.

Open, not guessed:
- The waves' display names (the image's name list is not in the waves' order): "Wave 41".. "Wave 44".
- The key on also zeroes `DM(-3..7, I2)` (listing `0x1206CE..0x1206D8`), the half-band filter state
  of the table routines; `w2::Oscillator::noteOn` does not (the goldens bind the voice from silence,
  where it is 0, so no golden tells). The plugin's voice builds a fresh oscillator at each note, so
  nothing plays differently there.

## Comments
