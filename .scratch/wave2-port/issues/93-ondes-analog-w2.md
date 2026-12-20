# 93 W2 ANALOG: the bank 0 waves in the SYNTH section

Type: task
Status: resolved (2026-12-19)
Blocked by: 88, 90, 92

Ticket 92's census: of the 948 layers the first three lit slots of the 400 corpus programs give, 554
load silent and named, mostly Analog (bank 0) waves other than the saw. `w2_osc.h` already ports the
routines of bank 0 waves 0..40 (tickets 31..63), each held to the ARM's words in `tests/w2_osc_test.cpp`.

## What to build

- For each bank 0 wave: its routine, and every word its wave object writes that the routine reads.
  A word not known is listed open below; no value invented.
- W2's CAT list names each wave that has a routine and all its words; `processW2` plays it with them.
- `Wave2Import.h`: bank 0 wave N onto that position; silent and named where there is no stage still
  (and FM, bank 1: routine 0x123B22 not read).

## Acceptance criteria

- [x] Each listed wave's words equal the ARM's run (the goldens' `waveN,default` overrides), by test.
- [x] Through the voice, each listed wave's output before the filter equals `w2::Oscillator` with the
      same routine and words (as ticket 88 for SAW), with a calibration that fails.
- [x] The corpus census says how many of the 554 now sound; each new check seen red once.

## The words, per wave

From the goldens (`docs/research/data/wave2/osc.json`, case `waveN,default`: the core-1 words a bank 0
wave N panel edit writes that differ from the boot's, ARM run) and, for waves 11, 12 and 32, the edit
run of wave2-firmware.md 2.2.40. Channel 0's words only.

Every routine below also reads the pitch increment, the ratios `DM(0xC1D8A..)`, the mix
`DM(0xC1D9A..)` and the output gain `DM(0xC1DBA..)` (boot values unless listed). "Shape" is the shape
word `DM(0xC23CB)` / `DM(0xC23BB)` the control block makes from OSC CTRL (CC 38, `DM(0xC1CF0)`).

| wave | routine | words the edit writes besides the routine word | reads shape |
|---|---|---|---|
| 0 | `0x120B1D` Sine | key-on reset `DM(0xC20AA..AB)` = 1 (and the envelopes' start flags `DM(0xC20BA..BB)`, not an oscillator word) | no |
| 1 | `0x120FB5` Triangle | none | no |
| 2 | `0x12142D` Saw | none (DUAL: `w2::dualRecord`, ticket 89) | no |
| 3, 4, 5 | `0x1216B0` Pulse | width `DM(0xC1D46)` `0x40000000` / `0x2AAAAAC0` / `0x0CCCCCD0`; out 0.175 / 0.2 / (0.25) | no |
| 6, 11, 12, 32 | `0x1249A2` silent | none | - |
| 7 | `0x121105` Parabolic | none | yes |
| 8 | `0x1214CF` SawPair | none | yes |
| 9 | `0x1215CC` ShapedPulse | none | yes |
| 10 | `0x122B5E` SqueezedSine | none | yes |
| 13..17 | `0x12176B` SawTrio | multiples `DM(0xC1D32..34)` (1, 2, 0.1) (1, 2, 0.5) (1, 1.5, 0.1) (1, 3, 0.1) (1, 3, 0.5); ratios `DM(0xC1D8C..8F)`; mix weights; out 0.17678 or 0.14434 | yes |
| 18 | `0x121884` SawEnsemble | the eight ratio pairs `DM(0xC1D8A..99)`, every mix weight 0.70711, out 0.088388 | yes |
| 19, 20, 21 | `0x121E16`, `0x121F96`, `0x1222EB` | none | yes |
| 22, 23, 24 | `0x122515` SyncPulse | width `0x40000000` / `0x55555580` / `0x73333300`; out 0.175 / 0.2 / (0.25) | yes |
| 25..31 | `0x123277`, `0x123535`, `0x1238A2`, `0x1227D8`, `0x122998`, `0x122CE0`, `0x122E82` | none | yes |
| 33..37 | `0x123036`, `0x120BF8`, `0x120D87`, `0x121290`, `0x121CD0` | none | yes |
| 38, 39 | `0x121AEF` white, `0x121B47` pink noise | none (the LCG state, the pink rows: image values) | no |
| 40 | `0x1219B4` SquareEnsemble | wave 18's ratios and mix, out 0.066154 | yes |
| 41, 42, 44 | `0x1241F5` (types 20, 21, 22) | not captured | - |
| 43 | `0x121C68` (type 44) | not captured | - |
| 45..60 | `0x1249AE..0x124A92` (types 50..65) | not captured | - |

Words open (not invented, not played):

- The second shape word `DM(0xC23CD..CE)` and the term `DM(0xC2A26)`: what the osc envelope and the
  LFO write on the Wave 2 (ticket 85 saw them reach the control words); 0 in every capture, 0 here.
- Whether an edit rewrites the words equal to the boot's: the goldens list differences from the boot,
  so a wave reached from another may keep that wave's words (2.2.31 shows wave 5 writing its gain
  back to 0.25, which says at least the gain is rewritten).
- The names of waves 6..37 and 40: the image's list (`0xC01A9A94`) is not in the waves' order past 5
  and the pool pointing at it (`0xC0017B54..`) is not a table.

## Answer

`source/synth/w2_bank0.h`: `w2::OscWords` (routine, record, width, multiples, key-on reset; `set` takes
one word of the edit, `applyTo` sets an oscillator) and `w2::bank0Wave`, the table of channel 0's words
of waves 0..40 above. `tests/w2_osc_test.cpp` now decodes the goldens through `OscWords::set` (one
decoder, no copy) and checks that `bank0Wave(N)` is the `waveN,default` words and not wave N + 1's
(38 waves with a golden, 0 wrong) and that every wave's routine is the catalog's (`w2_routine.h`,
41 of 41). Seen red: wave 4's width one unit off and wave 35's routine swapped for 36's (2 wrong,
40 of 41).

OSC TYPE `W2` CAT 0 is ANALOG: `kW2Analog`, the 37 waves 0..40 that have a routine other than the
silence, in the Wave 2's order; the saw at position 2 (`kW2Saw`). `analog_section` checks the list is
exactly the table's non-silent waves (seen red with wave 41 added). `processW2` applies the wave's words
each call (DUAL's record on the saw only) and feeds each lane's `w2::Control` from OSC CTRL:
`Control::baseWord(127 k)` is the ARM's CC 38 operation (ticket 85), 5 of 5 run words, seen red with
65535 for 65536 (4 of 5 off). The control block runs every call on every lane and is not reset by a
note, as the firmware's runs from the boot.

- Through the voice (`analog_section`): every one of the 37 waves, four lanes (one tuned, one retaken
  by a new note at call 300), the next wave taken at call 300 on held notes, OSC CTRL moving every
  call, its envelope and LFO moving (which reach nothing), DUAL at 3: 0 words off both channels
  against a fresh `w2::Oscillator` under `bank0Wave`'s words with its own `w2::Control`. Calibrations:
  the next wave's words (at least 19060 off), OSC CTRL left out (31 waves move: all but 0..4 and 38,
  whose pair of waves reads no shape), wave 13 without its key on (19180). Seen red: the voice not
  feeding the shape word (556362 words off).
- Through the plugin (`panel_audio`): wave 9 plays and OSC CTRL moves it.
- Display: `W2 / ANALOG / Saw`; Sine, Triangle, Saw, Square, Pulse 33, Pulse 10, White Noise, Pink Noise
  by the image's names, the others `Wave N`.
- Import: bank 0 wave N goes to its ANALOG position; 6, 11, 12, 32 load silent named "the firmware's
  silent routine", 41..60 "not ported".

Census of the first three lit slots (948 layers), `wave2_import`: 240 samples, **545 W2 ANALOG** (98
before), 56 W2 WAVE TABLE, **107 silent** (554 before): 447 of the 554 now sound. The 107: 97 FM
(bank 1, routine `0x123B22` not read) and 10 Analog waves 41 (4), 42 (4), 43 (2), whose routines
`0x1241F5` / `0x121C68` are not ported. Seen red: the old counts (98, 554) against the new import.

A project saved on W2 CAT 0 before this ticket played the saw whatever its WAVE; it now plays the
ANALOG wave at that WAVE (WAVE 0: Sine). W2 is not in master yet.

## Comments
