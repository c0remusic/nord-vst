# 16: UNISON on PURE and noise, derived through the oracle

**What to build:** UNISON plays on PURE 0..5 (sine, triangle, saw, square, pulse 33 and 10) and on the noise waves (PURE 6, MISC 0, MISC 1), in the firmware's two-lane, two-oscillator form, as it already does on SUPER, MULTI, SUB, SHAPE, SHAPE SINE, SYNC, MISC 2 and FM (ticket 12).

**Blocked by:** 12 Voice modes

**Status:** done (2026-12-03); the noise stream's scope reopened by the trace below

Why it is its own ticket (user, 2026-12-01): nd-matrix-1 has no model or equations for the PURE stage routines (0x120CD0, 0x121183, 0x1215FB, 0x121B99), so ticket 12 stopped there. The user chose to derive them from the listing and hold them to the Stage 4 oracle instead of leaving UNISON off on PURE. The Stage 4 DSP images extract from `content/firmware/ns4_bank0_CODE.bin` with nd-matrix-1's `ns4_dsp_images.py`, so the SHARC oracle can run these routines. The Nord Wave 2 OS v1.24 image (Downloads) carries the same routines (cross-score 0.90 to 0.94) as a second copy to read.

For noise, lane y has its own generator state (DM(0xB2EF9+1)), and its value at note-on is not traced. The user chose to trace it in the oracle. Lane x's seed (NOISE_SEED = 3) is ASSUMED today, so trace that one too.

- [ ] Each PURE stage routine's equations derived from the listing into a Python model, held to the oracle on the level-0 and variant words, and the check seen failing on a known-bad input first
- [ ] The C++ two-lane form of each PURE stage held to that model within its bound; level 0 keeps today's words (`kPassageWordsHash` unchanged unless a commit says why)
- [ ] The noise generators' seeds at note-on, lanes x and y, read from the oracle; the ASSUMED seed replaced or confirmed
- [ ] `panel_audio_test`: UNISON moves PURE and noise; the check fails with the wiring skipped
- [ ] The worst-case bench (46 voices, 2F, 48 kHz) under ticket 03's budget, or the overrun goes to the user
- [ ] /code-review and /simplify on the diff before the commit, plus an architecture review if several blocks change

WAVE is not here: which P words the WAVE stage reads is ticket 15's question (OQ22), and UNISON on WAVE waits for it.

Seams left by ticket 12 (its /simplify, 2026-12-01):

- PURE 3..5 slot in the way SHAPE and SYNC did: split each core into Raw(t, lane, own, pitch, shape) and Scale(lane, pitch, shape) for `PhaseStageT` (`shapes.h`), or into a per-call Setup for `SetupStageT` when the laws carry divides or table reads. `oneLane` / `setupCore` make the one-lane core their product, so the existing grids check level 0's words.
- PURE 0..2 play nd-matrix-1's engine waves today (`engine_waves.h`), not firmware stages. They need converting to the derived routines first, and level 0's words then move on purpose: say so in that commit, and rebake `kPassageWordsHash` only if the passage uses them.
- Noise follows `Misc2T` (`misc.h`): one oscillator a lane, each lane its own state, mixed by common_mix. Its `startLane` must seed each lane with the traced seeds (today MISC 2's is empty and the noise stages' use NOISE_SEED).
- Add the stages to `tools/ndm1_synth_osc_unison_py.py`'s STAGES and to `synth_osc_unison_test`; the bound is per oscillator (reach x E).

## Phase 1 research (2026-12-03, read-only, scratchpad `t16/`, nd-matrix-1 left git-clean)

