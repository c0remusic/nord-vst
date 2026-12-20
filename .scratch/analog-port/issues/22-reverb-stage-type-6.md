# 22: REVERB STAGE without CHORALE (kRvbType 6)

**What to build:** STAGE without CHORALE (`kRvbType` 6) plays a reverb instead of passing the signal dry. It runs the same multi-tap routine as the other eight types (wrapper `0x120FDB`, core `0x120D8A`, `source/fx/rvbm_steps.h`), fed type 6's own words. STAGE without CHORALE is the most common stored reverb: 380 of 1115 played layers.

**Blocked by:** none

**Status:** done (2026-12-04)

- [x] The user has chosen where type 6's tap block comes from: option A, type 7's tap block with type 6's own other words
- [x] `tools/fx_reverb_import.py` emits type 6 in `kMultiTypes`, `kMultiType` and `kMultiColor`; the "wall" comments in `reverb.h` and `rvbm.h` are rewritten
- [x] An oracle golden for type 6 (sharc-fx: impulse at 127, noise at 63, 3600 calls), checked in `tests/fx_reverb_test.cpp`, and seen failing on a changed word
- [x] A wet-only closeness check against the oracle (impulse), seen failing on a changed word
- [x] Every suite green; /code-review and /simplify before the commit. The panel gate was not run: no panel file changed.

## Phase 1 research (2026-12-04, read-only)

Scratchpad `t21s/`. nd-matrix-1 (`C:\tools\src\nd-matrix-1-fx`) was only read. Its tools were imported with `-B`, and its outputs went to the scratchpad. sharc-fx was built in the scratchpad copy `ndm1/`, and the FX SRAM images were cut there from `ns4_dsp/dsp_image_0_FX.bin`. No product file was changed.

### 1. Are the type 6 words genuine? No, not the tap block.

- **The 39 tap words of the captured block are a harness artifact, not type 6's table.** VERIFIED from nd-matrix-1's own committed capture. Those words are 0x94384..0x9438C (9 words) plus the two PM lists 0x9438D.. and 0x9439E.., minus their two length words. `docs/research/data/fx-rvb-stage-capture.csv` has the same harness and the same unit (L6) apply types 2, 6 and 7 in turn. All three get the same block: `0x80000000, 0x7FFFFFFE, 0x7FFFFFFE, 0xFFFFFFFE ..., 0xBFFFFFF0, 0, 0x40000012, 0xBFFFFFEE ..., 0x38, 0xFFFFFFC8 ...`. Only the length words change (0x106 for type 2, 0x116 for types 6 and 7). The words also come from the same writer pcs (`0xC0211D5C`, `0xC0211D94`, ...). The piano and organ rows of `fx-type-words.csv` hold the same block for every type. And `fx-reverb-colors.md` s3 already says that this harness writes it "for every type". Only one capture, the synth rows of `fx-type-words.csv` (the golden source of types 2..11), carries real tap words. Its origin "was not reproduced" (`fx-reverb-colors.md`), and there is no git history for it (3 squashed commits).
- **The ARM code that computes the block runs for every type, type 6 included.** VERIFIED (capstone listing of bank 0 CODE v1.66).
  - The function at `0xC020FECC` (frame 0x2C4 bytes) builds the whole block as stack locals.
  - It starts from a per-model size factor: `r4 = table[obj+4]`, with table `0xC02BB530` = 0.58, 0.69, 0.78, 0.98, 1.19, 1.29, 1.42.
  - It then runs a chain of soft-float steps: `n = f2i(r4 * K)`, and if `n` exceeds a limit `r6`, `r4 = r6 / n`.
  - Each tap is stored as `bic n, #1` (made even). The next one is `f2i(r4 * K') & ~1 - tap - 2` (e.g. `0xC0210CE0..0xC0210D10`).
  - The writers at `0xC0211998..0xC0211F1C` copy those locals to DM.
  - The committed taps follow the factor: booth : room : stage : hall = 1 : 1.348 : 1.694 : 2.234, and the table gives 0.78/0.58 = 1.345, 0.98/0.58 = 1.690 and 1.29/0.58 = 2.224.
