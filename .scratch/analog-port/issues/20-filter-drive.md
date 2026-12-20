# 20: Filter DRIVE

**What to build:** The filter's DRIVE setting (0..3) shapes the sound as the Stage 4 does, ported from its firmware routine.

**Blocked by:** 04 Filters

**Status:** done (2026-12-03)

Why (user, 2026-12-02): ticket 15's census found 103 of 364 factory oscillator layers with DRIVE above 0. The field is read by the program decoder (`fltDrive`, bit 277 of the sound block) but not ported (`filter.h`).

- [ ] The DRIVE routine located in the firmware and ported word-identical to nd-matrix-1's goldens or a new oracle run, the check seen failing first
- [ ] `panel_audio_test`: each DRIVE step moves the sound; the check fails with the unit skipped
- [ ] Every suite green; /code-review and /simplify before the commit

## Phase 1 research (2026-12-03, read-only, scratchpad `t20/`)

DRIVE is not inside the filter: it is a per-voice gain, lookup-table waveshaper and gain block after the filter stage, on the ORG core 2 SHARC.

- **ARM, the edit:** the handler case `0xC0017BFC` stores DRIVE at strip +0x78 and calls the word-1 sender `0xC01CCF84`, which never reads DRIVE: word 1's top byte is a serial counter (`0xC01BDC3C..0xC01BDC90`), so nd-matrix-1's "drive" rows in `synth-cutoff-terms-oracle.csv` (rows 26-29) measured nothing about DRIVE. VERIFIED (listing). The sender ends by posting a deferred job (`0xC009CFF8`, delay 10, INFERRED) whose target is the commit function `0xC01BD680` (function pointer at `0xC01EEB90`), VERIFIED.
- **ARM, the commit `0xC01BD680`:** reads type (+0x74) and DRIVE (+0x78), picks a 12-byte record {flag, gain_in, gain_out} and sends strip words 42/43 = gain_in, 44/45 = gain_out, 46/47 = flag (x and y lanes, `DM(0xE002A..F)` for layer A). Records read from `ns4_bank0_CODE.bin` (VERIFIED, rechecked by hand):

  | DRIVE | LP12, LP24, type 3, BP, HP (`0xC02F7290`): flag / in / out | Ladder (`0xC02F72C0`): flag / in / out |
  |---|---|---|
  | 0 | 0 / 0.5 / 2.0 | 1 / 0.9 / 0.46 |
  | 1 | 1 / 0.85 / 1.0 | 1 / 1.5 / 0.28 |
  | 2 | 1 / 1.8 / 0.6 | 1 / 2.5 / 0.20 |
  | 3 | 1 / 3.0 / 0.4 | 1 / 4.0 / 0.16 |

  Filter off (type 6) takes the DRIVE 0 record with gain_in 0.5. DRIVE 0 is seen in a real run (nd-matrix-1 `org-system-load-core2.script`: `0xE002A..F` = 0.5, 0.5, 2.0, 2.0, 0, 0 from pcs inside the commit, rechecked); DRIVE 1..3 from the listing and table only.
