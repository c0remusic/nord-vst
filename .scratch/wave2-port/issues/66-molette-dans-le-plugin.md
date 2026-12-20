# 66 The Wave 2 wheel directions in the plugin (design)

Type: design
Status: resolved (built 2026-12-11 with the three recommended choices, the user's word)
Blocked by: 65

## What the firmware does (ticket 65, run + listing)

- Three switches, `OscWhlDir 0xAE`, `FltWhlDir 0xC2`, `LFOWhlDir 0x9F`. At 1 the mod wheel moves
  its knob from its value k toward 127: `x = (k << 16) + w ((127 - k) << 16) / 128` (16.16, w the
  wheel's CC 0..127), then the knob's own encoding of x. At 0 the wheel does nothing to that knob.
- The knobs: OSC CTRL (shape word), FILTER FREQ (cutoff base), LFO AMOUNT (CC 78's amount).
- They do not combine freely: the mask (filter 1, osc 2, LFO 4) goes through the table
  `0xC01D3430` = {0, 1, 2, 4, 3, 1, 3, 4}, so the wheel drives filter alone, osc alone, LFO alone,
  or osc and filter. LFO + filter gives filter; LFO + osc gives LFO; all three give osc + filter.

## What the plugin has

- The three knobs exist per layer: `synth.<l>.osc.ctrl`, `synth.<l>.filter.freq`,
  `synth.<l>.lfo.amount`. Each reaches the Stage 4 section as a byte 0..127
  (`PluginProcessor.cpp` `byte()`, after `morphedValue`).
- The Stage 4's MORPH already moves those three knobs with the wheel: `morphed()` adds
  `depth * wheel` per program (imported from Stage programs, `StageImport.h` `kMorphs`), clamped
  to 0..1. A Wave 2 direction is a different law: always toward the top, by `w / 128` of what
  is left, whatever the knob.
- Wave 2 options so far (amp and filter SUSTAIN, INV ENV, OSC ENV MODE) are per-layer host
  parameters, host only (no rack part), OFF by default, so every Stage 4 program plays bit for
  bit as before.

## Proposal

1. **Port** `source/synth/w2_wheel.h`:
   - `wheelTargets(bool filter, bool osc, bool lfo)`: the firmware's mode table, returns which
     of the three knobs the wheel drives;
   - `wheelMoved(int k, int w)`: x in 16.16, as the ARM computes it (integer, truncating
     division).
2. **Goldens and test** `tests/w2_wheel_test.cpp` on `docs/research/data/wave2/wheel.json`,
   captured by a `tools/wave2/w2_wheel.py` from the ARM runs of ticket 65 (the carrier on CC 12):
   - the 30 cutoff words and 25 LFO words of ticket 65 through `wheelMoved`, the cutoff words
     through the image's table `0xC01D3024` (the test carries that table as the oracle's encoding:
     the plugin's FREQ keeps the Stage 4's law);
   - a new run per mask value 0..7 (8 runs), recording which of the three words the wheel moves:
     the mode table checked on the device, not only read in the listing.
   - Spoils: `x = k + w`; the division by 127; one table entry swapped.
3. **Plugin**: three per-layer toggles, host only, OFF by default:
   `synth.<l>.osc.ctrl.wheel`, `synth.<l>.filter.freq.wheel`, `synth.<l>.lfo.amount.wheel`
   (names to fit `tools/compose_panel.py` / `emit_layout.py`, which generate `PanelLayout.h`).
   In `byte()` for those three knobs: when `wheelTargets` says the wheel drives this knob,
   the byte becomes `lround(wheelMoved(k, w) / 65536)`, k the byte the knob gives today, w the
   wheel's CC (`morphSource(wheel) * 127`, rounded). `analog_section_test` holds OFF bit for bit.
4. **Import**: Stage 4 programs have no such field; an import leaves the toggles as they are, as
   it leaves SUSTAIN, INV ENV and OSC ENV MODE (as built: the import writes only the fields it
   reads).

## Built

- `source/synth/w2_wheel.h`: `wheelTargets`, `wheelMoved`, `wheelByte`.
- `tools/wave2/w2_wheel.py` -> `docs/research/data/wave2/wheel.json`: three sweeps (27 words
  each, knob 0, 40, 100, 127 under the wheel at 0, 16, ..., 127) and the eight masks, from the
  booted ARM with the three directions carried by CC 12, 13, 14.
- `tests/w2_wheel_test.cpp` (ctest `w2_wheel`): 27 / 27 / 27 words and 8 of 8 masks. The
  oscillator's encoding, read only to 1e-6 before, is bit for bit `x * float32(1 / 127) - 0.5`
  in float32. Negative controls: `x = k + w` (24 filter words differ), free combinations
  (3 masks differ).
- Plugin: `synth.<l>.osc.ctrl.wheel`, `synth.<l>.filter.freq.wheel`, `synth.<l>.lfo.amount.wheel`
  (`tools/emit_layout.py`, host only, OFF), applied in `PluginProcessor.cpp` to the three
  knobs' bytes after MORPH. `panel_audio_test`: FREQ 13 under the wheel at 127 plays as FREQ
  126 sample for sample; OFF, or the wheel at rest, plays as before; LFO + FILTER drives the
  filter alone.

## The three choices (the user's: the recommended ones)

1. **With a Stage MORPH on the same knob.** (a) Recommended: apply the Wave 2 move after MORPH,
   k = the morphed byte, so an imported program's MORPH still works and the switch adds the Wave 2
   law on top. (b) The switch replaces MORPH's wheel depth on that knob (the Wave 2 has no Stage
   MORPH on these knobs).
2. **Combinations.** (a) Recommended: the firmware's table (LFO + filter gives filter only, and so
   on), as the hardware plays. (b) Three independent switches, a plugin choice that the Wave 2
   never had.
3. **Resolution.** (a) Recommended: round x to the byte the Stage 4 section takes (the section's
   knobs are bytes everywhere, FREQ through its own knob law). (b) Pass x with its 1/65536
   fraction, which means widening three of the section's inputs to float: a larger change, for a
   difference of less than one knob step.

ASSUMED in every option: the Wave 2's wheel law on the Stage 4's knob encodings (the plugin's
FREQ is the Stage 4's cutoff law, not the Wave 2's table), as SUSTAIN runs the Wave 2's ADSR at
the Stage 4's pass rate.

## Not in this design

- A rack part (the panel is the Stage 4's; the three dials are taken), as for SUSTAIN.
- CC 109, the LFO's destination word on the Wave 2: the plugin's LFO has its own DEST list.
- The targets (`0x69`, `0x6B`): a slot-group rule, parts out of scope.