- **Why the harness gets the saturated block:** INFERRED. Tap 0 is `0x80000000`, and tap 1 = `-0x80000000 - 2` = `0x7FFFFFFE`. This fits the formula above with a non-finite scale `r4`, i.e. `f2i` saturating. A unit-object field the harness leaves at zero is the likely cause (`+0x0C`, `+0x24`, `+0x38` feed the scale and the limit). Which field it is was not traced.
- **Type 6's other 25 words are genuine and are type 7's minus CHORALE.** VERIFIED from the words.
  - The coefficients (0xC1A2D.., 0xE0C46..) and the length 0x116 equal type 7's.
  - The 5 words that differ from type 7 (0xC1A79, 0xC1A7C, 0xC1A89, 0xC1A8A, 0xC1A8C) are exactly the 5 words that separate 8 from 9 and 10 from 11. The committed CHORALE pairs differ in nothing else, and their tap blocks are identical.
  - The PREDELAY pairs (2/3, 4/5) instead differ in 18 to 19 tap words.
  - So type 6's true tap block is very likely type 7's committed block: INFERRED (by analogy with 8/9 and 10/11, not captured).

### 2. The routine on type 6's words

Oracle: sharc-fx on core 2 row 0, `oracle6.py`, the setup of nd-matrix-1's `fx_rvbmulti.py golden`. C++: nord-vst's own `rvbm.h`, `rvbm_steps.h` and `rvb_machine.h`, unchanged (`h6.cpp`, which repeats `load()` with chosen words).

- **Harness validity:** VERIFIED.
  - The oracle reproduces the committed goldens of types 2, 4, 5 and 7 hash for hash (`fx-rvbmulti-golden.csv`).
  - The C++ harness reproduces the Rust f32 hashes of type 2 (`kMultiHash[0]`, `[1]`).
  - A changed word (`0x9438E` + 2 on type 2) changes the oracle hash, and puts the C++ output 3.1 % of peak away from the oracle (bar: 2 %).
  - Not every word is sensitive: `0x94384`, `0x9438C` and `0x9439F` + 2 leave the 3600-call output unchanged.
- **Captured words (raw6):** the reverb is **silent**. VERIFIED.
  - Oracle and C++ agree word for word: 0 non-zero output words over 24 000 calls (2.2 s) at amount 127. At amount 63, the dry path only (C++ within 1.5e-8 of the oracle).
  - Cause, from counting the accesses in the C++ machine (`h6c.cpp`): per call, raw6 makes 48 reads and 28 stores outside every memory window. The modifiers near ±2^31 and ±2^30 carry the DAG past one buffer length, and the one-wrap rule cannot bring it back. So the network never writes its lines, reads zero and outputs zero.
  - The stored line pointers c[-22] and c[-13] stay in range. Only the in-call taps escape.
- **Constructed words (fix6 = type 7's words with type 6's 5 non-CHORALE words):** the port follows the oracle, worst 0.0000 % (impulse) and 0.0013 % (noise) of peak. It is not word for word, and neither is any type: the port is the f32 path against the 40-bit oracle, as for the nine ported types.
- **Side note on every ported type:** VERIFIED count, INFERRED meaning. The real tap blocks also leave the windows: types 2 and 7 make 12 reads per call at addresses like `0xC802355C` (line + 0xC0000000). The modifier pairs `0xC0001452`, `0x3FFFECE8` cancel, but the read in between lands outside. Oracle and port both read 0 there, and they agree. What the hardware reads at those addresses is not known.

### 3. Character (oracle impulse, amount 127, 24 000 calls, fs 43 402.34 Hz)

