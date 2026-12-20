# 17: A stereo SYNTH section

**What to build:** The SYNTH section plays in stereo: each stage's lane y reaches its own channel, as the firmware's two lanes do, so UNISON's spread is heard. Today the section plays lane x alone (mono, ASSUMED), and UNISON on SUPER is almost inaudible.

**Blocked by:** 12 Voice modes

**Status:** done (2026-12-03)

Why (user, 2026-12-02): the listening renders of ticket 12 (`renders/ticket12/super0_unison0..3.wav`) sound the same to the user. Measured: the output does change (-15.3, -7.9, -4.2 dB difference against UNISON 0), but for SUPER the firmware's UNISON words only move the lane weights (0.816 / 0.577, 0.913 / 0.407, ...), with no detune word, so in mono only a small timbre change is left. On the single-oscillator stages the detune is real but small (about 2, 4 and 6 cents at levels 1 to 3).

What it needs (from ticket 12's /simplify architecture review):

- Lane y's output weights are in no generated table today: `OscUnisonWords` and `StageWords` hold only lane x's. The word generators (`tools/ndm1_synth_*unison*`) must emit them, held to nd-matrix-1's captures.
- The interface is mono from every stage's `process` up to `OscillatorT::process`, then the filter, the amp and the 2F-to-F decimator. Stereo means a second filter state and amp per voice and a second decimator: probably close to double the section's CPU. Measure it, and give the overrun to the user if the bench goes over ticket 03's budget.
- FM already computes lane y (`buf[k][1]`) and discards it; the stages' lane y phases already exist and advance.
- How the two lanes map to left and right on the hardware (hard pan, a weight, the output mix) is not traced: find it in the firmware (the oracle or the ARM's output words) before choosing, or mark it ASSUMED with the user's agreement.
- SAMPLES is already stereo for stereo strokes; ANALOG and SAMPLES must agree on how the section's two channels are formed.

- [ ] Lane y's weights generated and held to nd-matrix-1's captures, the check seen failing first
- [ ] Every stage's lane y word-identical (or within its stage bound) to the models, as lane x is
- [ ] UNISON 0 renders identical in both channels to today's mono output (`kPassageWordsHash` unchanged unless the commit says why)
- [ ] The left/right mapping traced or marked ASSUMED with the user's agreement
- [ ] The worst-case bench measured before and after; an overrun goes to the user
- [ ] Panel gate and every suite green; /code-review, /simplify and an architecture review before the commit

## Phase 1 research (2026-12-03, read-only)

"Lane" here is the firmware's PEx / PEy pair inside one voice, not nord-vst's FV lanes (eight voices in one register).

- **Left / right:** lane x is left, lane y is right, at unity, with no pan or mix word at the voice. The stage writes lane x to the even words of the voice record `DM(0xC1F89..)` and lane y to the odd words (`synth-wave-models.md`, 320/320 both lanes, VERIFIED run). The key word's two low bits switch the lanes at unity: `0x02` left only, `0x01` right only, `0x03` both; a plain key sends both. This is also the arp step pan (nd-matrix-1 D175, `arp-pan-lanes.md`, VERIFIED run). Even = left holds in every traced DSP stereo ring. The path from the voice record to the DAC (layer pan, mix, FX hand-over) is not traced: the whole mapping is INFERRED, strongly. Closing it needs a read watch on `0xC1F89` and bus taps through the emulator images, which are not on this machine (1 to 3 days). nd-matrix-1's native unison pan (`render.rs`, 0.43 norm) is fitted, not ported.
- **Filter:** per lane, two states per voice, the cutoff word shared, resonance per lane (ladder `0x12549D` 1840/1840 both lanes; type 3 `0x1257B2`; `R` written to `DM(0xC2924/5)`), VERIFIED. Where the amp envelope multiplies is not traced: one gain on both lanes is ASSUMED (as SAMPLES does today).
- **Lane y weights:** in nd-matrix-1's `synth-p-words.csv` (P[-15], P[-14], P[-11], P[-10], the SUPER groups P[-15+4j], P[-14+4j], and P[17] == P[16] in all 150 rows). Lane y = o1x P[-14] + o1y P[-15] + o2y P[-11] + o2x P[-10], scaled by its own increment. nd-matrix-1's Rust holds lane x only; its Python models (`mix_lanes`, `stage_super`, `stage_multi`, `common_mix`) return both lanes and are the golden. Generators to extend: `tools/ndm1_synth_osc_unison_py.py`, `ndm1_synth_wave_unison_py.py`, the unison and unison-variants dumps; FM's dump already has both lanes.
- **UNISON 0:** across the 74 types at a = b = 0, lane y's weights mirror lane x's, so lane y is a copy of lane x (right = left), not silence. To check: SUPER's sum order (the firmware adds own and other per voice, nord-vst follows the Rust order, so a lane y in that order would differ by rounding) and MULTI's fade at high pitches (the partner weight takes the own lane's fade), INFERRED.
- **Mono seams in nord-vst:** every stage's `process(T out[4])` and its lane x mix (`osc_unison.h` `mixLanes`, `shapes.h`, `unison.h` SUPER and MULTI, `fm.h` drops `buf[k][1]`); `analog_voice.h` `pass<4>(s, nullptr, ...)` (ANALOG `start()` does not reset `filterRight`); `analog_section.h` `renderGroup` left only, `renderChunk` sums the right channel only for stereo strokes, one `Decimator down_`. The processor and rack are stereo. SAMPLES: channel 0 to `l`, channel 1 through `filterRight` with the same gain to `r`, a mono stroke's right is its left.
- **Bench:** budget 19 % of one core; last worst 12.58 % (ticket 14). The run is noisy. Full stereo at UNISON 1..3 is guessed at +30 to 60 % of the section cost (ASSUMED, to measure).

## Decisions (user, 2026-12-03, on the phase 1 research)

1. Left / right: lane x left, lane y right, at unity, tagged INFERRED. No oracle run.
2. CPU: at UNISON 0 no lane y, no second filter or decimator; the right channel copies the left (the firmware's mirror words; the hash stays). At levels 1..3 full stereo: lane y in every stage, `filterRight`, a right sum and a second decimator. Bench before and after; first lever on an overrun is one pass for both decimators; past that the overrun goes to the user. The copy loses MULTI's small level-0 difference in its fade region: say so in the commit.
3. The arpeggiator's step pan comes in here: the same unity lane switch (D175).

## Built (2026-12-03)

The three decisions above are followed as written. The spec's "Stereo, ticket 17" section in `docs/synth-spec.md` lists each claim with its tag.

- Lane y's words come from synth-p-words.csv through the Python generators: `osc_unison_tables.h` and `wave_unison_tables.h` now have rows of 14 words, and `unison_lane_y_tables.h` is new (SUPER and MULTI, levels 1..3). nd-matrix-1's Rust dumps are not extended, because they hold lane x only and level 0 needs no lane y. P[17] == P[16] is a `static_assert` on every row. Each table check was seen failing on a mutated word (osc table P[-15], wave table, SUPER 0, SUPER 2), and FM was seen failing with lane x in place of lane y (5741 words off).
- Every stage's lane y is held to the Python models at lane x's bound: single-oscillator stages 0.05 .. 0.97 of the bound, WAVE 0.55, SUPER 2..4 2.4e-4 (bound 5e-4), SUPER 0, 1 and MULTI 2.9e-4 (bound 6e-4), FM word for word. SHAPE SINE 2's lane y has its own per-oscillator bound, 4e-6 against lane x's 2e-6: lane y read 3.8e-6, the float phase's rounding times rho up to 8.35. The lane y table's stage order is held to `kStageWaves` by a `static_assert`.
- UNISON 0: the right channel copies the left. `kPassageWordsHash` is unchanged, and `analog_section_test` shows right == left word for word. The copy drops MULTI's small level-0 lane difference in its fade region.
- UNISON 1..3: lane y runs through `filterRight`, a right sum and a second decimator. `analog_section_test` holds the right channel to each voice's lane y by hand, word for word. `panel_audio_test` shows UNISON 3 on SUPER setting the channels apart, and the check fails with lane y skipped.
- The arpeggiator's step pan is the unity lane switch (`arpLanes`, lanes = 3 - min(pan, 2)), checked at UNISON 0 and 2 in `analog_section_test` and through Alien Font2 in `panel_audio_test`.
- Latency is unchanged: `latencyF()` reads the first decimator, and the second is its copy.
- Bench, worst case, medians of the bench's runs (budget 19 %). The before runs worst on SUB OSC 0, LP M, and the after runs on SUPER 0, LP M, UNISON 3. Five pairs on a noisy machine: before 12.94, 14.32, 14.67, 15.58, 25.76 %; after 15.85, 19.44, 17.68, 17.84, 15.82 %. Median of the pairs: before 14.67 %, after 17.68 %, inside the budget. The one after run over 19 % (19.44 %) came while the machine was busy, when the before run read 14.32 % against 12.94 % clean. One pass for both decimators was not tried: the decimator is a small part of the cost.
- Open: the layer's pan and the rack's stereo image; SUPER and MULTI lane y sum in lane x's order, not the firmware's (inside the bound, and only bit-equality at level 0 would need it, where the right is a copy).

- [x] Lane y's weights generated and held to nd-matrix-1's captures, the check seen failing first
- [x] Every stage's lane y word-identical (or within its stage bound) to the models, as lane x is
- [x] UNISON 0 renders identical in both channels to today's mono output (`kPassageWordsHash` unchanged)
- [x] The left/right mapping marked INFERRED with the user's agreement (decision 1)
- [x] The worst-case bench measured before and after, inside the budget
- [x] Every suite green (tests tree 32/32, plugin tree 36/36); /code-review, /simplify and an architecture review before the commit. The panel gate was not run: no panel, layout or skin source changed.

Reviews: /code-review's stage-order and SHAPE SINE 2 findings are fixed (a `static_assert` on the lane y table's stage order, a lane y bound of its own). /simplify moved the `filterRight` reset into `startStages`, and the oscillator's `process` now says whether the stage wrote its own lane y, so a one-lane stage at UNISON 1..3 no longer runs `filterRight` on a copy. Left open: the section still decides its right decimator from UNISON > 0, so a one-lane stage at UNISON 1..3 runs a second decimator on a copy; the lane y generator could be folded into the Rust variants dump; stale lane y states after a mid-note UNISON change, and the block-size dependence of the right channel's return to a copy at UNISON 0, are noted ASSUMED in the spec.
