# 15: Stage program import for ANALOG, and the P block

**What to build:** A Stage program read by `.scratch/ns4p-import/` plays its ANALOG fields through the engine. This ticket then checks whether imported programs need the real P words (nd-matrix-1's OQ22) rather than the EMPIRICAL fit, and says what is still unknown.

**Blocked by:** 04 Filters, 05 WAVEFORM SELECT, SHAPE and SHAPE SINE, 06 SYNC and SUB OSC, with the osc envelope, 07 SUPER and MULTI, 08 WAVE bank, 09 Firmware FM, 10 The engine waves, and the per-wave level table, 11 SAMPLES through the shared voice, at F, 12 Voice modes, 13 LFO, 14 Arpeggiator

**Status:** done (2026-12-02)

- [x] A set of imported factory programs plays its ANALOG settings (the import, below)
- [x] The P-block question is answered, or written down as still open, with what it would take (Phase 1: not stored in a program)
- [ ] Every stage ported here is word-identical to nd-matrix-1's per-stage goldens or Python bit-exact models, and the check is seen failing on a known-bad input first
- [ ] `panel_audio_test`: a note sounds, and each new control moves the sound; the check fails with the new unit skipped
- [ ] Latency measured by impulse response, unchanged or re-aligned across the layers
- [ ] Panel gate green (layout_check, painter_check flat and --table, emit_layout --check) and every suite green
- [ ] The worst-case bench (the 46-voice pool at 2F, 48 kHz) stays under the budget fixed by ticket 03, or the overrun goes to the user
- [ ] Before the commit, /code-review and /simplify run on the diff, and when it spans several blocks (voice, filter, decimator, rack, panel) an architecture review too (the codebase-design skill: depth, seams, locality)

Plan: `.scratch/synth-analog/map.md` and its tickets 05, 06, 07, 08 and 09. Source rule: a direct port of nd-matrix-1's firmware routine, held to its goldens; an engine-only part only where ticket 05 takes it.

## UNISON on WAVE (from ticket 12, user 2026-12-01)

UNISON does nothing on WAVE yet: which P words the WAVE stage reads is not traced (OQ22, the P block). Once this ticket opens the P block, apply the WAVE stage's UNISON variant words as ticket 12 did for the other stages, held to the oracle.

## Phase 1 research (2026-12-02, read-only)

Scratch: the session scratchpad `t15/` (decoder `scripts/`, census `data/census_*_revk.txt`, corpus under `corpus/`). Corpus: `Nord Stage 4 Program Banks Rev H.zip` and `Nord Stage 4 Factory Restore RevK v1.66.ns4b` from Downloads, 384 programs each; every file passes the block-chain walk. `content/ProgramBanks.zip` holds Electro 6 programs, not Stage 4.

**The P block is not stored in a program.** The ARM writes the P words from a firmware table chosen by the wave type and two pending words (a, b); no knob changes a ratio, weight or gain (VERIFIED by run in nd-matrix-1's `synth-p-writer.md`, `data/synth-p-words.csv`, 74 types, a and b 0..4). An import needs (bank, cat, wave) for the type and `oscUnison` for (a, b). OQ22's "WAVE bank P words" looks stale: the CSV has type 54 (WAVE): ratios 1, 1; weights a = 1, b = 0; P[16] = 0.25; with UNISON variants (b = 1..3 detune pairs on oscillator a; a = 1 rotation 0.924 / 0.383; a >= 2 adds oscillator b, P[16] = 0.1768). Our port and nd-matrix-1's `fw_wave.rs` still use the placeholder (0.5 / 0.5, no P[16]). Applying the words: timbre unchanged at UNISON OFF, WAVE level 1.0 to 0.4 (about -8 dB), UNISON on WAVE works. That the words do not depend on which of the 46 tables is selected is inferred (the table id travels in strip word 4).

Still EMPIRICAL or ASSUMED after an import: GAIN_PER_P16 = 1.6 (one saw clip); the 0.4 level of the Other and FM rows; the UNISON level to (a, b) = (n, n) mapping (196 of 364 factory oscillator layers use UNISON 1..3); the FM wave to operator ratio link.

**Factory usage (RevK):** 364 oscillator layers in 205 programs (SAMPLES: 215 layers in 119). 124 programs run fully on ported firmware stages; 28 contain a wave not selectable here (SHAPE Saw: 26 layers in 20 programs, nd-matrix-1 has a 320/320 model; SUPER Organ / Saw Bright / Square Bright: 8 layers; SYNC Pulse 33: 2); 23 add FM; 11 use an engine wave; 10 a WAVE layer; 9 need UNISON on PURE or MISC (ticket 16). 98 programs have 2 or more oscillator layers; the plugin has one synth section.

**Field map, the mismatches:** `vibMode` firmware order Off, On, Delay, Wheel, After Touch, Pedal (0xC02CDF6C) maps to ours by [0, 1, 3, 2, 5, 4]; `oscBank` 0 ANALOG, 1 FM-H, 2 FM-I, 3 WAVE needs a map to TYPE / CAT; (cat, wave) map by `kWaves[].firmwareCat` / `firmwareWave`, not panel position. Missing in Settings: `oscTuneCoarse` / `oscTuneFine` (70 layers non-zero), `ampEnvVel` (218 of 364 layers use 0, `adr.h` hard-codes 3), `fltEnable`, layer level (`synth.a.level` not wired; law contested), `fltDrive` (103 layers, not ported), LFO and arp fields (tickets 13, 14), layer pan (ticket 17). Rev H stores `vibDly` raw 0 in all layers (RevK DLY layers hold 7). Morphs: 106 layers use one.

**Settling the open items:** WAVE words: no oracle run, goldens from nd-matrix-1's `synth_stage_wave.py`, the old 0.5 / 0.5 must fail (one session). UNISON to (a, b): recall factory programs with UNISON 1..3 through `arm_dsp_capture.py` and read the pending words (minutes of runs, about half a day to rebuild nd-matrix-1's `bank0_SRAM`, settled snapshot and EEPROM). SHAPE Saw: port the 320/320 model plus one oracle run off shape 0.5. SUPER 2..4 and SYNC Pulse 33: a strip-word capture, outcome unknown. Levels and DRIVE: hardware clips or a firmware port.

Proposed commit order: layout header and decoder with a corpus check; `.ns4p` reader with version conversion; tune, `ampEnvVel`, FILTER ON, layer level in Settings; WAVE on the type-54 words with UNISON; SHAPE Saw (if agreed); the import mapping and an audio check on factory programs; LFO and arp fields after 13 and 14; regenerate `unison_variant_tables.h` if the harness run differs from (n, n).

## Decisions (user, 2026-12-02)

1. Several layers: the plugin gets several synth sections (ticket 19). Until then the import plays the first enabled layer and names the others.
2. Waves not selectable: find them, not stand-ins. SHAPE Saw is ported from nd-matrix-1's 320/320 model. SUPER Organ / Saw Bright / Square Bright and SYNC Pulse 33 go to a code-only research run (strip words of types 24..26 and 31..32). Until found, such a layer loads silent and named.
3. WAVE type-54 words: apply them (user, after asking whether -8 dB is normal: it is; today's WAVE level 1.0 is FITTED's idle placeholder, while every single-oscillator wave sits at GAIN_PER_P16 x 0.25 = 0.4). SAMPLES shares WAVE's level row in `wave_level.h` and must keep its 1.0: split the row.
4. UNISON to (a, b): the user asked whether the Nord Lead 2X could settle it. It cannot: the mapping is a Stage 4 ARM table, and the 2X is another engine. First try reading the routine that turns the UNISON knob into (a, b) in the Stage 4 ARM image with nd-matrix-1's code-only unicorn method (as ticket 14 did), before rebuilding the full capture harness.
   Answered (code-only run, 2026-12-02, scratchpad `t15b/unison_run.py`): (a, b) = (n, n) for ANALOG is VERIFIED. The listener `0xC0115478` reads `Edt_Syn_kOscUnison` and `Edt_Syn_kMode`, then the layer switch `0xC0017088` case 6 stores b (strip + 0xA0) and case 7 stores a (strip + 0x9C), both from the table `0xC02BAB30` = {0, 1, 2, 3}. In SAMPLES mode a = 4, b = 0. ASSUMED: the getter returns the raw dial index (stubbed in the run). `unison_variant_tables.h` needs no regeneration.
   The missing waves (same run, `t15b/super_msgs.py`, `pdiff.py`): SUPER Organ / Saw Bright / Square Bright (types 24..26) differ from their siblings by a WAVE-registry table id (8 FullOrganPlus, 24 SawBright, 25 SqrBright, sent at `0xC01AE94C` / `0xC01AE9B4` / `0xC01AEA1C`) and gain P[16] 0.125; `Super24T` needs a `BandTable` parameter from `wave_bank`, no new stage (the DSP slot holding that table is ASSUMED, as for WAVE). SYNC Pulse 33 / Pulse 10 (types 31, 32) differ from SYNC Square by the pulse word `DM(0xC15AE)` (0.6667, 0.9 against 0.5) and P[16] (0.2, 0.25 against 0.175), from nd-matrix-1's CSV; `sync3Core`'s `kPulse = 0.5` becomes a per-type word, goldens from `synth_stage_sync3.py`. Both are parameters on ported stages.
   Follow-up decisions (user, 2026-12-02, after SYNC Pulse 33/10 and SHAPE Saw landed): the level rule GAIN_PER_P16 x P[16] applies to SYNC Square too (0.4 to 0.28, about -3 dB), replacing the special cases for SYNC 4 and 5; saved positions shifted by the inserted waves get no state migration (a personal plugin); the Wave 2 branch (arp_walk.h) merges now that ticket 14 is in, its walk unified with ticket 14's port of the same routine.
5. `ampEnvVel`: added and driven by the import; a fresh panel takes the firmware default 0 (hardware first; changes today's sound, reversible).
6. Rev H `vibDly` raw 0 converted to 7.
7. DRIVE: its own ticket (20).

## The import (2026-12-02)

Five commits on the worktree branch: the layout snapshot, decoder and corpus check (`tools/ns4_layout.json`, `tools/ns4_decode.py`, `tools/emit_ns4_layout.py`); the C++ reader with the 3.13 conversion (`source/ns4/program.h`, `ns4_program_test`: 768 programs to the Python digests); the Settings fields (tune, amp envelope VELOCITY, FILTER ON, layer LEVEL, host-only parameters but LEVEL); the import (`source/plugin/StageImport.h`, `importStageProgram`, `stage_import_test`); `docs/synth-spec.md` "Stage programs, ticket 15".

- Factory programs (RevK, 384): 159 sound through the import; 18 not judged (their LEVEL 0, or the arpeggiator on MST CLK at a rate too slow to step in the window); 108 have no SYNTH layer in scene I; 99 are SAMPLES layers whose sounds are not in `content/samples` (none of the corpus's resolves there), loaded silent and named. Every first layer's wave and VIBRATO match nd-matrix-1's wave tree and the firmware's mode order by name (768 of 768). No first layer needs a wave the panel lacks.
- `kPassageWordsHash` moved once, dbd103e9831cca6f to de7fd406e705b577, for the amp envelope VELOCITY default 0 alone (decision 5; 3 gives the old hash). A state saved before keeps 3.
- ASSUMED: the tune joins at a note's start as OCTAVE SHIFT does; FILTER ON off bypasses the filter (nd-matrix-1's engine); the layer LEVEL word multiplies the layer; the MST CLK divisions read as free rates.
- Not done here: the Morph depths are not in the saved state (predates this ticket); the program list is rescanned (recursively) at each PROGRAM step; the layer effects, KB ZONE, pan (ticket 17), DRIVE (ticket 20), several sections (ticket 19); the arpeggiator's stored pattern words and GATE.
