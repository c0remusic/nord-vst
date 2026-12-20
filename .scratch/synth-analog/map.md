# Map: the Stage 4 ANALOG engine in nord-vst

Label: wayfinder:map

## Destination

A plan ready to cut into implementation tickets (`/to-tickets`): which blocks of
the Stage 4's ANALOG voice are ported from nd-matrix-1, from which source (a
firmware routine, or nd-matrix-1's own engine with the user's explicit
agreement), in what order, held to which checks, and how the SYNTH section
switches between ANALOG and SAMPLES. No code is written on this map.

## Notes

- Decided 2026-11-29 by the user, reversing the 2026-11-25 exclusion: the whole
  ANALOG voice the SYNTH panel shows (OSCILLATORS, WAVEFORM SELECT, the mode
  selector, filter, envelopes, LFO, voices, arpeggiator) is in; EXTERN is out.
  CLAUDE.md's Portée says so.
- Source rule, as for the effects (ticket 21 of `.scratch/nord-plugin/`): a block
  is a direct port of a firmware routine where nd-matrix-1 has one, held to its
  goldens; a part that exists only in nd-matrix-1's engine needs the user's
  explicit agreement, block by block (the DELAY precedent).
- Source: `C:\tools\src\nd-matrix-1-fx\crates\nord-core\src\synth\` (about
  20 500 lines of Rust, `fw_*` files for the firmware ports) and its
  `docs/research/synth-*.md` (58 notes). Third-party, read-only, left clean.
- Precedent for porting: `source/fx/*` and their tests (word-for-word ports,
  generated tables and goldens, calibrated checks). The rack runs at the firmware
  rate F through RateMatch (`source/fx/rate_match.h`).
- Standing preference, stated by the user on 2026-11-29: be as accurate to the
  hardware as possible, while keeping the focus on the quality of the
  architecture and on performance. Where the two pull apart, the tension goes
  to the user and is not settled silently.
- Every session consults the project CLAUDE.md, and the skills `grilling` and
  `domain-modeling` for grilling tickets.
- The panel's SYNTH layout is being redrawn in the design session
  (`.scratch/stage4-3d/`), which keeps the OSCILLATORS and WAVEFORM blocks.

## Decisions so far

- Destination: a plan, no code on the map (2026-11-29).
- Scope: the complete ANALOG voice, arpeggiator included, EXTERN out (2026-11-29).
- Source rule: firmware ports, engine-only parts by explicit agreement (2026-11-29).
- The mode selector switches SYNTH between ANALOG and SAMPLES, sharing what the
  Stage 4 shares (to confirm against nd-matrix-1: ticket 03) (2026-11-29).
- [04 At what rate the voice runs, and what it costs](issues/04-taux-et-cout.md): firmware stages at 2F, nd-matrix-1 at host rate; voice ~0.5 % of a core, RateMatch 0.40 %; polyphony not in the manual (2026-11-29).
- [03 What ANALOG and SAMPLES share in nd-matrix-1's voice](issues/03-chemin-commun-samples.md): one voice, and SAMPLES is an oscillator branch. Filter, envelopes, LFO, voices and arp are shared, so the player's envelope, gain and allocation stages would go (2026-11-29).
- [02 Inventory of the Stage 4 SYNTH panel in ANALOG mode against the engine's parameters](issues/02-inventaire-panneau-analog.md): about 45 controls, each with a firmware `Edt_Syn_*` id and most laws VERIFIED. nord-vst has 10 with the Stage 4 function, 5 in SAMPLES form only, and none of OSC/LFO/arp (2026-11-29).
- [01 Inventory of nd-matrix-1's synth engine: firmware or engine, block by block](issues/01-inventaire-moteur-ndm1.md): 25 of the 34 ANALOG stage routines are wired VERIFIED ports, and so are the filters, the ADR step, velocity and arp timing. The other 9 stages, the LFO, voices, glide, unison level and default FM are engine; the P block (OQ22) is unknown (2026-11-29).
- [05 Which engine-only blocks the user agrees to take](issues/05-blocs-sans-firmware.md): all taken as explicit exceptions (voices, mono/legato/glide, unison, LFO, the 9 engine waves, the EMPIRICAL per-wave table); FM and the envelope, cutoff and pitch laws come from the opt-in firmware ports, not the engine defaults (2026-11-29).
- [07 The rate the ANALOG voice runs at, and its polyphony](issues/07-taux-de-la-voix.md): the firmware's rates (2F oscillator and filter, F / 2 envelopes, F gain) for the whole SYNTH section, SAMPLES included, entering the rack at F; one pool of 46 voices shared by the layers; reference vectors from nd-matrix-1 at 2F. The 2F to F step is ticket 08 (2026-11-29).
- [08 The firmware's path from 2F to F](issues/08-chemin-2f-vers-f.md): no firmware 2F to F routine is known, and the gain at F is VERIFIED only on SAMPLES. A 2F render of nd-matrix-1 is not a reference; the per-stage goldens are. The decimator goes to ticket 09 (2026-11-29).
- [09 Which 2F to F step, given no firmware source](issues/09-decimateur-2f-vers-f.md): RateMatch's down kernel at a ratio of 2, as an explicit exception; the 0.979 gain smoother at F, ASSUMED on ANALOG; the layer paths aligned by measured impulse latency (2026-11-29).
- [06 The porting slices and their order](issues/06-ordre-des-tranches.md): one voice code (2F ANALOG, F SAMPLES) in blocks of 4 stage samples; eight slices from a tracer bullet to the program import; each closed by stage goldens, panel audio, latency and gate; the budget fixed by slice 1's worst-case measurement (2026-11-29).

## Destination reached

The plan is complete (2026-11-29). The next step is `/to-tickets` on
[06 The porting slices and their order](issues/06-ordre-des-tranches.md),
with tickets 05, 07, 08 and 09 as its decisions.

## Not yet specified

These are carried into the slices, not tickets of this map:
- Who writes each program's P block (nd-matrix-1's OQ22). The slices use the
  EMPIRICAL fit until slice 8 looks at it again.
- Morph of the synth parameters: with slice 8, the import.
- What the panel must change for ANALOG: the design session's layout, checked
  per slice by the panel gate.

## Out of scope

- EXTERN, the organ section, the rotary DSP.
- AUX KB: taken off the panel as a separate task, not on this map.
- The rotary contradiction between CLAUDE.md and ADR 0002: decided apart.