- **The premise was wrong:** nd-matrix-1 already models the four PURE stages in 40-bit arithmetic (`tools/synth_wave_model.py`: `stage_sine`, `stage_triangle`, `stage_saw`, `stage_pulse`, 320 of 320 words against its own oracle on random words). It lacks the port (its engine plays legacy waves on PURE 0..5) and any run on the UNISON level words. VERIFIED (read).
- **PURE on the level words:** sharc-org on the OS 1.66 ORG core 2 image, levels 0..3, 12 trials per type and level (random phases and notes, both lanes): 2304 of 2304 words and 1152 of 1152 phases (exit 0). With the lanes' weights and ratio swapped, 826 of 2304 (exit 1). Offline replay rerun by hand: good 2304 of 2304, exit 0; the triangle's window taken from f x r1 instead of the pitch word f, 2254 of 2304, exit 1; the pulse width word not doubled, 1152 of 2304, exit 1. VERIFIED.
- **Equations (VERIFIED, listing and runs):**
  - The common front: `inc = FIX(f x P[-32+l], 31)` and `FIX(f x P[-30+l], 31)`, samples at `phase + k inc`, k = 1..4.
  - The common mix: `m1 = st(o1_l' P[-14+l'] + o1_l P[-16+l])`, `out = st(st((o2_l P[-12+l] + m1) + o2_l' P[-10+l']) x S_l)`.
  - Saw (`0x1215FB`): a windowed saw, `g = C (clip(A - a, B) + B)` with `a = inc / 2^31`, `r7 = 0.5 / a` (RECIPS and two Newton steps).
  - Pulse (`0x121B99`): `st(-g saw(x)) + g saw(x - 2W)`. W is one broadcast word `DM(0xC15AE)`: 0x40000000, 0x2AAAAAC0 and 0x0CCCCCD0 for types 3, 4 and 5. The stage reads no OSC CTRL.
  - Sine (`0x120CD0`): an odd polynomial in `t = |x| - 1` (four coefficients), its fade from the pitch word f.
  - Triangle (`0x121183`): a parabolic helper run twice, half a cycle apart; window and fade from the pitch word f.
- **P[16] per pulse type (INFERRED, `synth-p-words.csv`):** type 3 = 0.175, type 4 = 0.2, type 5 = 0.25. `wave_level.h` gives all three 0.175, so PURE 4 plays about 1.2 dB low and PURE 5 about 3.1 dB low.
- **Noise (PURE 6, MISC 0, MISC 1):**
  - The stages on the level words: 1152 of 1152 output words and 288 of 288 generator words, exit 0. With the lanes' generator words swapped: 0 of 1152, exit 1. VERIFIED.
  - The generator is **one stream for the whole core**, at absolute addresses: lane x `DM(0xB2EF9)`, lane y `DM(0xB2EFA)`. Every voice and every noise wave shares it. VERIFIED (listing). Two non-ANALOG routines (`0x1221B9`, `0x122323`) and a bank stage near `0x124B7A` draw from it too. INFERRED.
  - Its words after boot are lane x 3 and lane y 4, so NOISE_SEED = 3 holds only for the first noise call after boot. VERIFIED.
  - It is never reset at note-on: 656 links with 0 breaks across key-on, key-off and key-on, for each wave; a broken chain gives 656 breaks, exit 1. VERIFIED (rechecked).
  - Voices step it in slot order: 4 steps per call for PURE 6 and MISC 1, 8 for MISC 0. VERIFIED.
  - So voices started together play consecutive blocks of one stream. nord-vst restarts every voice at 3, so they play the same noise.
- **`kPassageWordsHash` does not move:** the passage plays SUPER only. Level 0's words do move for every PURE and noise wave, since these become firmware stages; the engine-wave goldens of `synth_engine_test` get rebaked.
- **Phase 2 estimate:** about 3 days.
  - PURE two-lane forms, about 1.5 days. The saw, parabola and pulse helpers mostly exist (SHAPE 0, SHAPE 2). The polynomial sine is cheaper than `sinf`.
  - The shared noise stream, about 1 day: serial and threaded runs must give the same words, so each voice gets its stream offset before rendering (LCG jump-ahead).
  - Bench and tests, about 0.5 day.