- **DSP, the block** (pc `0x127CE7`, 16 copies, stride 0x8C; strip words 42..45 read on every pass, VERIFIED by read watch): input the filter stage's output record, output the slot bus `0xB135C`. Per sample and lane: `u = x * f16 * V * w42`, `q = FIX(u, 31)` (Q31), `y = lerp(T, q) * f18 * A * w44 + bus`, with f16/f18 = `DM(0xC2952/4)`, V = `DM(0xC10B6)`, A = `DM(0xC10BC)` (1.0 in the trace). Order of operations VERIFIED (listing and trace).
- **DSP, the curve:** latched at slot init from the flag (word 46): flag 0 is the identity table `0xC08E1` {-1, 0, +1}; flag 1 is the 1025-point table `0xB02E8`, or `0xC06DF` when word 1 is the ladder `0x12549D` (VERIFIED, listing and dump). `0xB02E8` is asymmetric (-1.0 at -1, +0.313 at +1, slope 1.57 at 0: DC and even harmonics); the ladder's `0xC06DF` is near odd, tanh-like (slope 2.74). Small-signal gain, INFERRED from table x gains: 1.0 / 1.33 / 1.69 / 1.88 for DRIVE 0..3, ladder 1.13 / 1.15 / 1.37 / 1.75. DRIVE 0 on a normal type is linear up to the Q31 clip at |V x| >= 2 (ASSUMED until a golden run).
- **f16 / f18:** LP12, LP24, type 3, BP, HP and the null stage write 1.0 to both (VERIFIED, listing); the ladder computes its own, not modelled by nd-matrix-1's `fw_ladder.rs`, so nord-vst's ladder level may be off even at DRIVE 0 (INFERRED).
- **Place in the chain:** oscillator, filter stage, [f16 V w42, shaper, f18 A w44], slot bus. That V is the amp envelope times velocity is INFERRED (nd-matrix-1 `synth-velocity.md`): if so the amp sits before the shaper, and DRIVE bites harder on loud notes and envelope peaks. nord-vst today runs filter then amp, with no clip (`analog_voice.h`).
- **Why "silent in the harness":** nd-matrix-1's idle edit harness sees only word 1 for every DRIVE value: the handler resends word 1, and the real words come from the deferred commit, which the idle harness never runs.
- **nd-matrix-1 has** the edit id, the image tables (its `org-stage-map.md:61` calls the descriptors "delay-line descriptors"), the load script and `sharc-org` with read watch, trace and dump. **It lacks** any model or golden of the block, the ladder's f16/f18, and any run with DRIVE > 0. Its native engine's `tanh((1 + 2 drive) x)` (`synth/dsp.rs:81`) is invented: not to port.
- **Census (RevK, playing ANALOG layers):** 103 of 364 with DRIVE > 0 (73 at 1, 19 at 2, 11 at 3) in 75 programs. LP12 25/6/0, LP24 13/3/0, ladder 27/8/7, type 3 4/2/2, BP 1/0/2, HP 3/0/0. The 23 ladder layers at DRIVE 0 are shaped too (flag 1 always), so 126 of 364 layers pass a non-identity curve. SAMPLES layers with DRIVE > 0: 8.
- **CPU:** about 6 multiplies, a float to Q31, two table reads and an interpolation per sample and lane, roughly 10 to 20 % of a filter stage (ASSUMED, not measured).

Open, with cost:

1. Word-identical goldens of the block for DRIVE 0..3, normal and ladder, FIX rounding and saturation included: a `sharc-org` oracle run with the stage stubbed and the words poked, about 1 day. The ticket's acceptance check.
2. The ladder's f16/f18: listing plus nd-matrix-1's ladder oracle driver, half a day. Needed for every ladder layer, DRIVE or not.
3. What `DM(0xC10B6)` and `DM(0xC10BC)` are (the amp before the shaper?): a sounding voice in the oracle, which nd-matrix-1's scripts do not give (V = 0); half a day to a day with the t19h harness making a load and key script.
4. An ARM run showing DRIVE 1..3's words (Crunch Synth, layer A DRIVE 2, in the t19h harness): about 2 hours.
5. DC from the asymmetric table: is there a high-pass on the slot bus? Read the bus consumer, 2 to 3 hours.
6. Edit timing (flag latched at slot init, gains live): settled by run 1.

## Decisions (user, 2026-12-03, on the phase 1 research)

1. Runs 1 to 5 above before any code: the block's goldens, the ladder's f16/f18, the two DSP words before the shaper, the ARM's DRIVE 1..3 words, and the DC question.

## The runs (2026-12-03, scratchpad `t20/`, nd-matrix-1 left git-clean)

