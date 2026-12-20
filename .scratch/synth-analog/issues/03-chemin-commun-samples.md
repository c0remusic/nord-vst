# 03 What ANALOG and SAMPLES share in nd-matrix-1's voice

Type: research
Status: resolved

## Question

In nd-matrix-1 (`synth/sample_osc.rs`, `synth_sample.rs`, `voice.rs`,
`render.rs`, `render_va.rs`), is the sample oscillator a source inside the same
voice as the ANALOG oscillators (sharing filter, envelopes, LFO, voices, arp), or
a separate path? Which parameters apply in both modes and which only in one?
And how does nord-vst's current SAMPLES player (`source/nsmp/player.hpp`) compare:
which of its stages (envelope, gain) would the shared voice replace? Answer with
the call path in nd-matrix-1 and a list of shared and mode-only stages.

## Answer

One voice, not two paths. In nd-matrix-1, SAMPLES is one arm of
`match self.osc_mode` in `SynthLayer::render_frame` (`synth/render.rs:467`).
Voice allocation, the arpeggiator, the LFO, the amp and filter envelopes, the
filter, velocity, the gain de-zipper and pan are shared. Waveform, unison, the
osc envelope and Osc Ctrl are ANALOG-only. Glide and vibrato are computed for
every voice, but SAMPLES does not read them. The zone map, sinc resampler, loop
and timbre are SAMPLES-only. Against `nsmp::Player`, the shared voice would
replace the envelope, velocity gain, voice allocation, octave, sustain and gain
stages. The player keeps velocity zones, key-off strokes, the pitch-ratio map,
interpolation and the loop. Open: whether the hardware strip filter applies to
SAMPLES (never observed).
Findings: [research/03-chemin-commun-samples.md](../research/03-chemin-commun-samples.md).
