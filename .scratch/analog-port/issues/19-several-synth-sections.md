# 19: Several synth sections, as the Stage 4's layers

**What to build:** The plugin plays up to three synth layers at once, each with its own oscillator, filter, envelopes, LFO, voice mode and arpeggiator, so an imported Stage program with two or three synth layers sounds whole.

**Blocked by:** 15 Stage program import for ANALOG, 17 A stereo SYNTH section

**Status:** done (2026-12-03)

Why (user, 2026-12-02): ticket 15's census found 98 of the 205 factory programs with oscillator layers use two or more; 117 of 287 synth programs use three layers. The user wants several sections rather than one layer played.

What is known:

- One section costs about 15 % of a core at the worst case (ticket 12's bench); three would be about 45 %.
- The firmware's layer fields: `layerLevelSynX` (7 bits, three morphs), `layerPanSynX`, `layerEnableSyn_I` / `_II` (a 3-bit mask per scene), `sectionEnableSyn_I` / `_II`.

Open:

- How the voice pool is shared between layers on the Stage 4 (one pool across layers, or one per layer), from the firmware.
- How the panel shows and selects the layers (the Stage 4's layer buttons): the user's call.
- The CPU budget for three sections.

- [x] Two and three layers of a factory program play together, each held to the single-section render of that layer
- [x] The layer level law and pan from the firmware, or marked ASSUMED
- [x] The worst-case bench measured with three sections; the overrun goes to the user
- [x] Panel gate and every suite green; /code-review, /simplify and an architecture review before the commit

## Phase 1 research (2026-12-03, read-only, scratchpad `t19/`)

- **Voice pool:** one index space of 48 synth key slots (table `0xC05495C8`: slots 0..15 PNO core 2, 16..31 ORG core 1, 32..47 ORG core 2, at `DM(0xC1DCC + i % 16)`; the sender skips slots above 47, `0xC01D0608`; builder `0xC01D04FC`), VERIFIED by listing and nd-matrix-1's `arm-chan-tables.csv`. Every core gets every strip word, so any slot can play any layer (INFERRED). The layers share the pool, INFERRED strongly: the 3-layer chord run (`keydown-synth-c4e4g4.script`) fills consecutive slots A-C4, B-C4, C-C4, A-E4, ..., the layer in the word's top bits. The allocator `0xC01DD798` (called from `0xC01E31C8`) walks lists of 48 and 56 (SAMPLES probably a second pool of 56, INFERRED); the stealing rule is not decoded. nord-vst's 46 is the product figure (ASSUMED); the firmware has 48 slots. Settling the stealing rule: an ARM-only harness run on a rebuilt booted SRAM (about one day; a synth note reads nothing back from the DSP, so the ARM decides alone).
- **Layer LEVEL:** handler `0xC011BB48` (ids 0xA4..0xA6) stores (v/127)^2, mute sentinel at 0 (nd-matrix-1 D87, VERIFIED run); sent to the FX core's per-layer input-bus gains (structure VERIFIED on the piano rows, synth rows INFERRED). nord-vst already applies (v/127)^2 for layer A.
- **Layer PAN:** -60..60, two words `DM(0xC1390)` / `0xC1391` to the synth DSP (nd-matrix-1 `synth-knob-laws.csv`). Law fitted on all 120 sent values, max error 5.9e-8: L = (1-x)(3+x)/3, R = (1+x)(3-x)/3, x = v/60; centre unity, hard side 4/3 (about +2.5 dB), L^2+R^2 from 2.0 to 1.78. Where it applies is INFERRED: the per-layer node block (stride 0x50) beside the arp gate words, whose consumer scales the layer's summed bus, so most likely the layer's left sum times L and right sum times R after the voices; pan 0 leaves ticket 17's output alone. B and C's words not captured.
- **Per layer in the firmware:** arpeggiator (one clock and pattern object per layer), LFO and vibrato, KB zone (split points common), KB HOLD, morphs, octave, voice mode, glide; one FX part per synth layer (`fx-contexts.md`, VERIFIED constructor). Open: `effectsSectionModeSyn`, the Multi-layer flags (`multiLayerArp`, `multiLayerLFO`, `multiLayerFlt`).
- **nord-vst seams:** one `AnalogSection` member, with its own slots, groups, decimators, `GroupPool` (2 workers), `KeyState`, `Lfo`, gain and settings; the processor holds one `KbHold`, one `Arpeggiator`, the rack (SYNTH = rack layer 1, `Rack::kLayers` = 2). `synth.a/b/c.level`, `.ladder`, `.on` exist in the layouts; only `synth.a.level` is wired. The import drops every layer after the first enabled one, scene II, pan, KB ZONE and per-layer FX. Bug: an enabled section with an empty mask loads silent, where the firmware plays layer A (nd-matrix-1 `engine-routing.md`; RevK Burning Lead, 70s CP Strings).
- **Bench:** the 19 % budget is the whole work on one thread (`analog_section_test` with workers 0), a total. Three independent sections: about 53 % (ASSUMED). A shared cap across sections: about 24 to 27 % (ASSUMED), still over.
- **Census (RevK, scene I):** 106 programs with no layer, 109 with one, 62 with two, 107 with three. The 445 layers of the 169 multi-layer programs: 276 ANALOG, 169 SAMPLES (3 ANALOG 59, 2 ANALOG 29, 3 SAMPLES 26, mixed 34, 2 SAMPLES 21). Differing between layers (2-layer / 3-layer programs): KB zone 14 / 22, level 49 / 102, octave 15 / 51, voice mode 11 / 17, a pan other than 0 on 64 of the 445 layers.

## Decisions (user, 2026-12-03, on the phase 1 research)

1. Voice pool: run the ARM harness first (rebuilt booted SRAM, 2 or 3 layers, 47 to 60 keys, the slot and data words logged) to read the stealing rule and settle 48 against 46; then build the shared pool on the firmware's rule.
2. Panel: focus, as the hardware. A / B / C ON buttons and a FOCUS selector; the knobs edit the focused layer; host parameters `synth.a.*`, `synth.b.*`, `synth.c.*`; saved states break, no migration.
3. Effects: layers B and C go through the SYNTH chain for now; their own chains are a later ticket.
4. Fold in: an enabled section with an empty mask plays layer A, as the firmware does.

## The voice pool, from the ARM harness (2026-12-03, scratchpad `t19h/`)

Booted state rebuilt from `Update Nord Stage 4 OS v1.66.zip` (`ns4_os_unpack.py`, 6 segment checksums pass, `bank0_CODE.bin` byte-identical to `content/firmware/ns4_bank0_CODE.bin`) and nd-matrix-1's `arm_zone_capture.prepare` (settled snapshot from CODE and SRAM, no EEPROM needed for synth zones 4..6). Rebuild check: `keydown-synth-c4e4g4.script` reproduced byte for byte. Runs: `t19h/pool.py <exp>`, logs `log_<exp>.txt`. Limits: the boot default program (voice mode presumably Poly, ASSUMED); 1 tick = 1 ms (the harness's figure, ASSUMED); the DSP readback answered with chosen values.

- **Shared pool, VERIFIED:** one pool across the layers; each enabled layer of a key takes its own slot, any slot any layer (layer in bits 6..5 of the key word). A held key can lose one layer and keep the others (`log_fill3`, `log_rel3`).
- **Size 48, VERIFIED:** the first steal at key 49 with one layer, 25 with two, 17 with three (`log_asc1/2`, `log_fill3`). No 46 anywhere; the product figure stays ASSUMED.
- **Allocation, VERIFIED:** idle slots first, in order 0..47; a slot never returns to idle after first use, even 10 s after its release with the DSP answering 0 (`log_free1`; INFERRED for hardware). The brief's `0xC01DD798` is never called on this path (purpose open); the path is `0xC01E7610` → `0xC01DD69C` → the score method `0xC01DF1CC` (score at group +0x48), an ascending sort (`0xC01DD3B4`), the lowest stolen. The victim gets a kill word, flags `0x0C` (bit 2 over the normal off's `0x08`), then the new on-word. The scoring reruns for each layer of the key.
- **A steal reads the DSP back:** `0xC01B1840` reads `DM(0xC1DDC..F)` on the three synth cores into one signed byte per slot (`0xC05A4AB0`, voice j at byte `[0,4,1,5,2,6,3,7,8,12,9,13,10,14,11,15][j]` of each 16), negative read as 127 (VERIFIED, `log_ped1`, `log_lvlneg`). This corrects nd-matrix-1's `dsp-to-arm-return.md` s4 (e) for the steal. The byte's meaning on the DSP is INFERRED: a voice level 0..127.
- **Score, VERIFIED by runs** (`lvl0/lvl1/lvlneg/prot1/prot3/dup1/dup2/ped1`; held notes 30 s old at level 100 predict 70700, the run reads 70700.8):

  ```
  A = max(60000 - (now_ms - t_on), 0) / 600          // 100 fresh .. 0 at 60 s
  s = (100 - A) * L + 256 * A                         // L: the DSP byte
  if not released: s *= 4 if its key is down, else 2 if the pedal holds it
  if lowest or highest note of its layer among voices with L > 1: s *= 8
  n = voices on the same (layer, note); if not the loudest of them: s *= {1, 1, 0.25, 0.125, 1/64}[min(n, 4)]
  victim = argmin s (ties arbitrary: the sort is not stable)
  ```