- **Run 1, the block's golden:** `sharc-org` on the OS 1.66 ORG core 2 image (V's store at `0x127599` patched out in a scratch copy, the null stage as stage A and its bare RTS `0x125B7F` as B), poking the record, V, A, f16/f18, the descriptors, words 42..45 and a bus base (the bus pointer `DM(0xC0B6C)` moved to a scratch area, as `0xB135C` is cleared each pass). 8 configurations (DRIVE 0..3, normal and ladder) x 24 passes x 4 samples x 2 lanes = 1536 words, 529 of them in Q31 saturation, rounding edges included. The Python model (`t20/shaper_golden.py`, data `shaper_golden.json`) matches 1536 of 1536; with w42 and w44 swapped, 131 of 1536 (exit 1), rerun by hand. Truncation instead of the FIX's rounding fails 9 words, wrapping instead of saturating fails 529. New: V and A are broadcast loads, so lane y uses lane x's V and A (768 of 768 y words match only that way). VERIFIED. Model, 40-bit SHARC arithmetic, stores truncated: `y = st(bus + fmul(lerp(T, FIX31_sat(x * w42 * (f16 * V))), (f18 * A) * w44))`. Not exercised: w42 != w43 (the ARM always sends equal pairs).
- **Run 2, the ladder's f16/f18:** f16 = 1 + row3(p) * res / 128, row3 = `DM(0xC08E3 + 0x183 + i)` interpolated on p * 128 (fit, max error 1.0e-7; row3 from -0.0099 at p = 0 to -0.434 near 1, so f16 falls to 0.579 at the top with full resonance). f18 = `DM(0xB0E11 + resonance index)`, exact, not monotonic (1.0 at 0, 1.295 at 16, 1.464 at 32, 1.831 at 64, 1.853 at 96, 1.259 at 127). Both lanes use lane x's p and resonance. Stores at `0x24AAAC` / `0x24AAF8`. VERIFIED. So every ladder voice, DRIVE or not, gets x f16 before the shaper and x f18 after it, missing from nd-matrix-1's `fw_ladder.rs` and from nord-vst (INFERRED for the sound; the words VERIFIED). Not measured: f18 at a fractional resonance index; whether the words apply to this call or the next.
- **Run 3, V and A:** V = amp envelope x velocity gain (the key ramps it; the amp attack word `0xE001A` changes its slope, the filter attack word `0xE001D` does not; velocity setting 3 scales it by `DM(0xC10B4)` = 1.0605; writer pc `0x127599`, `F3 = clip(env) * DM(14, I3) * DM(0xC10B4)`). VERIFIED: the VCA is before the shaper, so DRIVE bites with the envelope and the velocity. A = `DM(0xC10BC)`: 0 before the key, 1.0 from note-on, written only at voice start (pc `0x120455`, VERIFIED); a key-zone crossfade gain from the listing (INFERRED), other values not run.
- **Run 4, the ARM words:** a code-only call of the commit `0xC01BD680` for 7 types x DRIVE 0..3 sends word 1 and `0xE002A..F` to the three cores, equal to the table records (filter off: 0.5 / 2.0 / 0 at any DRIVE). VERIFIED. Through the real dispatch the commit job is posted but never runs within 200 ticks: the harness does not service the timed queue (INFERRED), the cause of "silent in the harness". Crunch Synth not recalled: t19h has no `eeprom.bin`.
- **Run 5, DC:** the slot buses `0xB135C..0xB138B` are read only by the 16 blocks (adding) and the stateless consumer at pc `0x1285B5` (bus x gain words into the output buffers `DM(0xB2EF5/6)`). No high-pass or DC blocker in ORG core 2 after the shaper. VERIFIED. After the core's output buffers (FX chip, master) not checked.
- **Item 6, latching:** the table choice is latched at note-on (flag set with the key held keeps `0xC08E1`; the next note-on takes `0xB02E8`; writer `0x120C58`). The gains are read on every pass. VERIFIED.

