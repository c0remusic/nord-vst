# 21: Per-layer SYNTH effects

**What to build:** Each SYNTH layer (A, B, C) runs its own effects chain, as the Stage 4 gives one FX part to each synth layer, so a program whose layers carry different effects sounds as stored.

**Blocked by:** 19 Several synth sections

**Status:** done (2026-12-04)

Why (ticket 19, decision 3 of 2026-12-03): layers B and C go through the SYNTH rack chain for now, and their own chains are a later ticket. Ticket 19's phase 1 research found one FX part per synth layer in the firmware (`fx-contexts.md`, VERIFIED constructor). Today the rack has two layers, PIANO and SYNTH (`Rack::kLayers` = 2). The three synth layers add into one pair of channels at F (`SynthLayers::render`), which feeds the SYNTH chain.

Open:

- The rack's shape: either three SYNTH layers in the rack (each with its own MOD 1, MOD 2, AMP, COMP, DELAY, REVERB), or a shared tail. Which units the firmware runs per layer and which per section is not traced (`effectsSectionModeSyn`, the Multi-layer flags).
- The panel: FX FOCUS today lights PIANO or SYNTH. With per-layer chains, FX FOCUS would need to choose a synth layer, or follow SYNTH FOCUS. This is the user's call.
- The import: each layer's effect fields, read by the program decoder and not applied (StageImport.h names them as not read).
- The cost: up to three more effect chains at the rack's rate.

- [x] The firmware's per-layer effect routing read (which units each layer owns), tagged VERIFIED / INFERRED
- [x] Each layer's chain fed by that layer alone; a single layer A at the defaults renders as today
- [x] The import applies each layer's effects
- [x] Panel gate and every suite green; /code-review, /simplify and an architecture review before the commit

## Phase 1 research (2026-12-03, read-only, scratchpad `t21/`, nd-matrix-1 left git-clean)

- **Per layer, the whole chain:** MOD 1, MOD 2, AMP (with its EQ), COMP, DELAY and REVERB, one FX part per synth layer (nd-matrix-1 `fx-contexts.md`, constructor `0xC01177A8`).
  - In an ARM run on the t19h booted state, a DELAY mix edit and a MOD 2 amount edit sent to synth units L0, L1 and L2 each write only that layer's own DSP rows: delay rows at `0xC1CEF..`, `0xC1D35..`, `0xC1D7B..`; MOD 2 rows at `0xB0274..`, `0xB02B0..`, `0xB02EC..`. VERIFIED (log rechecked).
  - REVERB and COMP per layer rest on fx-contexts' row table and were not rerun.
  - Each layer has two units, one per FX core (L0+L6, L1+L7, L2+L8), each receiving its own writes: VERIFIED. Their purpose is open; a hand-over pair is ASSUMED.
- **GROUP (`synth.effectsSectionModeSyn`, edit id `0x192`):** it shares settings and does not merge the chains.
  - Switching it re-sends the same words, and in mode 1 an edit still writes only that unit's rows (VERIFIED). So the sharing lives above the units (INFERRED).
  - That mode 1 means GROUP is INFERRED strongly from the census: 36 of 38 multi-layer programs in mode 1 store identical blocks, against 36 of 131 in mode 0.
