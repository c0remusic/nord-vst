# 96 W2 FM: bank 1

Type: task
Status: done (2026-12-20)
Blocked by: 93, 95

After tickets 94 and 95 the corpus's 97 silent played layers are all FM (bank 1), on 64 distinct
waves of the bank's 640 (`kLastWave[1]` = 0x27F). This ticket makes them sound: routine, its
per-wave words, a W2 category, bank 1 in the import.

## What is known

- **Routines.** Catalog type 0x2D, by variant (`kOscVariantRoutine`): `0x123B22` (variants 0, 4)
  and `0x123DF8` (1..3). Listing sizes: `0x123B22..0x123DF7` 726 words, `0x123DF8..0x12406E` 631
  words; SIMD on both lanes, polynomial sine cores (constants `0x3F30F34B`, `0x3E6BEF0F`,
  `0x400AE2EB`, `0x3F7FBE77`), a `DO` loop of two passes over four phases, phases kept at
  `DM(-15..-9, I2)`.
- **Per-wave words (2.2.76).** Three rows of 129 words the ARM writes per wave at
  `DM(0xE2336..0xE24B8)`, read through the top 7 bits of the pitch word `DM(0xC23A3)`: per-key
  coefficients, not samples. How the ARM computes them is not read.

## What to build, in order

1. ARM run: each FM wave's selection, every core-1 word against the boot's (as
   `tools/wave2/w2_ensemble.py` does for bank 0): which waves take which variant, and the three rows.
   Decide from the run whether the rows are copied from an image table (then read the table, as
   `w2::WaveTableImage` does) or computed (then capture the 64 corpus waves, or port the ARM code).
2. The listing of both routines, then goldens in the oracle (`w2_osc.py`'s pattern, the rows fed
   as overrides), and the port into `w2_osc.h`, held word for word with controls.
3. A W2 category FM after WAVE TABLE (the Wave 2's order: Analog, Wave Tables, FM, Samples), its
   names, and bank 1 mapped in `Wave2Import.h`; the census in `tests/wave2_import_test.cpp`.

## Why it is not in ticket 95's session

Two routines of 1357 words between them, plus a per-wave word source the ARM has not been read for.
That is three tickets' work at the pace of 93..95, not one session's end. Nothing here is a wall:
every step above has a known method.

## Progress (2026-12-19)

- Step 1: `tools/wave2/w2_fm_words.py` captures every wave's words (a hook on the translator
  carries waves past 127). The rows and words differ per wave (row 2 is the same on the waves
  seen). Whether the ARM copies or computes them is not read: the capture is the source.
- Step 2 done: both routines ported (`Routine::Fm`, `Routine::FmChain`), plus the key on's four
  phase words and offsets and `DM(0xC1B42)`'s key offset (wave2-firmware.md 2.2.83). ctest
  `w2_osc` 1304 of 1304, six controls seen failing. The voice feeds the pitch sum and drops the
  offset under FM.
- Open then: the words of all 640 waves in the plugin, the category, bank 1 in the import, the census.

## Done (2026-12-20)

- The user's choice: ten categories, one per object of the bank. The full run (wave2-firmware.md
  2.2.84) shows each object holds a Stage 4 FM type's waves: A..E Harmonic 25 (the partials), A..E
  Inharm 61 (the semitones), checked on the ratio word; the places past them repeat the last. So the
  categories list 25 and 61 waves, laid as the FM type's: CAT 12 positions, WAVE stays at 61 (not
  64 as first planned). A state stores CAT's index: a saved project reloads on its waves
  (panel_params); a host's CAT automation, normalised, moves.
- `content/wave2/fm_words.bin` from `w2_fm_words.py --content`, read by `w2::FmBank`
  (`w2_bank1.h`); W2 FM is silent without it, and the display says so.
- Bank 1 in `Wave2Import.h`; census: 555 W2 ANALOG, 56 WAVE TABLE, 97 W2 FM, 0 silent.
- Goldens on one wave of each object (13, 77, 141, 205, 269, 357, 421, 485, 549, 613): ctest
  `w2_osc` 1324 of 1324; the file held to the goldens and the ratio laws; W2 FM through the voice
  word for word (`analog_section`).
- Settled 2026-12-22 (wave2-firmware.md 2.2.85, `tools/wave2/w2_browse.py`): the ARM's sound list
  gives each object its letter, as listed here, and its waves their names, "Partial 0.5" .. "Partial 24"
  and "Pitch -12" .. "Pitch 48". No code change.
- Still open: FIX BY 26 past its range.