| case | first wet | T60 | EDT | energy | 60-250 / 250-1k / 1-4k / 4-8k / 8-16k Hz (dB of total) |
|---|---|---|---|---|---|
| 2 BOOTH | 78 ms | 0.61 s | 1.08 s | -16.4 dB | -8.1 / -3.9 / -5.0 / -13.6 / -28.3 |
| 4 ROOM | 98 ms | 0.83 s | 1.51 s | -14.6 dB | -8.0 / -3.6 / -5.5 / -14.0 / -30.4 |
| 5 ROOM PREDELAY | 236 ms | 0.81 s | 1.57 s | -14.6 dB | -8.0 / -3.5 / -5.6 / -14.0 / -30.3 |
| 7 STAGE CHORALE | 112 ms | 1.05 s | 2.04 s | -14.2 dB | -9.3 / -4.0 / -4.2 / -12.5 / -27.1 |
| **6 constructed** | 112 ms | **1.03 s** | 2.03 s | -14.2 dB | -9.3 / -4.1 / -4.1 / -12.5 / -27.6 |
| 6 captured | silent | | | | |
| 8 HALL | 199 ms | 1.35 s | 2.86 s | -15.3 dB | -9.7 / -4.3 / -3.9 / -11.5 / -27.7 |

The constructed type 6 is a plausible medium reverb, between ROOM and HALL. It has type 7's tail, level and spectrum (within 0.5 dB per band), with no CHORALE modulation (peak 7.8e-3 against 6.8e-3). The captured words give silence, which is what the plugin does today by passing the signal dry.

### 4. What a port takes

- **Routine:** no change. It is type-generic, and it follows the oracle on the constructed words.
- **Generator** (`tools/fx_reverb_import.py`): nd-matrix-1's `fw_rvbm_words.rs` has no type 6, so the generator would build it: type 7's block, with the 5 non-CHORALE words from `fx-reverb-type6.csv`. For colours, type 6's deltas from `fx-reverb-colors.csv` without the three `0xB2F..` words, which lie outside the windows. They hold no table words.
- **Golden:** oracle rows for the constructed words: impulse `0x186607a335bfe822`, 14548 non-zero, first call 1219; noise `0x49fa8aa1964085cd`, 28800, 0. There is no Rust f32 hash, because nd-matrix-1 has no type 6. The test's "hash equals Rust f32" bar must become the port's own hash (`0xef8d7d2c927720dd` impulse, `0xdd3a66d53ee709ba` noise) plus a closeness check to stored oracle output.
- **The closeness check must be wet-only.** The existing E40 measure (noise at amount 63, last 600 calls) did not catch the changed word above (0.0012 %): the dry noise dominates its peak. The impulse at 127 caught it (3.1 %).
- **Tests:** add type 6 to `checkMultiGolden` and to the tail test. Remove the wall in `reverb.h` (`ReverbMulti::index` then finds 6).

### Options (the user's call)

- **A. Port it as constructed.** Type 7's tap block, with type 6's own non-CHORALE words. It plays at once and sounds like STAGE CHORALE without the movement. The tap block is INFERRED from the 8/9 and 10/11 pattern, not captured: the same "source Nord, not an equivalent" rule, but one inference deep.
- **B. Capture first.** Find the unit field that makes the ARM's tap builder (`0xC020FECC`) saturate in the harness, then capture types 6 and 7 together. If the harness then reproduces the committed type 7 taps word for word, its type 6 block is VERIFIED. This needs nd-matrix-1's ARM harness: `bank0_SRAM.bin` and a settled snapshot, neither of which is on this machine. unicorn and capstone are in the uv cache.
- **C. Port the captured words.** Rejected: silent, and it reads and writes outside the instance.

### Side finding (separate ticket)

The colour deltas of the CHORALE types 7, 9 and 11 carry six PM-table words (`0x9438E`, `0x94390`, `0x94391`, `0x9439F`, `0x943A1`, `0x943A2` = `0xBFFFFFBC`, `0x40000046`, `0xBFFFFFBA`). They were captured in the harness's saturated frame: `0xBFFFFFF0` -0x34, `0x40000012` +0x34. `ReverbMulti::setColor` writes them as absolute words over the real tap block. In the oracle, DARK on type 11 moves the first wet output from 199 ms to 0.6 ms. With a colour on, these types' EDT runs 3.7 to 5.2 s, against 2.0 s (type 7) and 2.9 s (type 8) without one. They are probably deltas (±0x34) to apply to the real words: INFERRED, not checked. Types 2..5, 8 and 10 and type 6 have no table words in their colours.

### Not settled