Open: OSC CTRL on the pulse width (the stage reads none; whether the ARM moves `DM(0xC15AE)` is not traced); the level to (a, b) mapping (ASSUMED since ticket 12); the stream's position at a real note-on, which depends on everything played since boot, and the hardware slot order against nord-vst's pool; the sine fade above f = 0.46 never exercised; the Wave 2 copy not read.

## Decisions (user, 2026-12-03, on phase 1)

1. PURE 0..5 become the firmware stages everywhere, UNISON off included: level 0's words move on purpose, the engine-wave goldens are rebaked.
2. The pulse P[16] per type: 0.175 / 0.2 / 0.25 for PURE 3 / 4 / 5.
3. OSC CTRL on the pulse width: trace the ARM first (does it rewrite `DM(0xC15AE)` when OSC CTRL moves?), then decide.
4. Noise: one shared stream per section, never reset at note-on, the voices stepping it in slot order, each voice given its offset before rendering so that serial and threaded runs give the same words.

Phase 2 (C++) waits for ticket 20's merge: both touch the voice.

## OSC CTRL on the pulse width (2026-12-03, decision 3's trace, scratchpad `t16/`)

OSC CTRL does not move the PURE 3..5 width. INFERRED overall, from three VERIFIED parts:

- **ARM:** the handler case `0xC0018770` (dispatch `0xC00CC590`, `0xC011BA38`, `0xC011BD48`) sends one word per chip, common word 6 (`DM 0xE02EE`, layer A: -0.5 at 0 to +0.5 at 127), and posts no deferred job within 200 ticks. The strip apply `0xC01CE7D8`, called after each value, sends the same width word `DM(0xC15AE)` at every OSC CTRL; it is the only writer, from the type. A positive control (the width word detected on every apply, 3 chips each) shows the detector would have counted one. VERIFIED.
- **DSP:** no store to `0xC15AE` in the listing, and none in the oracle through boot, load and key-down. The pulse stage `0x121B99` and its helper never read the shape words where common word 6 lands. VERIFIED.
- **Oracle:** common word 6 poked to five values gives identical words for types 3, 4 and 5; changing the width word changes them. VERIFIED (logs rechecked).

On the hardware the width is fixed per type.

## Decision (user, 2026-12-03, on the OSC CTRL trace)

5. The engine's OSC CTRL width law stays on PURE 3..5, a deliberate departure from the firmware (the user's explicit agreement, as CLAUDE.md asks for a part that exists only in nd-matrix-1's engine). Phase 2 feeds the firmware pulse stage's width word W from that law instead of the fixed per-type word, and says so in the code, tagged as the engine's law. To check in phase 2: whether the law at OSC CTRL's rest value gives each type's firmware width (0x40000000, 0x2AAAAAC0, 0x0CCCCCD0), so that an untouched knob plays the hardware's pulse.

## Built (phase 2, 2026-12-03)

- [x] Each PURE stage routine's equations derived from the listing into a Python model, held to the oracle on the level-0 and variant words, and the check seen failing on a known-bad input first (phase 1: nd-matrix-1's models; `tools/ndm1_synth_pure_oracle.py` reruns them on levels 0..3 and exits 1 on a known-bad model)
- [x] The C++ two-lane form of each PURE stage held to that model within its bound; level 0 keeps today's words (`kPassageWordsHash` unchanged unless a commit says why) (level 0 moved on PURE on purpose, decision 1; the hash unchanged)
- [x] The noise generators' seeds at note-on, lanes x and y, read from the oracle; the ASSUMED seed replaced or confirmed (one stream per section, 3 and 4 from the start, decision 4)
- [x] `panel_audio_test`: UNISON moves PURE and noise; the check fails with the wiring skipped
- [x] The worst-case bench (46 voices, 2F, 48 kHz) under ticket 03's budget, or the overrun goes to the user (SUPER 0 stays the worst, 17.07 / 17.51 %)
- [x] /code-review and /simplify on the diff before the commit, plus an architecture review if several blocks change

