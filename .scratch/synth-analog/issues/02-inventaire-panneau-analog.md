# 02 Inventory of the Stage 4 SYNTH panel in ANALOG mode against the engine's parameters

Type: research
Status: resolved

## Question

Which controls does the Stage 4's SYNTH section carry in ANALOG mode (manual,
`docs/effects-spec.md`-style reading of `docs/references.md` sources, the four
user photographs under `content/reference/stage4/`): oscillator types and their
list, WAVEFORM SELECT, OSC CTRL / mod, filter types, envelopes, LFO, voice modes,
arpeggiator, and their SHIFT functions? For each, which nd-matrix-1 parameter
(`synth_params*.rs`, `synth_types.rs`) and which 0..127 law (`fw_knob_laws.rs`)
drives it, and which of them nord-vst's panel already has (`source/plugin/PanelLayout.h`,
`synth.*`)? Answer as a table: control, Stage 4 options, nd-matrix-1 parameter
and law with provenance, on nord-vst's panel today (yes / no / as SAMPLES only).

## Answer

The ANALOG panel has about 45 controls in 7 blocks: mode and layers, oscillators, filter, amp,
LFO, voice and vibrato, and arpeggiator/gate. Each has a firmware `Edt_Syn_*` id with its range
in nd-matrix-1. The knob laws for ADR, glide, cutoff, resonance, Osc Ctrl, the two Env Amts,
tuning, KBD TRK and vibrato rate are VERIFIED in the ARM harness. LFO amount, drive and unison
are silent there. nord-vst has 10 of these with the Stage 4 function. Five more exist only in
Electro/SAMPLES form: select/model, ADR knobs, 3 of 6 filter types, 3 of 5 vibrato modes and
KB zone. The rest are absent, including MODE, TYPE/CAT/WAVE, OSC CTRL, the oscillator
envelope, the LFO and the whole arpeggiator.

Open points:
- `kFltType` 3 = LP+HP is inferred.
- Which of FM-H and FM-I is `kOscBank` 1 and which is 2.
- The value order of `kVoiceMode` and `kMode`.
- Vibrato Dly Time: the firmware has 0.1–3.0 s, the manual four values.
- The panel prints SECTION where manual v1.6X says GROUP.

Findings: [research/02-inventaire-panneau-analog.md](../research/02-inventaire-panneau-analog.md).
