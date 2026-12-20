# 01 Inventory of nd-matrix-1's synth engine: firmware or engine, block by block

Type: research
Status: resolved

## Question

For every block of nd-matrix-1's ANALOG voice (`crates/nord-core/src/synth/`):
oscillator types and waveforms, sync, super, FM, sub, shape/warp, the filters
(each type, ladder), envelopes and their laws, velocity, LFO, voice allocation,
mono/legato/unison, glide, arpeggiator, gain/dezip, render paths (`render_va.rs`,
`hw_saw.rs`, `measured.rs`): is it a port of a firmware routine (address), and
how is it held (golden vectors, oracle, tolerance), or is it nd-matrix-1's own
engine (and what it is based on)? Which are actually wired in nd-matrix-1's
render path today, and which are opt-in or unused? Answer as a table with file,
routine, provenance (VERIFIED / EMPIRICAL / ASSUMED), golden, wired.

## Answer

Mostly firmware, with nd-matrix-1's own engine around it. The default config
(`FirmwareStrip` chain, `strip_stages` on) plays 25 of the 34 ANALOG stage
routines as VERIFIED ports, held to oracle goldens (320/320 words, tolerances
from 1e-7 to 3e-5). The other 9 play engine waveforms: PURE 0-5, SUB OSC 1-2,
SYNC 0, SHAPE 1 and SHAPE SINE 6. Also wired as firmware ports: the filters
(LP24/BP/HP, LP12, Ladder24), the ADR record step, the knob laws, velocity, the
de-zipper, and the arp gate, rate and presets. Eight firmware ports are opt-in or
unreachable: FM, WAVE bank, stage `0x1257B2`, the semitone cutoff law, the
amp-attack/sustain law, the settled rate tables, the osc-env pitch law and the P
words. The default envelope rate tables are the stale ones. Engine-only: LFO,
voice allocation, mono/legato/glide, unison level, default FM and the per-wave
level/cutoff table (an EMPIRICAL fit). Main unknown: the P-block writer (OQ22).
The stages are exact, but the program inputs they read are not known.
Findings: [research/01-inventaire-moteur-ndm1.md](../research/01-inventaire-moteur-ndm1.md).