Detail in `docs/synth-spec.md`, "UNISON on PURE and noise, ticket 16".

## The noise stream across layers (2026-12-04, trace, scratchpad `t16/`)

The merged form (one stream per section, lane x 3, lane y 4) is right about "never reset", and wrong on two points:

- **One stream per core, shared by every layer on it:** layers A, B and C each held C4 E4 G4, A and C on PURE 6, B on MISC 0. On both ORG core 2 and PNO core 2, the shared model links 350 of 351 entries with 0 breaks. One stream per layer breaks 351 of 351, and so does one per voice. VERIFIED (log rechecked).
- **Three cores, three streams, three seed pairs:** the three synth core images carry the same generator code at the same offsets (VERIFIED, image bytes).

  | Core | Slots | Lane x | Lane y | Seeds |
  |---|---|---|---|---|
  | PNO core 2 | 0 to 15 | 5 | 6 | VERIFIED, first call read |
  | ORG core 1 | 16 to 31 | 1 | 2 | image words; that boot keeps them is ASSUMED, since the core does not run in sharc-org |
  | ORG core 2 | 32 to 47 | 3 | 4 | VERIFIED |

- **Voices reach cores by slot, not by layer** (ticket 19's table), so the first voices after power-on draw from PNO core 2's stream (5 / 6).
- **Stepping order:** on a core, voices step in voice-record order, 4 or 8 steps per call by wave, whatever the layer. That record k is slot % 16 is INFERRED.

What the C++ would change: three streams per instrument, keyed by slot / 16, shared by every synth section, each voice given its offset by jump-ahead in slot order within its core. Level 0's noise words move again; `kPassageWordsHash` does not.

Decision (user, 2026-12-04): build it, three streams keyed by slot / 16, seeds 5 / 6, 1 / 2 and 3 / 4.

## Built (noise streams, 2026-12-04)

- `NoiseStreams` (`misc.h`): three streams, one a core, held by `SynthLayers` for every layer (a section alone keeps its own). Each render takes every layer's live voices (`begin`); a voice's words come from its core's stream by jump-ahead, in slot order, before the groups render. The pool's slots are the firmware's (ticket 19's harness, VERIFIED).
- `SynthLayers`: holds the streams, clears them at prepare, passes them to `share`, and gathers the layers' steps before each render.
- Level 0's noise words move (PNO core 2's 5 / 6 for the first voices). `kPassageWordsHash` unchanged. nd-matrix-1's goldens keep ORG core 2's 3 / 4.
- Tests (`analog_section_test`), each seen failing on a known-bad code change: the trace's own words, 72 of 72 (old seeds: 36 off); twenty voices, slots 16..19 on ORG core 1 (one stream for all: 4500 of 4500 off); three layers of twelve keys on shared words (a stream per section: 3000 of 3000 off); serial against threaded, lone and layered (words handed out inside the jobs: 3778 and 296 off). `stage_import_test` leaves programs with a noise layer out of its sum-of-layers check.
- Bench (ticket 16's profile, workers 0, median of seven, base a80a6bf / after, one section and three layers): SUPER 0 LP M 17.15 / 17.42 and 17.60 / 17.82 %; SUPER 0 LP+HP 17.53 / 17.33 and 18.18 / 18.27 %; PURE 6 11.67 / 11.58 and 12.12 / 12.10 %; MISC 0 14.92 / 13.70 and 15.15 / 14.41 %; MISC 1 11.67 / 11.72 and 12.23 / 12.08 %. Under 19 %; the differences are the machine's spread.
- ASSUMED: ORG core 1's seeds at boot; a voice live at a render's start steps for the whole render; the streams move by the most calls any layer rendered.
- Detail in `docs/synth-spec.md`, "UNISON on PURE and noise, ticket 16".
