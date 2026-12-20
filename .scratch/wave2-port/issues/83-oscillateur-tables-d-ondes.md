# 83 The WAVE TABLES oscillator, ported

Type: port
Status: resolved (2026-12-13)
Blocked by: 81

Ticket 81 found the Wave 2's wave tables in the ARM image the user has (55 records at
`0xC01E12E4`), uploaded to the voice core on selection and played by the routine `0x12406F`
(wave2-firmware.md 2.2.76). There is no table position to port: `OscPos` is only the packed
selection.

## Scope

- Read the 55 records at run time from the user's Wave 2 OS image (never commit their data),
  as the plugin reads `.npno` from `content/piano`: name, directory (128 keys x 4 words), samples.
- Port `0x12406F..0x1241F4` in C++ in its order of operations: the pitch clip at 0.5, the key
  entry, the 8-tap interpolation with the 512-phase table at `0x96310`, the three filter
  sections at `0x96000`.
- First find where the ARM takes the two coefficient tables from (they arrive in the boot's
  words), so the port reads them from the same image instead of from a capture.

## Done when

- `tools/wave2/w2_wavetable.py` goldens for at least three waves and three notes (one low key,
  which reads the first stretch, where `w2_ports.pairs` loses words) and the C++ routine equal
  to them at every pass.
- A spoil seen failing: the wrong record, the wrong key entry.
- The open points of 2.2.76 that touch the sound (the octave of the Church golden, the third and
  fourth directory words, Osc Ctrl in bank 2) answered or listed as ASSUMED in the header.

## Answer

Ported (wave2-firmware.md 2.2.78). `w2::WaveTableImage` (`source/synth/w2_wavetable.h`) reads the
55 records and the interpolation table from `content/wave2/bank0_CODE.bin`; the interpolation table
is the image's 4096 words at `0xC03AE9DC`, scaled and shifted as the ARM does (run: 4079 boot words
equal, 17 lost by `w2_ports.pairs`). The biquad coefficients are the voice image's own five words at
`0x96000`, transcribed. `w2::Oscillator::Routine::WaveTable` equals the oracle on 9 of 9 cases (waves
5, 24, 46 x notes 36, 60, 96; 703 passes; increments, phases, samples, filter state), ctest
`w2_wavetable`. Spoils: next record 9 of 9 differ, key entry below 6 of 9, the capture's
interpolation table 9 of 9.

- Octave: the routine plays the pitch increment every oscillator reads; not a table matter.
- Directory words 2 and 3: not read (run). Osc Ctrl: no shape word read (listing).
- ASSUMED: `DM(-16, I1)` = 0; samples 0 before the first key on; no read past a record.
- Left: wiring to the panel (OscPos bank 2) and the Stage import.

**Corrected by ticket 90 (2026-12-16).** The samples are signed: the oracle's zero-extended 16-bit
loads are its own, the hardware sign-extends (wave2-firmware.md 2.2.80).