- Which unit field makes the harness's tap builder saturate, and whether type 6's `obj+4` size index equals type 7's.
- What the hardware reads at the out-of-window addresses (`0xC80xxxxx`) that every multi-tap type touches.

## Built (2026-12-04, option A)

- **Words** (`tools/fx_reverb_import.py` `type6()`, generated `source/fx/reverb_words.h`):
  - Type 6 is type 7's 64 addresses. The 39 tap words (0x94384..0x943AD, without the two length words) are type 7's. The other 25 are type 6's own, from `fx-reverb-type6.csv`.
  - Colours: type 6's own deltas from `fx-reverb-colors.csv`, without the three `0xB2F..` words that lie outside the windows. None of them is a tap word.
  - The generator stops if type 6's addresses are not type 7's, if their length words differ, or if a colour is empty or reaches outside the block.
  - The tap block is tagged INFERRED in the generated comment, with the reason: the 8/9 and 10/11 pairs share their tap blocks word for word.
- **Routine and unit:** no change to the routine. `reverb.h` loses its dry fallback; a `static_assert` checks that every kRvbType from 2 to 11 has multi-tap words. `StageImport.h` no longer notes STAGE without CHORALE as dry.
- **Oracle golden:** `tools/ndm1_reverb_type6_oracle.py` writes `tests/golden/reverb_type6.h`. It runs sharc-fx on core 2 row 0 with the words `reverb_words.h` holds, so the oracle runs what the port plays.
  - Impulse at 127: first call 1219, 14 548 non-zero words, oracle FNV `0x186607a335bfe822`.
  - Noise at 63: first call 0, 28 800 non-zero words, oracle FNV `0x49fa8aa1964085cd`.
  - Wet output, calls 1219..1819.
  - T60 0.985 s (Normal), 0.946 s (DARK), 0.981 s (BRIGHT).
- **Tests** (`fx_reverb_test`). Each line passes, and fails on its known-bad input:
  - **Golden freshness.** The hash of the words the oracle ran equals `reverb_words.h`'s. With one bit flipped it differs.
  - **Oracle scenarios.** The first call and the non-zero count equal the oracle's, and the hash equals the port's own (`0xef8d7d2c927720dd` impulse, `0xdd3a66d53ee709ba` noise; there is no nd-matrix-1 f32 run). With word `0x9438E` + 2 (through `ReverbMulti::poke`, test-only) the hash differs.
  - **Wet closeness (impulse at 127, dry 0).** Worst error 3.3e-7 of the oracle's peak, under 2e-2. Word `0x9438E` + 2 gives 0.44. VERIFIED.
  - **Tails.** The three type 6 rows are within 3 % of the oracle's T60 (0.985, 0.946, 0.981 against 0.985, 0.946, 0.981). They fail with the farthest row's words, as the other tail rows do.
  - **nd-matrix-1's colour fingerprint** skips type 6.
  - **The unit.** STAGE without CHORALE reverberates and differs from STAGE with CHORALE; the same unit off passes the signal dry.
- **Suites:** `build-tests` ctest 36/36; the plugin build (JUCE 9.0.6 from `C:/dev/misc/juce-9.0.6`, no fetch) ctest 40/40, `stage_import` and `panel_audio` included.
- **Programs now wet:**
  - Counted in the played synth layers (scene I, ticket 21's rule) that store REVERB on with kRvbType 6. VERIFIED by decoder count; the totals match ticket 21's 1115 played layers and 380 type 6 layers.
  - Rev K: 176 layers in 102 programs. Rev H: 174 layers in 100 programs. Colours: Normal 235, BRIGHT 96, DARK 19.
  - Examples: Acoustic Guitar, Believer, Digi Keys Pad, Dual Gates, Jazz Guitar II, M Lead Pad Split, Mega Line Whl, NS4 Palette, Silver Rush, Smooth Lead, String Quintet, Supreme Mdrn Whl.
  - These layers passed the signal dry before; they now play a 1 s stage reverb at their stored DRY/WET.
- **Not settled:** the tap block is INFERRED, not captured, and nothing compares the result with the hardware. DARK and BRIGHT on the CHORALE types are ticket 23.