## Decisions (user, 2026-12-03, on the runs)

2. The voice order becomes the firmware's: filter, amp (V), the DRIVE block, A. The amp moves before the shaper for every voice.
3. The ladder's own f16 / f18 come in here, so every ladder layer's level changes, DRIVE 0 included.
4. The DC from the asymmetric table is kept: nothing removes it before the ORG core's output (ASSUMED past it).
5. The golden moves into the repository (a tool in `tools/`, a golden header, a C++ test); the bench is measured before and after.

Still open: f18 at a fractional resonance index; this-call or next-call for the ladder's f16/f18; A beyond 1.0; DC removal after the ORG core; w42 != w43.

## Built (2026-12-03)

Decisions 1 to 5 are followed. The spec's "DRIVE, ticket 20" section in `docs/synth-spec.md` tags each claim.

- **The block** (`source/synth/drive.h`, its 40-bit arithmetic in `source/synth/sharc40.h`, moved out of `lfo.h` and given four-lane forms): the formula of run 1, word for word.
  - `tools/ndm1_synth_drive_oracle.py` reruns runs 1 and 2 in nd-matrix-1's `sharc-org` (nd-matrix-1 only read) and writes `tests/golden/synth_drive_oracle.h` (1536 block words, 198 ladder rows).
  - It also writes `source/synth/drive_tables.h`: the two curves, row 3, the f18 table and the ARM's records, read from the ORG SRAM image and the CODE image.
  - The identity curve runs as the line i / 512 read like the others, which gives the same words.
- **Records**: the type and DRIVE pick the ARM's record, read live each pass. FILTER ON off takes DRIVE 0's record with f16 = f18 = 1, as the null stage (INFERRED that OFF is type 6).
- **Voice order** (decision 2): filter, V = amp level x velocity gain, the block, A = 1.0. V and A are broadcast. Both lanes go through the block at UNISON 1..3; at UNISON 0 the right channel stays the copy of the left. The curve is latched at the note's first ANALOG pass; the gains are read live.
- **Ladder gains** (decision 3): f16 = 1 + row3(p) q on the coefficients' clamped position word, and f18 = the table at the resonance index. This applies to every ladder voice, DRIVE 0 included. The voices form f16 on eight lanes when they load the coefficients (`FilterCoefsLanes::load`); f18 is the call's (`FilterRes`).
- **Panel and import**:
  - `synth.<l>.filter.drive` (0..3) on FILTER TYPE's third dial, the slot `emit_layout.py` already held, and on the display. The now-unused "dial with no parameter" path is removed. No layout decision was needed.
  - The import sets DRIVE and names a SAMPLES layer's DRIVE.
  - **SAMPLES is unchanged**: no block, no ladder gains. Whether the firmware's SAMPLES voices pass the block is UNKNOWN.
- **DC** (decision 4) kept.
- **`kPassageWordsHash`** rebaked with the reason in `analog_section_test`. The LP24 passage now has the amp before the identity block, its Q31 clip and its truncating store.

Acceptance:

- [x] The DRIVE routine located in the firmware and ported word-identical to a new oracle run, the check seen failing first. `synth_drive_test` passes 0 of 1536 words off. It fails with w42 and w44 swapped (1405), with a rounded store (742), and with the four-lane tie step removed (4016 of 412000 roundings). The ladder's f16 / f18 are 0 of 792 off, 330 off on row 4. The eight-lane f16 matches the scalar, 0 of 392 off.
- [x] `panel_audio_test`: each DRIVE step moves the sound past a tenth of the note's peak; the check fails with `driveBlock` skipped.
- [x] Every suite green; /code-review and /simplify before the commit.

**Bench: an overrun, for the user.** `analog_section_test`, workers 0, median of five alternating runs against the base 70e411c, on a loaded machine (base and after interleaved). Budget 19 %.