- **GLOBAL:** GLOBAL REVERB is one shared reverb after the faders; the flag moves the synth bus gain from 1.0 to 3.25 (nd-matrix-1 `piano-receiver-scale.md` s6.1, VERIFIED there; refuted 2026-12-16, the gain is there with GLOBAL off too, docs/effects-spec.md). GLOBAL DELAY and COMP are known from the manual only. On the factory programs, every played block holds the same fields for a GLOBAL unit (46 of 46).
- **Program fields:** `synthAFx`, `synthBFx`, `synthCFx` (blocks 21 to 23, 54 bytes each, the full chain, with morphs); `synth.effectsSectionModeSyn`, `synth.fxLayerFocusSyn`, `common.fxSectionFocus`, `effects{Cmp,Dly,Rvb}Global`. VERIFIED (`source/ns4/layout.h`). The decoder reads them all. `StageImport.h` applies none, not even layer A's, so a program loads with the effects the panel already had (VERIFIED, grep).
- **Census (RevK, 384 programs, scene I, ticket 19's played-layer rule):**
  - 278 programs play a synth layer: 109 with one layer, 62 with two, 107 with three.
  - **93 of 169 multi-layer programs** have played layers whose effects differ: 28 of 62 two-layer, 65 of 107 three-layer. By unit: AMP 78, REVERB 51, MOD 2 48, DELAY 35, MOD 1 31, COMP 16.
  - DELAY and REVERB agree across the played layers in 110 of 169.
  - Known-bad inputs fail as expected: every layer read from block A gives 0 differences.
- **CPU (`fxbench.cpp`, `fx::Rack` at 48 kHz, loaded machine, noise about 0.8 point):**
  - Each chain costs about 0.5 point with every unit off.
  - REVERB costs 5 to 7.3 points (Stage reads about 0, suspicious). AMP with a cabinet costs 1.4 to 1.8. MOD, DELAY and COMP cost under 0.4 each.
  - The worst chain costs 11.1 points on one layer and 28.9 on two.
- **Rack options:**
  - **A**, three full synth chains (`Rack::kLayers` 2 to 4), with an OFF layer's chain skipped once its tail is silent. This is the firmware's form, about +7 to 9 points per extra typical layer and +22 to 29 at the worst.
  - **B**, a shared DELAY and REVERB. Wrong for 59 of 169 multi-layer programs, and against the DELAY rows VERIFIED per layer.
  - **C**, one chain under GROUP. Exact only for linear units.
- **Build estimate (INFERRED):** about 2.5 to 3.5 days, plus 0.5 to 1 day for GLOBAL REVERB. The host parameters go from 35 `synth.*` effect ids to `synth.a/b/c.*`, and saved states break as in ticket 19.

Open: the purpose of the two units per layer; which settings GROUP plays when the stored blocks differ (Tines Layer, Broken Chip), which needs a program-load run; whether GLOBAL DELAY and COMP are one instance; the REVERB Stage bench reading; scene II not counted; the GROUP handler not traced.

## Decisions (user, 2026-12-03, on phase 1)

1. Rack option A: three full synth chains (`Rack::kLayers` 2 to 4), an OFF layer's chain skipped once its tail is silent. An overrun of the budget goes to the user.
2. FX FOCUS as on the hardware: a separate FX layer focus (A, B, C), a host parameter with no panel place (as `synth.focus`), read from the program (`synth.fxLayerFocusSyn`) at import, and moved by every press of a layer button (the manual: FX FOCUS follows the last pressed layer). No new panel control. Confirmed by the user, 2026-12-03.
3. GROUP is built: an edit writes every synth layer, entering it copies the focused layer, and an import reads the stored blocks as they are.
4. GLOBAL REVERB, DELAY and COMP are built in this ticket.

## Built (2026-12-04)

The user's four decisions, as built. Specs: `docs/effects-spec.md` ("What the plugin builds") and `docs/synth-spec.md` ("Effects per layer, ticket 21").

- **Rack** (`source/fx/rack.h`): `kLayers` 4, PIANO, SYNTH A, B, C, each chain fed by its own layer (`SynthLayers::render` into three buffers). An OFF layer's chain is skipped once its input and output have stayed under 1e-6 for 122 876 F frames (ASSUMED threshold). GLOBAL REVERB is one REVERB on a bus of every chain's output, let out through layer 0's up kernel, layer 0 run last; a layer at F enters the bus a rounded whole number of F frames late (ASSUMED).
- **Parameters**: `synth.a.mod1.on` .. `synth.c.reverb.color`, `synth.fx.focus` (A, B, C), `synth.fx.group` (on by default), `fx.global.delay`, `fx.global.comp`, `fx.global.reverb`. 351 parameters. State version 4: older states open SYNTH's effects on their defaults (saved states break).
- **FX FOCUS**: a SYNTH layer button press sets FX FOCUS to SYNTH and `synth.fx.focus` to that layer (`fxFocusFollows`); the panel's effect knobs edit the focused SYNTH layer (`Focus::fxSynth`).
- **GROUP / GLOBAL**: written as parameter edits in the processor's listener (GROUP: an edit to every SYNTH layer, GROUP put on copies the focused layer; GLOBAL: an edit of DELAY, COMP or REVERB to every layer). At play, GLOBAL DELAY and COMP copy the focused SYNTH layer's unit into every chain (ASSUMED form), GLOBAL REVERB uses its REVERB, and the SYNTH bus gain moves 1.0 to 3.25 (piano-receiver-scale s6.1).
- **Import**: every field of the three FX blocks with Morphs, GROUP, the GLOBAL flags, `fxLayerFocusSyn`. The numbering is checked by name against the OS image's value-name lists: `tools/ns4_import_fx_expect.py` writes `tests/golden/ns4p_import_fx.tsv`, and `stage_import_test` holds 1115 of 1115 played layers to it.

Verification, each check seen failing on a known-bad input:

- `panel_audio_test`: layer A alone with every unit on renders word for word as master a80a6bf, SAMPLES and ANALOG (hashes 50af94da5e5a02aa, 00f31279aee8cd9e, rendered by the same block built on a80a6bf). Fails when A is routed into B's chain. GROUP off: layer B's MOD 2 leaves A's sample at 0; GROUP on: 0.159. GLOBAL REVERB: 0.173 against dry, 0.080 against the layer's own.
- `fx_rate_match_test`, four layers: GLOBAL REVERB against the same REVERB on the summed layers, 6.9e-6 of a 0.667 peak (calibration, one frame late: 0.651). Under GLOBAL a layer at F leaves with PIANO (40 and 41 frames); fails with the bus delay at 0 (22). An OFF layer's DELAY tail plays out word for word and goes idle; fails with `kTailFrames` 8 (0.678 apart).
- `stage_import_test`: fails with the type taken as the firmware value (52 of 1115) and with LP and HP swapped (983 of 1115).
- `panel_gesture_test`, `rack_gesture_test`: fail with the FX focus ignored (2 and 4 failures).
- `program.h`'s layout static_assert, now over `synthAFx` too: fails to compile with a bit shifted.

Suites: tests 35/35, plugin 39/39. Panel gate: `layout_check`, `painter_check` (flat and `--table` skinned), `emit_layout --check`, `emit_rack --check` all PASS.

Bench: scratch `bench21.cpp` (48 kHz, 512-frame blocks, three layers x 16 voices SUPER UNISON 3, every chain loaded with MOD 1, MOD 2, AMP SMALL, COMP, DELAY ENS+BP, REVERB SPRING, PIANO's chain too; workers 0, pinned, median of 7, before and after run alternately twice).

| Case | Before (a80a6bf) | After |
|---|---|---|
| Sections alone | 16.9 / 17.0 % | 17.3 / 19.0 % (noise) |
| Sections + rack, every chain loaded | 36.2 / 36.4 % (PIANO + one SYNTH chain) | 56.0 / 59.9 % (four chains) |
| The same under GLOBAL REVERB | | 34.5 / 38.8 % |

**Over the 19 % budget.** The worst case was already over it before (36 %); each extra loaded chain adds about 10 points, REVERB most of it. Reported to the user, nothing cut.

Reviews before the commit: code review (applied: the sharing's flags atomic, each name's GLOBAL flag precomputed so the listener does no string work); simplify and architecture (applied: the OFF skip reuses `idle()`, `feedAtF` asserts layer 0 stays at the host rate; noted, not done: GLOBAL is split between the processor's DELAY/COMP copies and the rack's REVERB bus, and the bus rides layer 0's kernel rather than its own).

Open:

- ~~PIANO's bus gain under GLOBAL REVERB (1.0 to 2.5 in the same table) is not applied.~~ Done 2026-12-04: the same 10 ms line at the host rate, held by `panel_audio_test` (x1.35 100 frames on, x2.5 1500 on; fails with a one-frame ramp). Taken out 2026-12-16, with SYNTH's 3.25: both gains are there with GLOBAL off too (docs/effects-spec.md).
- ~~The bus gain steps between 1.0 and 3.25 on the block GLOBAL REVERB toggles: a click on held sound.~~ Done 2026-12-04: a 10 ms line at F (ASSUMED length), held by `panel_audio_test`. Taken out 2026-12-16 with the gain.
- GROUP and GLOBAL sharing runs in the APVTS listener; under host automation it writes parameters from the audio thread (ASSUMED acceptable; the flags are atomic, the lookup allocates nothing). 2026-12-05: the guard against the sharing's own writes was one flag for every thread, so an edit made on one thread while another shared was dropped (and the other's writes could share again); it is now the thread's (`thread_local`), held by `panel_audio_test` (an edit on a second thread from inside a first one's sharing reaches layers A and C; with the shared flag, neither). Still as before: the shared writes reach the host from the audio thread with no change gesture, and a host writing automation records them as its own.
- ~~GLOBAL DELAY and COMP: copies per chain, not one instance on the sum; the hardware's form is not traced.~~ Traced 2026-12-05 (below): copies per layer are the hardware's form; no code change.

### GLOBAL DELAY and COMP on the ARM (2026-12-05)

Harness: the booted v1.66 image (scratchpad `t19h/`, nd-matrix-1's emulator tools), scripts and logs in scratchpad `tglob/`. Tags as above.

- **Who receives the flags.** The FX part constructor `0xC01177AC` subscribes only `Edt_Com_kEffectsRvbGlobal` (0x1B9, literal loads at `C0117BE4`, `C0117E1C`); no code loads 0x1A9 (CmpGlobal) or 0x1AD (DlyGlobal) for an FX part. VERIFIED (disassembly). All 12 FX units own a value cell for 0x1B9; none, nor any other store object scanned (9 store vtables), owns one for 0x1A9 or 0x1AD. VERIFIED (run, `log_owners.txt`).
- **What they do.** The application handler `0xC00F4DDC` maps 0x1A9 to link group 2, 0x1AD to group 3, 0x1B9 to group 4 (jump table `C00F5764`, `C00F576C`) and stores `value != 0` at byte +8 of the group object `[0xC055B124 + 4k]` (`C00F4EEC`). Each group lists its block's ids: group 2 CmpEnable, CmpAmt, CmpResponse (0x1A8, 0x1AA, 0x1AB); group 3 the ten delay ids 0x1AC..0x1B6; group 4 the reverb ids. `0xC000F3D8` ORs a layer mask (from `C019CDA4`) into the per-id link table `0xC055C580` for every flagged group, rebuilt by the app tick `0xC00F8C10` through `0xC00F6CF0`. VERIFIED (disassembly and run, `findapp.py`, `log_apphandler.txt`).
- **Decisive run.** Each flag set to 1 through the firmware's own model transaction (`0xC0106DA8`), one process per id. Known-bad first, RvbGlobal: mixer byte +0x5B8 goes 0 to 1 and 332 DSP messages follow (reverb rows, FX core 1). DlyGlobal and CmpGlobal: the group flag set, the links rebuilt, no mixer byte changed, **0 DSP messages**. VERIFIED (run, `log_toggle_{1B9,1AD,1A9}.txt`; one listener in the notify loop skipped, `blx r7` at `C00F1D24` with `r7` pointing at data, and the reverb check still gave its known effect with the skip).
- **So:** GLOBAL DELAY and COMP link the block's settings across layers; each layer keeps its own unit on its own signal, in its own place in the chain; no shared instance, routing or bus gain. This is what the plugin already plays (the listener writes an edit into every layer, `applyPanel` copies the focused layer's block). Consistent, not proof: every factory program with DlyGlobal or CmpGlobal on stores equal values in every layer.
- **Copy at toggle (traced 2026-12-09).** Turning the flag on copies, once, at the model level. After the flag store, the handler reads the edit's source descriptor: kinds {2, 3} in both words clear group +9, which arms the copy (`C00F570C..C00F571C`); any other kind (the emulated transaction gave [1, 2], a load) sets +9 and suppresses it (`C00F4F00`). VERIFIED (disassembly). Armed, the app tick's branch `C00F8CE4..C00F8F98` runs once per group: for each id of the group and each instance it writes `C00D1948(model 0x90CC6410, {id, instance}, value)`, then commits (`C00D10FC`): 20 writes for DlyGlobal (0x1AC..0x1B6), 4 for CmpGlobal. Known-bad, flag left at 0: no hit, no write, no cell change, no DSP message. VERIFIED (run, `log_copy3_1AD.txt`, `log_copy3_1A9.txt`, `log_copy3_bad.txt`). The value comes from a model lookup along the focus record (app state 0x90D4FB00, record at +0x62C, built by `0xC000F278`): the panel's current focus. INFERRED (disassembly; in the settled state the lookup fails and a fallback gives each instance its own value, which is why the first run saw nothing). So the plugin's rule, the FX-focused layer's block wins, matches in kind; the focus record's exact fields are not verified.
- **The model key** is {edit id, instance} on the model 0x90CC6410 (`C00D1948`). VERIFIED. DlyMix (0x1B1), 0x1AF and 0x1B5 have 4 instances; the other delay ids and the three comp ids have 1, so most of each group is already one value at the model level. Which instance is which section (PIANO in or out) is open.
- **Open:** whether an edit made with the flag on reaches the other layers' units goes through the app's per-id link words (0x4E200000 at `0xC055C580`) and the model-to-units bridge, which the harness has to skip (`C00F1D24`, a listener whose target is data): INCONCLUSIVE. A direct unit-store edit reaches only the two units of its own part. The layer mask from `C019CDA4` is not decoded; the plugin links every layer, PIANO included, as the manual says.
- ~~REVERB STAGE without CHORALE still plays dry; it is the most common reverb type stored in the played layers (380 of 1115, enabled or not).~~ Done 2026-12-04 by ticket 22 (type 6 on type 7's tap block).
- The purpose of the two FX units per layer (phase 1) stays open; MST CLK, TAP/SET, LAYER EFFECTS ON are not built.

## Follow-up: the rack's cost (2026-12-04)

The user asked for both remaining levers. Tags: VERIFIED (a test, or the source), INFERRED (follows from verified facts), ASSUMED (a choice).

### SPRING in lanes, word for word

- **What:** the SYNTH layers step a host frame at a time each, so their 4-frame blocks fill together. Their chains run together, and the chains on REVERB SPRING run their SPRINGs side by side on one 4-lane AVX machine (`SpringLanes` in `source/fx/spring.h`, `rvb::LaneMachine` in `source/fx/rvb_lanes.h`). The generated steps are templates on the machine (`tools/fx_reverb_import.py`).
- **Grouping:** lanes run together while every context word the core reads as one is equal (`kShared`: ring positions, region bases, tap offsets, pass count; read off `spring_steps.h`'s `rd` and `uniform` sites by hand, INFERRED complete for nd-matrix-1 88cceab). A lane loaded while others run starts its empty rings at their positions. That an empty ring's phase changes no output word is VERIFIED by `fx_reverb_lanes_test`.
- **Every word unchanged** (VERIFIED): layer-A hashes 50af94da5e5a02aa and 00f31279aee8cd9e (`panel_audio_test`), `fx_routines`, `fx_mod2`, `fx_rate_match` (GLOBAL bus and OFF tail included), `kPassageWordsHash`. Suites: tests 36/36, plugin 40/40.
- **New test** `fx_reverb_lanes_test`: three lanes against three `Spring`s alone over 6000 calls, with a lane joining late, a lane of type 1, amounts with and without settle, a lane idle for 500 calls and a reload. Result: 0 of 126 400 words off. Seen failing: two lanes' frames swapped on one call give 42 433 words off.
- **PIANO keeps its own SPRING** (INFERRED: its blocks come on the host rate's schedule, one at a time, not in the SYNTH layers' lockstep). Lane 3 is unused.
- **Under GLOBAL REVERB** no layer runs its own REVERB (VERIFIED: `Rack::apply`), so the SYNTH layers run one after the other as before, and the bus sums them in the same order.
- **Not done, noted by review:** a lane that comes back from idle keeps its frozen ring positions and runs in its own group until reloaded (correct, slower); the SYNTH `Reverb`s still allocate an unused scalar `Spring` each (memory only); `kShared` is typed by hand, not emitted by the generator.

Bench (scratch `bench21.cpp`: 48 kHz, 512-frame blocks, three layers x 16 voices SUPER UNISON 3, every chain loaded with SPRING; median of 7, before and after run alternately twice). The idle case leaves layer C ON with its chain loaded and no note, and times the fourth second.

| Case | Before (d31485b) | After commit 1 |
|---|---|---|
| Sections alone | 16.9 / 17.2 % | 17.1 / 17.4 % (noise) |
| Sections + rack, every chain loaded | 40.8 / 41.4 % | 32.9 / 34.8 % |
| The same under GLOBAL REVERB | 28.1 / 28.4 % | 28.4 / 29.6 % (no lane runs) |
| Every chain loaded, layer C idle | 35.6 / 35.7 % | 27.3 / 28.9 % |

### An idle layer's chain skipped, ON or OFF

- **Rule** (`Rack::setLayerVoiced`, one rule in place of the OFF skip): a layer with no voice sounding has its chain passed over once its input and output have stayed under 1e-6 for 122 876 F frames (threshold and window ASSUMED, unchanged). An OFF layer is one case: its voices are released, then none sounds. The processor sets the flag each span from `activeVoices() > 0`, and below 44 kHz, where no SYNTH voice renders, a layer counts as voiceless. PIANO's chain always runs.
- **Which words change, and when** (VERIFIED by `fx_rate_match_test`): none until a layer has been voiceless and silent through the whole window. In the test, the rested layer's words equal the never-rested layer's up to host frame 554 560, where it rests, and differ after (0.301 at most). While a chain is skipped its units' state stands still, LFOs included, so a note after such a rest meets MOD 1 and MOD 2 at the phase where they stopped. The user accepted that change.
- **No golden moved** (VERIFIED): layer-A hashes, `fx_routines`, `fx_mod2`, `kPassageWordsHash`, the rate-match goldens. The rendered tests sound held layers, or stop before the window.
- **Tests, each seen failing:**
  - A held layer is never skipped: a voiced layer with silent input stays running past the window; the same layer voiceless goes idle (the failing input). The resume test's never-rested layer also never goes idle.
  - A layer that went quiet resumes cleanly. Clean means every frame finite, under 1e-5 between the resume and the new input (nothing stale let out), and the resumed peak between 0.5x and 2x a never-rested layer's (0.94 and 1.05 measured; the frozen LFO phase moves it). Seen failing on a NaN, a stale -80 dB frame, a 0 dB burst and a layer that stays silent.
  - Suites: tests 36/36, plugin 40/40.
- **Not done, noted by review:** PIANO could rest by the same rule from `pianoPlayer_.activeVoices()` (the user's call; out of this scope).

| Case | Commit 1 (c083a68) | Commit 2 |
|---|---|---|
| Sections alone | 20.8 / 19.1 % | 19.2 / 17.8 % (a noisier machine this round) |
| Sections + rack, every chain loaded | 38.2 / 38.1 % | 36.1 / 35.2 % (no layer idle: noise) |
| The same under GLOBAL REVERB | 31.9 / 31.7 % | 31.4 / 31.8 % |
| Every chain loaded, layer C idle | 32.2 / 33.3 % | 28.7 / 26.8 % |
