# 23: REVERB colour words on the CHORALE types

**What to build:** DARK and BRIGHT on STAGE CHORALE, HALL CHORALE and CATH CHORALE (`kRvbType` 7, 9, 11) change the reverb the way the firmware's colour handler does. Today they also rewrite six tap words of the multi-tap routine with values from another frame.

**Blocked by:** none

**Status:** done (2026-12-04)

- [x] Where the six tap words of the CHORALE colours come from, tagged VERIFIED / INFERRED: absolute words, or deltas against the type's own tap block
- [x] `setColor` on 7, 9 and 11 writes no tap word (the six are not the colour's), and the result is held to the sharc-fx oracle on the same words
- [x] The colour tails of 7, 9 and 11 re-measured; the rows of `fx_reverb_test` that come from nd-matrix-1 (7 DARK 1.349 s, 11 BRIGHT 1.306 s) re-read against them
- [x] Every check seen failing on a known-bad input; suites green

## Evidence (ticket 22's research, 2026-12-04, scratchpad `t21s/`)

**The six words.** nd-matrix-1's colour capture (`docs/research/data/fx-reverb-colors.csv`, `tools/fx_rvb_color_capture.py`, synth unit L6) gives types 7, 9 and 11, both colours, six PM-table words besides the coefficients:

| address | colour word | the harness's own colour 0 word | the port's type 7 word |
|---|---|---|---|
| `0x9438E` | `0xBFFFFFBC` | `0xBFFFFFF0` | `0xC0001452` |
| `0x94390` | `0x40000046` | `0x40000012` | `0xFFFFFEC8` |
| `0x94391` | `0xBFFFFFBA` | `0xBFFFFFEE` | `0x00000138` |
| `0x9439F` | `0xBFFFFFBC` | `0xBFFFFFF0` | `0xC00014E4` |
| `0x943A1` | `0x40000046` | `0x40000012` | `0xFFFFFEA8` |
| `0x943A2` | `0xBFFFFFBA` | `0xBFFFFFEE` | `0x00000158` |

- That harness writes a saturated tap block for every type (VERIFIED, `fx-rvb-stage-capture.csv`: types 2, 6 and 7 get the same block from the same writer pcs; `fx-reverb-colors.md` s3 says so too). The colour words differ from that block's by -0x34, +0x34 and -0x34 (VERIFIED, the table).
- The port's tap blocks are the other capture's real ones (`fx-type-words.csv`, synth). `ReverbMulti::setColor` writes the six colour words over them as absolute words (VERIFIED, `source/fx/rvbm.h`). So DARK and BRIGHT on 7, 9 and 11 mix two frames.
- Reading: the colour moves these words by ±0x34 against the type's own block. INFERRED from the differences above; the ARM code that adds them is not traced. Types 2..6, 8 and 10 have no table words in their colours.

**What it does (oracle, sharc-fx on core 2 row 0, impulse at amount 127, 24 000 calls, fs 43 402.34 Hz; the port's words, colour applied as `setColor` does):**

| case | first wet | T60 | EDT | energy | peak |
|---|---|---|---|---|---|
| 7 | 112 ms | 1.05 s | 2.04 s | -14.2 dB | 6.8e-3 |
| 7 DARK | 112 ms | 1.41 s | 4.31 s | -18.3 dB | 1.15e-2 |
| 7 BRIGHT | 112 ms | 1.48 s | 4.10 s | -14.5 dB | 3.33e-2 |
| 8 DARK (no table words) | 199 ms | 1.34 s | 2.84 s | -17.3 dB | 3.7e-3 |
| 9 DARK | 199 ms | 1.45 s | 3.74 s | -18.7 dB | 1.50e-2 |
| 11 DARK | **0.6 ms** | 1.38 s | 5.15 s | -18.0 dB | 2.41e-2 |

- 11 DARK has wet output 0.6 ms after the impulse, where every other case starts after 112 ms or more.
- With a colour on, the CHORALE types' EDT runs 3.7 to 5.2 s, against 2.0 s (type 7) and 2.8 s (8 DARK, whose colour has no table words).
- Both are consistent with modifier pairs that no longer cancel; that this is the cause is INFERRED.

Type 6 (ticket 22) carries type 7's tap block with its own colour words, which touch no tap word. If the six words turn out to be real moves of the taps, type 6's colours may need the same moves, since its tap block is type 7's: decide both together.

nd-matrix-1's measured tails of these rows (7 DARK 1.349 s, 11 BRIGHT 1.306 s, `tests_fw_rvbm_color.rs`) were measured on the same mixed words. `fx_reverb_test` holds the port to them, so those rows pin the mix, not the firmware.

## Trace (2026-12-04, scratchpad `t21s/`: `colortrace.py`, `seqtrace.py`, `tapsweep.py`)

The answer is neither absolute nor delta: the six words are not the colour's.

- **Who writes them.** The tap builder `0xC020FECC` writes them (stores at `0xC02119D0`, `0xC0211A40`, `0xC0211A78`, `0xC0211610`, `0xC0211680`, `0xC02116B8`). Its only caller is `0xC0211F68` (`bl` at `0xC0212038`). VERIFIED (listing).
- **What they depend on.** Positions `fp` and `r6` derive from `r5 = [sp+8] + 4 - f2i(obj+0x24 x 0.001 x 43 402.34)` (`0xC020FF28` .. `0xC020FFBC`; constants at `0xC0210ED4` .. `0xC0210EE0`). `r3` does not. So `obj+0x24` (ms) moves `0x9438E`, `0x94390`, `0x94391` and their list B twins, and nothing else of the block. VERIFIED (listing).
- **Where `obj+0x24` comes from.** The caller indexes a 30-entry table of 40-byte records at `0xC0560EFC` (BSS, filled at boot), entry `6 x obj[8] + 2 x obj[0x50] + obj[0x58]` (`0xC0211F6C` .. `0xC021202C`): room, colour, CHORALE. It copies entry `+0x1C` to `obj+0x24` at `0xC0212164`, **after** the builder's call at `0xC0212038`. VERIFIED (listing).
- **The entry values** (table dumped from the booted harness). `+0x1C` is 0.8 ms on every non-CHORALE entry and 3.2 ms on every CHORALE entry of STAGE, HALL and CATH, whatever the colour. The colour selects `+0xC` (30, 10 or 80). VERIFIED (run).
- **So the builder reads the offset of the build before.** Harness runs, the six words of the last edit:

  | sequence | `obj+0x24` seen | six words |
  |---|---|---|
  | type 3, type 7 | 0.8 | not moved |
  | type 9, type 7 (Normal) | 3.2 | moved |
  | type 3, type 7, DARK, Normal | 3.2 | moved |
  | type 7, type 6 | 3.2 | moved |
  | type 3, type 8, DARK | 0.8 | not moved |
  | type 9, type 8 | 3.2 | moved |

  VERIFIED (run). The colour capture's ±0x34 is 2.4 ms more offset (104 samples, halved): its DARK and BRIGHT rows were built after type 7's colour 0 had stored 3.2 ms.
- **Type 6.** Its own colours touch no tap word, and its entry is 0.8 ms. Type 6 after a CHORALE type gets the moved words like any other type. VERIFIED (run).
- **Not reproduced.** The harness's whole tap block stays saturated even with `obj+0x38` forced (`tapsweep.py`), so the builder reads more state than the harness holds. Where the committed real tap blocks (`fx-type-words.csv`, synth rows) come from is still unknown, and so is which offset they carry. Types 8 to 11 share one block there, although HALL and CATH have different table entries.

## Options measured (oracle, 24 000 calls, impulse at 127)

`k`: the colour without the six words. `m`: the six words moved by ±0x34 from the type's own (the 3.2 ms offset), with or without colour.

| case | T60 | EDT | energy | peak |
|---|---|---|---|---|
| 7 / 7m | 1.05 / 1.04 s | 2.04 / 2.03 s | -14.2 / -14.3 dB | 6.8e-3 / 6.3e-3 |
| 7 DARK: as before / k / m | 1.41 / 1.01 / 1.03 | 4.31 / 2.11 / 2.09 | -18.3 / -17.0 / -17.0 | 1.15e-2 / 3.4e-3 / 3.7e-3 |
| 7 BRIGHT: as before / k / m | 1.48 / 1.05 / 1.04 | 4.10 / 2.02 / 2.02 | -14.5 / -13.3 / -13.3 | 3.3e-2 / 8.5e-3 / 7.4e-3 |
| 9 DARK: as before / k / m | 1.45 / 1.32 / 1.36 | 3.74 / 2.91 / 2.81 | -18.7 / -17.4 / -17.4 | 1.5e-2 / 3.9e-3 / 4.2e-3 |
| 11 DARK: as before / k / m | 1.38 / 1.33 / 1.33 | 5.15 / 3.02 / 2.89 | -18.0 / -17.3 / -17.2 | 2.4e-2 / 3.5e-3 / 4.1e-3 |

With `k` or `m` the CHORALE colours behave like 8 DARK (EDT 2.8 s, no table words), and first wet output at 0.6 ms on 11 DARK goes away. `k` and `m` differ by under 0.04 s of T60 and 0.13 s of EDT.

## Built (2026-12-04, option k)

- **`ReverbMulti::setColor`** (`source/fx/rvbm.h`) no longer writes a delta word in the tap block `0x94384 .. 0x943AD` (`tapWord`). The comment holds the trace with its addresses. The words of `reverb_words.h` are unchanged, so nd-matrix-1's colour fingerprint still holds.
- **Oracle golden.** `tools/ndm1_reverb_type6_oracle.py` also writes `tests/golden/reverb_colors.h`: for 7, 9 and 11, DARK and BRIGHT, the first call with output, 600 calls of wet output and the T60 of the oracle run on the colour as `setColor` applies it. 600 calls, because the written tap words first show 314 calls after the first wet call (type 7).
- **Tests** (`fx_reverb_test`). Each line passes, and fails on its known-bad input:
  - **Wet closeness**, six lines: worst error 2.4e-7 .. 2.7e-4 of the oracle's peak, under 2e-2. With the delta's tap words written (the old `setColor`): 0.96 to 1.0. VERIFIED.
  - **Tails.** nd-matrix-1's rows 7 DARK 1.349 s and 11 BRIGHT 1.306 s were measured with the six words written. They are replaced by the oracle's T60 of the six cases: 7 0.999 / 0.990 s, 9 1.332 / 1.313 s, 11 1.349 / 1.327 s. The port is within 3 % of each, and each fails with the farthest row's words.
  - **Golden freshness**, six lines: the hash of the words the oracle ran equals `reverb_words.h`'s, as `setColor` applies them. One bit flipped makes it differ.
  - **The unit against nd-matrix-1's stages.** Two cases write the six words there (7 BRIGHT -> DARK, 11 DARK -> DARK). They are no longer held word for word, and the test prints that. The other six still are. A new property check stands in for them. On STAGE, HALL and CATH with CHORALE, BRIGHT switched to DARK in place gives the same output, bit for bit, as DARK built directly. It fails with BRIGHT kept.
  - **The rule itself.** With `setColor` reverted to write the tap words, the six wet lines fail (0.96 to 1.0) and four of the six tails do too.
  - Suites: build-tests 36/36, plugin build 40/40 (JUCE from `C:/dev/misc/juce-9.0.6`, no download).
- **Programs whose sound changes** (played synth layers, REVERB on, colour not Normal; type 6 does not change):
  - Rev K: 45 layers in 26 programs (7: 6, 9: 26, 11: 13).
  - Rev H: 51 layers in 28 programs (7: 8, 9: 28, 11: 15).
  - For example Intense Score, Arctic Choir Whl, Big Analog Pluck, Andromeda, Felt Clouds, Slow Octaves.
- **Left open:** whether CHORALE types on the hardware carry the 3.2 ms offset (option `m`). It depends on what was built before, for example the previous program's reverb, and on the committed blocks' unknown offset.

## Comments