- **Released voices (VERIFIED):** x1 against x4 held and x2 pedal, so they go first in practice, oldest first, but not absolutely: a held note 60 s old below level 64 scores under a fresh release. A key pressed again after its release takes a new slot, the old voice keeps releasing; a second note-on of a held key does nothing.
- **Seen in the listing, not triggered:** `FLT_MAX` (never stolen) when group +0x3C == 1 (a voice starting, INFERRED) or the caller's flag with +0x41 == 0; `[keystate+8]` == 1 gives x0.5 and skips the edge protection; `[g+0x40]` gives x8.
- **Open:** what sets +0x3C, +0x40, +0x41 and `[keystate+8]` (arp, KB HOLD, MONO, LEGATO?); other voice modes, UNISON; `0xC01DD798` (lists of 48 and 56) and the 120 ms gate `0xC01DEAFC`; the DSP's level word and its scale; how fast the kill bit cuts; a 240 ms level cache at obj+0x198 (INFERRED).

## Built (2026-12-03)

Decisions 1 to 4 are followed, with one seam where decision 2 meets the panel (below). The spec's "Several sections, ticket 19" section in `docs/synth-spec.md` lists each claim with its tag.

- **The pool** (`source/synth/voice_pool.h`): 48 slots, the allocation and the steal score of the harness above, the sort the firmware's libstdc++ introsort with its tie order. `tools/ndm1_voice_pool_oracle.py` reruns the harness as a repo oracle and writes `tests/golden/synth_voice_pool_oracle.h` (14 scenarios, 87 steals); `synth_voice_pool_test` holds the pool to it word for word, seen failing on two swapped levels (7 off). Two findings against the research note: the clock is the arpeggiator's 24 kHz counter, so the age ramp is 2.5 s, not 60 s; and the `FLT_MAX` rule for a starting voice is not applied, because the harness scored a voice started for the same key normally (819200), which the rule would have hidden. The level byte is round(127 x the amp envelope level), ASSUMED with the user's approval.
- **The layers** (`source/synth/synth_layers.h`): three `AnalogSection`s on one pool and layer A's workers. A section is the pool's owner of its voices (`VoicePool::Owner`: level, hold, kill); its local voices pack into its first groups. Alone, a section keeps a pool of its own, so every existing test runs unchanged. A second note-on of a held key does nothing (the harness), and a prepare now clears the keys too: a key left down across a prepare refused its next note-on.
- **Level and pan**: (v/127)^2 per layer; pan L = (1-x)(3+x)/3, R = (1+x)(3-x)/3, x = v/60, on the layer's sum (placement INFERRED). Pan 0 is exactly 1. `kPassageWordsHash` moved anyway, for the pool: the passage reaches 48 voices and steals, and the duplicate note-on rule applies. It is rebaked with the reason; without the duplicate rule it reads 60a3597edac574a0, still not the old value. This deviates from the brief's "must not move", for the pool and not for the pan.
- **Panel** (decision 2): host parameters `synth.a.*`, `synth.b.*`, `synth.c.*` (`tools/emit_layout.py` `SYNTH_LAYERED`, 273 parameters), A, B, C ON and LEVEL on the existing faders and buttons, and `synth.focus` (A, B, C) choosing which layer the SYNTH knobs, lamps and display dials edit (`panel::focusedId`, `layeredId`). **FOCUS has no place on the rack without a layout decision**, so it is a host parameter plus the bridge (the editor's `focus()`, `RackGesture`), and the drawn panel is unchanged. Where the selector goes is the user's call.
- **Processor**: per-layer parameters, KB HOLD and arpeggiator; a note-on reaches the layers whose ON is lit, a note-off and the pedal every layer; ON put out releases the layer (ASSUMED). The arpeggiators step together a tick at a time, so their steps reach the layers in time order. Each layer holds its own sample (`sample.a`, `.b`, `.c` in the state). Saved states break: a state from before opens SYNTH on its defaults (decision 2, no migration).
- **Import**: every layer scene I enables, with its settings, LEVEL, PAN and Morphs, its ON lit; a section on with no layer lit plays A (decision 4, 4 factory programs). A layer off is imported but keeps its sample. KB ZONE is not read. `tests/golden/ns4p_import.tsv` now has a row per played layer (1329 rows, 768 programs), from `tools/ns4_import_expect.py`.
- **Effects**: B and C go through the SYNTH chain (decision 3). Their own chains are ticket 21 (`21-per-layer-synth-effects.md`, needs-triage).
- **Acceptance checks**:
  - `stage_import_test`: 27 two-layer and 43 three-layer RevK programs played together equal the sum of each layer played alone, worst 6.9e-7 of the peak. It fails at 303 times the peak when a layer's note-on releases layer A. Every played layer sounds alone (316 of 316), and every layer loaded silent stays silent.
  - `analog_section_test`: two and three layers equal the lone sections word for word (0 of 7200 off, 7200 with B's pan left out).
  - `panel_audio_test`: B's and C's ON add their sound, and their FREQ moves it through SYNTH FOCUS. It fails with every layer read from A's parameters, and with B's and C's ON skipped. ON put out lets go of the keys KB HOLD keeps. A version 2 state opens A on.
- **Latency** is unchanged: the rack's latency does not depend on the layers, and the section's is the most of its layers' (the same as one layer's in one mode).
- **Bench**, `analog_section_test`, workers 0, median of five alternating runs against master 9965d67 (budget 19 %):
  - one section, worst (LP M, SUPER 0): 15.77 % before (46 voices), 15.94 % after (48 voices);
  - three sections of 16 voices, the pool's 48: 16.65 % before (three independent sections), 16.61 % after (three layers, one pool).
  - Nothing was cut. One `GroupPool` serves the three layers (layer A's).
- **Suites**: tests tree 33/33, plugin tree 37/37.
- **Panel gate**: `layout_check` PASS (no collision, crowded, overflow, misaligned or orphan; holes 9.4 % and 4.6 % of SYNTH, the layout unchanged by this ticket), `painter_check` flat PASS (93.3 % ink agreement), `painter_check --table` PASS on the skinned render, `emit_layout --check` and `emit_rack --check` match. `emit_mockup.py` rewrites two committed `.scratch/nord-plugin/design` mockups with plate positions that differ from master's; that drift predates this ticket and was not committed.

Reviews: /code-review found five problems, and all are fixed:
- old states opened silent;
- ON put out kept a held layer playing;
- a state naming no sample kept the old one;
- the import loaded samples for layers it does not play;
- the pan range was retyped in three places (now `AnalogSection::kPanSteps`).

/simplify brought:
- one `panel::layeredId` for the id rule, used by the focus, the import, the processor and the Morph keys;
- one `setLayerInstrument` for the sample swap;
- `stopAll` through `kill`;
- `silence` without the note.

Left open:
- applyPanel still builds a String per morphed knob, now for three layers (a pattern older than this ticket), and runs again on every CC;
- an idle layer still renders (about 0.1 % of a core each);
- `AnalogSection` chooses its own pool or a shared one by pointer, rather than always being given one;
- the two focus axes (FX FOCUS and SYNTH FOCUS) are two branches rather than a table;
- `loadSample` without a layer follows SYNTH FOCUS;
- host parameter labels repeat the part's (two `SYNTH A ATTACK`, the amp's and the filter's), as the unlayered ones did.