| Case | Base | After |
|---|---|---|
| One section, worst | 18.45 % | 24.02 % |
| Three layers x 16 voices, worst | 18.35 % | 24.00 % |

The block adds 2.5 to 8 points per case (per-case medians, the ladder's cases the highest): a FIX, two table reads and five 40-bit roundings per sample and lane, both lanes at UNISON 3. The ladder adds 1 to 2 more, for its f16 when the LFO moves the cutoff every call. Nothing was cut. Cheaper forms that keep the words, not done:

- a fast path for the identity curve (DRIVE 0 off the ladder);
- one `drive` call for both lanes;
- f18 x A x w44 formed once per coefficient change;
- round-to-odd in place of the tie step.

Reviews: /code-review found five issues. Fixed: the plugin did not compile (`.drive` for `filterDrive`), the curve length was retyped (now a static_assert), the build was MSVC-only (`NORDVST_FORCEINLINE`, and the CMake note names `-mfma`), and V's word was claimed VERIFIED (now ASSUMED). Left as reported: SAMPLES has no block, per the brief.

/simplify:

- Fixed: f18 is no longer a per-lane word; the record's curve is computed once a pass; `pass` no longer takes a `kDrive` flag (`driveBlock` is a step of `process`); `driveCurve`'s dead `on` test is gone; the stores and the flush reuse `adr`'s (`storeF32`, `kDropToFloat`, `flushTiny`); the scalar product uses the FMA instruction; the orphaned null dial is removed; the ladder's f16 is vectorized.
- Skipped: latching at note-on through `VoiceAdrs` (the first pass after the note-on reads the same settings) and FILTER ON's three uses folded into a null type (a wider change to `FilterType`).

Architecture (codebase-design): `drive.h` is the block's one module. Its seam for the voices is `drive<N>` with the gains and curve bases they assemble. The latch state (`driveBase`) stays in `AnalogVoices`, which has the only caller, so no `DriveLanes` type was added.

Suites: tests tree 34/34 (the new `synth_drive`), plugin tree 38/38.

## Optimization (2026-12-03, the user's choice: under the budget before the merge)

The rule: not one output word moves. Every word check above still reads 0 off, and `kPassageWordsHash` is unchanged, not rebaked.

What changed, by place:

- `source/synth/sharc40.h`: the four-lane rounding is round-to-odd plus one add, which is bit-identical because 53 >= 32 + 2. The product is one FMA against the grid of the rounded product. New Kept forms skip the flush.
- `source/synth/drive.h`:
  - the in gain carries the FIX's 2^31;
  - the FIX drops its lower clamp, and NaN still reads 0x80000000;
  - the steps are held x 2^-22;
  - an identity-curve path skips the table when every lane is on the line;
  - both channels run in one call, through channel pointers with no copies.
- `source/synth/filter.h`, `source/synth/analog_voice.h` (`buildCoefs`): the ladder's coefficients rebuild on eight lanes at once (`setLadderLanes`). This was the other hot code: with the LFO on the cutoff, every ladder voice rebuilt every call through eight scalar `make`s.

The four candidates, as asked:

- **Identity fast path: not plain x gain.** It is st(fmul(q 2^-31, out)) with q = FIX31_sat(fmul(x, in)). It skips the table read, fr d and the add, which are exact on the line.
- **One drive call for both lanes:** done.
- **Out gain formed once:** tried as a scalar, then folded back into the four-lane overload by /simplify (the cost was not measurable).
- **Round-to-odd:** bit-identical; done.

Also done: the ladder f16 on eight lanes.

New checks:

- `synth_filters_test`: `setLadderLanes` against `make` and `set`, every word, 0 of 236208 off. It covers NaN, both infinities, both clips and the finest index grid. It fails 8309 words with the NaN line removed and a default word changed.
- `synth_drive_test`:
  - four-lane mul and add, 0 of 824000 off. A double-rounded mul fails it.
  - the round-to-odd step: 4016 of 412000 off without it.
  - the voices' eight-lane gains, 0 of 1536 off. 16 off with w42's product reordered.
  - the bounds that let the Kept forms skip the flush, on the curves, f18, w44 and row 3.

**Bench.** A scratch profile of the bench's worst configuration: SUPER 0, UNISON 3, the bench's envelopes and LFO, workers 0, pinned, median of five. Base 70e411c, 183b3e7 and after, back to back. Figures are one section / three layers.

| Type | Base | 183b3e7 | After |
|---|---|---|---|
| LP12 | 13.86 / 15.07 % | 18.72 / 19.44 % | 15.90 / 16.63 % |
| LP24 | 14.17 / 15.21 % | 19.10 / 19.81 % | 16.15 / 16.97 % |
| LP M | 16.09 / 16.72 % | 22.98 / 23.39 % | 16.56 / 16.97 % |
| LP+HP | 15.09 / 16.03 % | 19.90 / 20.64 % | 16.88 / 17.64 % |
| BP | 14.04 / 15.10 % | 19.05 / 19.83 % | 16.17 / 16.93 % |
| HP | 13.91 / 14.95 % | 19.05 / 19.67 % | 16.11 / 16.85 % |

Worst after: LP+HP, 16.88 % one section and 17.64 % three layers. That is under 19 %.

The microbench (ns per voice-group pass of the block) went 258 → 245 (round-to-odd) → 193 (FMA product) → 160 (Kept forms, in31, no lower clamp). The eight-lane ladder rebuild went 318 → 217 ns.

`analog_section_test`'s own bench: three sets of five alternating runs, on a machine loaded by other sessions (CPU 65 %). Its worst-of-36 median swung by 3 points from run to run.

| Run | Base, one section / three layers | After, one section / three layers |
|---|---|---|
| Set 1 | 17.38 / 18.25 % | 19.01 / 19.98 % (183b3e7: 25.44 / 25.31 %) |
| Set 2 | 16.53 / 17.67 % | 18.25 / 18.59 % |
| Set 3, after /simplify | 18.12 / 20.07 % | 20.45 / 19.47 % |

The profile is the figure to trust. A rerun of this bench on a quiet machine is the open check.

Reviews: /code-review (high) found four nits, all fixed:

- the row 3 bound in a comment was wrong; it now reads 2^-12, and the test holds it;
- the FIX of NaN moved to the top; the operand order is restored;
- no test reached the voices' eight-lane gains; one is added;
- shared ramp, clip, index and clamp constants were retyped; they are now named once.

/simplify, fixed:

- `buildCoefs` has one loop, not a copied ladder branch;
- `drive` takes channel pointers, with no copies;
- the eight-lane `driveGains` calls the four-lane one;
- the `LadderCoefs::make(p, scale)` pass-through is removed;
- the drive FIX helper is renamed `fixWord`.

/simplify, skipped:

- `setLadderLanes`' default words. They keep the stored lanes equal to `set()`'s, which the test compares.
- A shared `half` in `lanes.h`, which would touch `adr_lanes.h`.
- The test RNG helpers.
- `FilterCoefs::q`.

Panel gate (the layout tool changed; the geometry did not):

- `layout_check` PASS: no collision, crowded, overflow, misaligned or orphan; holes 9.4 % and 4.6 % of SYNTH, unchanged.
- `painter_check` flat PASS: 93.3 % ink agreement; size, missing and shifted all 0.
- `painter_check --table` PASS on the skinned render.
- `emit_layout --check` and `emit_rack --check` match.
- `sprite_check` FAILs on a stale `content/skin/rendered` sheet: its table digest 40d8b3dbff0b against the live 2a447b37c3e5. `panel_openings.json` is unchanged by this ticket, so this predates it.
- `align_check` cannot import `compose_panel` under `py -I`. It was not run.
- `emit_mockup.py` rewrote the two committed design mockups with the drift ticket 19 noted. Reverted, not committed.
