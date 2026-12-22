# Map: the Nord Wave 2's extra synth functions in nord-vst

Label: wayfinder:map

## Destination

A port plan ready to cut into implementation tickets (`/to-tickets`): for each Wave 2 synth
function the plugin lacks (envelopes, oscillator, sample filter and vibrato model, wheel
direction), whether it is ported, from which exact source (the Wave 2 DSP voice run in the
SHARC oracle, or the Wave 2 ARM code run in unicorn), held to which goldens, and in what order.
No code is written on this map.

## Notes

- Decided 2026-12-02 by the user: destination is a plan; in scope: envelopes (sustain, filter
  envelope invert, fast attack, mod envelope mode), oscillator (wavetable position, dual
  oscillator), sample filter, sample vibrato / loop fluctuation model, wheel direction (Wheel
  Direct, per-block wheel direction). Out: the 4 parts, the morph groups.
- Fidelity bar, as for the Stage 4 effects (CLAUDE.md, ticket 21 of `.scratch/nord-plugin/`):
  exact goldens from the Wave 2 firmware or nothing. A function with no path to an exact golden
  is ruled out or left waiting, never approximated. A voice "hand-built" in the DSP oracle is
  exploration only, never a golden.
- Order of the port tickets, decided 2026-12-02: envelopes, sample filter, wavetable / dual
  oscillator, sample vibrato model, wheel direction.
- Plugin controls (the Stage 4 panel has no sustain knob, etc.) are decided per function at the
  end of the route; host parameters are the default.
- Tooling lives in `tools/wave2/` of nord-vst (read-only analysis, scratch-free); nd-matrix-1
  (`C:\tools\src\nd-matrix-1-fx`) is read-only, built only into scratch target dirs, its git
  status left clean.
- State of the knowledge: `docs/research/wave2-firmware.md` (the arp is the Stage 4's; the
  message map; the voice core boots in `sharc-org`; the ARM boot, with a timer interrupt pump
  and scripted board values, runs through the application start to its idle loop, with a modelled blank sample flash; its
  DSP writes plus a MIDI note on, replayed into the voice core, play a note).
- No Wave 2 program files or factory bank are on this machine; the update ships only the OS.
- Every session consults the project CLAUDE.md; grilling tickets also `grilling` and
  `domain-modeling`.

## Decisions so far

- Destination: a port plan, no code on the map (2026-12-02).
- Scope: envelopes, oscillator, sample filter and vibrato, wheel direction; not the 4 parts or
  morph (2026-12-02).
- The arpeggiator and gate are the Stage 4's; the note walk is ported
  (`source/synth/arp_walk.h`); ticket 18 of `.scratch/analog-port/` resolved by research and
  left to ticket 14 (2026-12-02).
- [01 A Wave 2 program to load](issues/01-programme-par-defaut.md): no stored program ships with
  the update; the v7 schema's 240 field defaults (run) are the default program, set field by field
  through the edit framework (2026-12-02).
- [02 Targeted emulation: voice set-up writes from the booted snapshot](issues/02-emulation-ciblee.md):
  failed; the synth objects hang on the application start, which hangs on the system init's SPI
  flash reads, so every route goes through the full boot (2026-12-02).
- [03 Full boot: interrupt pump and SPI flash, time-boxed](issues/03-boot-complet.md): timer pump
  built; the start flag is board status (EMIFA CS2), not SPI flash; the application start now
  runs, but stops at the sample flash serial link (`0xC015FA44`) and, once that is skipped, at a
  null object (`0xC000C6E4`); synth tables still zero (2026-12-03).
- [04 Which route gives the oracle its voice writes?](issues/04-choix-route.md): the full boot,
  only, with one more time-boxed session (ticket 06); guessed board values accepted when
  documented; if it fails, the DSP-side functions wait rather than being ruled out or
  approximated; the emulated flash starts blank (2026-12-03).
- [06 Full boot, second pass](issues/06-boot-flash-serie.md): done; the "serial link" is a
  mailbox to the processor that owns the sample flash (likely a DSP), answered by
  `tools/wave2/w2_flash.py` (`--sample-flash`) with a blank S29GL01GP. The null object was the
  skipped init. The boot reaches its idle loop and the synth tables hold 4 entries each
  (2026-12-04).
- [05 The oracle plays one Wave 2 note](issues/05-premiere-note.md): done; the boot's DSP writes
  (`tools/wave2/w2_ports.py`) plus the key word a MIDI note on makes the ARM write
  (`tools/wave2/w2_midi.py`, `--midi`) give a falling saw that starts at the note on, stops at the
  note off and follows the key by octaves; no panel parameter swept yet (CCs gave no DSP write)
  (2026-12-04).
- [07 A panel parameter reaches the DSP through the ARM](issues/07-parametre-panneau.md): done;
  MIDI CCs are the route (90 of 120 make the ARM write; 73..75 do not). CC 84 writes the amp
  envelope sustain, `DM(0xC1CF6)` = `v / 127 - 0.5`, and the oracle's level follows it linearly
  (2026-12-04).
- [08 Golden plan: envelopes](issues/08-plan-golden-enveloppes.md): the amp envelope is a record
  chain in the voice core's pass body (level `DM(0xC1790)`, stored at `0x126764`, one step per 4
  frames); goldens = per-pass level and stage pointer for each ADSR control swept through its
  CC; port tickets in order: capture tool, amp envelope, second / third envelope, the controls
  without a CC (2026-12-04).
- [09 Capture tool and amp envelope goldens](issues/09-goldens-enveloppe-ampli.md): done;
  `tools/wave2/w2_env.py` writes `docs/research/data/wave2/env-amp.json` (42 cases, per-pass
  level and stage pointer) and checks against it; decay 0 overshoots to 4.0, left for the port
  ticket to read (2026-12-04).
- [10 Why the amp envelope overshoots with decay 0](issues/10-depassement-decay-0.md): firmware
  design, not an oracle fault: a table in the DSP image raises the attack's ceiling (up to 4.0)
  when attack + decay < 15, and the applied gain is the level clipped to 1, so short envelopes
  get a hold; goldens now also hold the applied gain `DM(0xC1794)` (2026-12-04).
- [11 Port the amp envelope to C++](issues/11-port-enveloppe-ampli.md): done, at the user's
  request (the first code on this map); `source/synth/w2_amp_env.h` matches the goldens word for
  word in 42 of 42 cases (ctest `w2_amp_env`); the sustain smoothing and the modulation terms are
  still inputs; the capture's sustain 64 word was wrong by 4 ulp and is fixed (2026-12-04).
- [12 Port the sustain smoothing](issues/12-lissage-sustain.md): done; the sustain word goes
  through a one-pole smoother (0.995 / 0.005, `0x125662`) and a clip into the decay threshold,
  before the step of the same pass; ported, 45 of 45 cases including three sustain changes with
  the key held; the modulation terms are still the open inputs (2026-12-04).
- [13 Port the second and third envelopes](issues/13-autres-enveloppes.md): done; the second is
  the amp chain with its attack stopped at 1, the third an AD envelope (attack to 1, decay to 0,
  key off ends the attack); `source/synth/w2_env.h` matches 127 of 127 cases over the three
  envelopes. Found, not ported: retrigger in the release is a voice steal with a damp record,
  two key-on start levels and a third-envelope mode behind words whose CC is not found
  (2026-12-04).
- [14 The CCs of the envelope words left without one](issues/14-cc-manquants.md): CC 46 >= 64 is
  the third envelope's hold mode, captured and ported (146 of 146 cases); the key-on start-level
  flags are `DM(0xC20BA)` / `DM(0xC20BB)` (ticket 13 misread them), written by the boot only, no
  CC; CC 45 / 56 / 57 / 62 words mapped, effect not run (2026-12-04).
- [15 Port the envelope amounts](issues/15-montants-enveloppes.md): CC 62 (inverted by CC 57) is
  the second envelope's amount, CC 45 the third's: out = smoothed gain * level register + offset
  by sign, the second gated until its first key on, signed zeros kept; ported as
  `w2::EnvAmount`, 173 of 173 cases; what the outputs modulate is not read (2026-12-04).
- [16 Where the envelope outputs go](issues/16-cibles-enveloppes.md): the second envelope drives
  the filter cutoff (fixed depth; inaudible at the default cutoff, which sits on the clip); the
  third goes, by CC 44, to nothing, an oscillator shape control the default oscillator does not
  read, or pitch (four octaves at full amount, run); nothing ported (2026-12-04).
- [17 Port the oscillator pitch path](issues/17-chemin-pitch.md): key, tune and third envelope to
  the oscillator increment, fixed-point smoothing, clip and the image's table; `w2::Pitch`, 34 of
  34 cases; the oscillator itself and the cutoff half not ported (2026-12-04).
- [18 Port the oscillator](issues/18-oscillateur.md): the channel routine `0x12142D`, a saw with
  a parabolic correction at the wrap and a gain that falls off at high pitch, mixed by the
  record's words; `w2::Oscillator`, 34 of 34 cases, read from the trace before the filter
  rewrites the samples; the filter not ported (2026-12-04).
- [19 Port the filter](issues/19-filtre.md): `0x124D66`, two cascaded state-variable stages per
  lane (4 poles), gain and damping tables, `RSQRTS`; the key on zeroes it; `w2::Filter`, 18 of 18
  cases, fed by its four words as recorded; their producers (cutoff: pitch block PEy half;
  table position: control block, CC 60) not ported (2026-12-04).
- [20 Port the filter's words](issues/20-mots-filtre.md): the cutoff (pitch block PEy half:
  smoothed base, fixed key term, second envelope, saturating adds, exponential table) and the
  table position (control block: CC 60 smoothed in float); `w2::Cutoff`, `w2::Control`; the
  filter now runs from the ARM's words, 19 of 19 cases (2026-12-04).
- [21 Port the output block](issues/21-sortie-voix.md): `0x126ED6` is channel 0's output block:
  filter samples times the amp level, quantized through a -1, 0, 1 shaper, gated, added to the
  voices' bus `DM(0xC11D4)`; `w2::Output`, 21 of 21 cases with the whole channel 0 ported; the
  other channels and what reads the bus not ported (2026-12-05).
- [22 Port the bus reader](issues/22-lecteur-bus.md): `0x1278C1` scales four buses by four gains
  into the voice core's frame `DM(0xC0050..)`; the first bus's gain is a boot fade (0 to pass
  32, 1 from 250), so past it the frame is the bus; `w2::Output::frame`, 21 of 21; the fade
  routine `0x125533` and the other buses not ported (2026-12-09).
- [23 Port the fade](issues/23-fondu.md): `0x12553D` is a two-lane SIMD crossfade on channel 0's
  routine words (oscillator, filter): a routine change fades out, swaps, fades back in; the gain
  is the product of the lanes' levels, the boot's ramp its square; `w2::Fade`, 7 of 7 cases, now
  feeding the bus reader; the other instances and what writes the words not ported (2026-12-09).
- [24 Who writes the routine words](issues/24-mots-routine.md): the ARM, never the voice core;
  four records `DM(0xC1B0A + 0x3C k)`, the top byte a per-lane rebuild count (old word with the
  top bit clear, then the next count), the routine picked by CC (filter types `0x124D66`,
  `0x125360`, `0x1251D4`); the ARM writers ported as `w2::RoutineWords` (catalog of 66
  oscillator types, seven filter types, a count per lane), 29 rebuilds of 29; what picks the slot
  and the types not ported (2026-12-09).
- [25 Which slot a rebuild picks](issues/25-choix-slot.md): the panel's focused slot, set by
  CC 9 through the generic CC scaling `0xC009D76C` (`value * 4 >> 7`); found by bisecting the CCs
  in ARM runs; `RoutineWords::slotFromCc`, 34 rebuilds of 34 with the slot from CC 9 (2026-12-09).
- [26 Which types a rebuild picks](issues/26-choix-types.md): filter type = `kFltType` (CC 65)
  through `0xC01D3418` while `kFltEnable` (CC 58) is on, else 6 (off); `RoutineWords::filterType`,
  every word now from the case's MIDI; the oscillator type has no CC (always 2) (2026-12-09).
- [27 What triggers a rebuild](issues/27-declencheur.md): a change of the stored value of a
  rebuilding parameter in the focused slot, values unset at boot (each slot's first CC
  rebuilds); `RoutineWords::cc`, every write predicted from MIDI (2026-12-09).
- [28 The oscillator type](issues/28-type-oscillateur.md): no MIDI reaches it; a panel edit
  emulated by rewriting a CC's parameter id (`--set-midi`); type = the bank's wave object
  (snapshot lists), bank 3 drops waves from 10; `RoutineWords::oscType`, held on the routines of
  three panel cases; how panel edits rebuild not ported (2026-12-09).
- [29 How panel edits rebuild](issues/29-rebuilds-panneau.md): the oscillator module's message
  layer, a deferred commit (old word at the first message, new word when the timer fires) and an
  immediate one for type 49 over 49; the filter rebuilds on the first departure from bank 4
  with the filter on (a re-applied parameter list sets its enable); the panel state is per slot;
  `RoutineWords::panel`, 11 panel cases write for write; a capture fault fixed (2026-12-09).
- [30 What the panel's oscillator types play](issues/30-types-oscillateur-joues.md): a wave edit
  writes the routine word and four key-on start-level flags (no CC reaches them); replayed, bank
  0 wave 0 plays its own waveform, `0x120B1D`: the default routine's layout around another core
  (`0x12495B`, a polynomial of the folded phase); not ported (2026-12-09).
- [31 Port bank 0 wave 0's routine](issues/31-routine-sinus.md): `w2::Oscillator::Routine::Sine`,
  a sine core (`sin(pi x / 2)` on the quarter-offset folded phase) with a gain from the pitch
  increment; the key-on flags `DM(0xC20AA + l)` zero oscillator 1's phase of lane `l`; 70 oscillator
  cases (2026-12-09).
- [32 Port bank 0 wave 1's routine](issues/32-routine-triangle.md): the edit writes the routine
  word only; `w2::Oscillator::Routine::Triangle`, two parabola cores half a cycle apart (`0x124901`),
  the second on `inc (4/3)^2` because the core scales its coefficient in place; 104 oscillator cases
  (2026-12-09).
- [33 Bank 0 waves 2 and 3](issues/33-routine-pulse.md): wave 2 is the boot's saw (another count
  byte, same golden); wave 3 is `w2::Oscillator::Routine::Pulse`, two saws `w = 2 * DM(0xC1D46)`
  apart, the width read through a pointer the voice sets at its first key on; 139 oscillator cases
  (2026-12-09).
- [34 Bank 0 waves 4 and 5](issues/34-pulse-waves-4-5.md): the same pulse routine at a third and
  a tenth of the cycle (width word and gain only); 207 oscillator cases, the port unchanged
  (2026-12-09).
- [35 Bank 0 wave 6](issues/35-routine-silence.md): `0x1249A2` (types 6, 11, 12, 36, 47) writes
  zero samples and holds the phases: `w2::Oscillator::Routine::Silent`; where these types sound
  from is open; 241 oscillator cases (2026-12-09).
- [36 Where bank 0 wave 6 sounds from](issues/36-son-wave-6.md): nowhere; the ARM's catalog
  builder gives types 6, 11, 12, 36, 47 the silent routine, the wave object carries the type only,
  and the edit sends nothing else; by the name strings' order wave 6 is Half Sine (inferred)
  (2026-12-09).
- [37 Bank 0 wave 7](issues/37-routine-parabolic.md): `w2::Oscillator::Routine::Parabolic`, the
  triangle's two parabolas with an offset and gain moved by a shape word the control block
  stores each pass (an input to the port for now); 278 oscillator cases (2026-12-09).
- [38 The shape control of wave 7](issues/38-controle-forme.md): `w2::Control` makes the shape word
  from the smoothed base `DM(0xC1CF0)`; the oscillator test runs it and matches the oracle's word
  every pass; 279 cases (2026-12-09).
- [39 Which control moves the shape base](issues/39-bouton-forme.md): CC 38 writes `DM(0xC1CF0)` as
  v / 127 - 0.5; by the editor names it is Osc Ctrl (inferred) (2026-12-09).
- [40 Bank 0 wave 8](issues/40-routine-saw-pair.md): `w2::Oscillator::Routine::SawPair`, two saws at
  half gain, the second shifted by the shape word (CC 38) up to half a cycle; 317 oscillator cases
  (2026-12-09).
- [41 Bank 0 wave 9](issues/41-routine-pulse-forme.md): `w2::Oscillator::Routine::ShapedPulse`, the
  pulse core at gain 0.7, width from the shape word (CC 38), a square at rest; 355 oscillator cases
  (2026-12-09).
- [42 Bank 0 wave 10](issues/42-routine-sinus-serre.md): `w2::Oscillator::Routine::SqueezedSine`, the
  sine on a phase squeezed by `1 + 15 c^2`; 393 oscillator cases; the edit words of waves 11..40
  read in one run (2026-12-10).
- [43 Bank 0 wave 19](issues/43-routine-sinus-fenetre.md): `w2::Oscillator::Routine::WindowedSine`, a
  sine at `v = 2^(4c)` times the phase inside a raised-cosine window; 433 oscillator cases
  (2026-12-10).
- [44 Bank 0 wave 20](issues/44-routine-triangle-fenetre.md): `w2::Oscillator::Routine::WindowedTriangle`,
  a triangle at `v = 2^(4c)` times the phase inside a raised-cosine window, then a DC blocker;
  473 oscillator cases (2026-12-10).
- [45 Bank 0 wave 21](issues/45-routine-saw-sync.md): `w2::Oscillator::Routine::SyncSaw`, a saw at
  `v = 2^(4c)` times the frequency hard-synced to the oscillator's phase, both edges softened;
  513 oscillator cases (2026-12-10).
- [46 Bank 0 waves 22..24](issues/46-routine-pulse-sync.md): `w2::Oscillator::Routine::SyncPulse`, a
  soft-edged pulse at `v = 2^(4c)` times the frequency, width from the edit, faded by the master
  phase, then the DC blocker; the width read through `I1`, 0 before the first key on; 561
  oscillator cases (2026-12-10).
- [47 Bank 0 wave 25](issues/47-routine-pulse-saw-sync.md): `w2::Oscillator::Routine::SyncPulseSaw`,
  wave 22's synced soft pulse times the oscillator's own saw; 601 oscillator cases (2026-12-10).
- [48 Bank 0 wave 26](issues/48-routine-paire-pulses-sync.md): `w2::Oscillator::Routine::SyncPulsePairSaw`,
  two synced soft pulses (at `2v` and `v / 2`) times the saw; 641 oscillator cases (2026-12-10).
- [49 Bank 0 wave 27](issues/49-routine-pulse-fondu.md): `w2::Oscillator::Routine::SyncPulseFade`, a
  synced soft pulse at `2^(3c + 1)` gated by a soft square of the master phase; 681 oscillator
  cases (2026-12-10).
- [50 Bank 0 wave 28](issues/50-routine-sinus-pole.md): `w2::Oscillator::Routine::PoleSine`,
  `cos / (1 + b^2 + 2 b sin)` with `b` from the shape word; 721 oscillator cases (2026-12-10).
- [51 Bank 0 wave 29](issues/51-routine-sinus-pole-double.md): `w2::Oscillator::Routine::PoleSineDouble`,
  wave 28's pole on twice the phase; 761 oscillator cases (2026-12-10).
- [52 Bank 0 wave 30](issues/52-routine-sinus-plie.md): `w2::Oscillator::Routine::WarpedSine`, a
  sine on a phase bent by the shape word (phase distortion); 801 oscillator cases (2026-12-10).
- [53 Bank 0 wave 31](issues/53-routine-sinus-demi-plie.md): `w2::Oscillator::Routine::HalfWarpedSine`,
  each half period of the sine squeezed then held; 841 oscillator cases (2026-12-10).
- [54 Bank 0 wave 33](issues/54-routine-sinus-plie-bosses.md): `w2::Oscillator::Routine::BumpedWarpedSine`,
  wave 30's bent sine with two cubic bumps at its corners; 881 oscillator cases (2026-12-10).
- [55 Bank 0 wave 34](issues/55-routine-sinus-replie.md): `w2::Oscillator::Routine::FoldedSine`,
  `|sine (1 + c) + 1 - c|` with a cubic bump at the fold and a DC blocker; 921 oscillator cases (2026-12-10).
- [56 Bank 0 wave 35](issues/56-routine-sinus-ecrete.md): `w2::Oscillator::Routine::ClippedSine`,
  the sine of a clipped ramp, a rounded square sharpened by the shape word; 961 oscillator cases (2026-12-10).
- [57 Bank 0 wave 36](issues/57-routine-somme-paraboles.md): `w2::Oscillator::Routine::ParabolaSum`,
  wave 7's parabola cores summed, offset by the shape word; 1001 oscillator cases (2026-12-10).
- [58 Bank 0 wave 37](issues/58-routine-sinus-module.md): `w2::Oscillator::Routine::GatedSine`,
  a sine gated by a second sine at `2^(4c) / 2` the pitch; 1041 oscillator cases (2026-12-10).
- [59 Bank 0 wave 38](issues/59-routine-bruit-blanc.md): `w2::Oscillator::Routine::WhiteNoise`,
  an LCG whose state the sixteen channels share; seeded per pass in the test; 1075 oscillator cases (2026-12-10).
- [60 Bank 0 wave 39](issues/60-routine-bruit-rose.md): `w2::Oscillator::Routine::PinkNoise`,
  Voss's ten rows on wave 38's LCG; rows, counter, DC state seeded at pass 2496; 1109 oscillator cases (2026-12-10).
- [61 Bank 0 waves 13..17](issues/61-routine-trois-saws.md): `w2::Oscillator::Routine::SawTrio`,
  three saws at multiples of the pitch moved toward a detune by the shape word, phases in a table of
  their own; the record's eight oscillators modelled; 1167 oscillator cases (2026-12-11).
- [62 Bank 0 wave 18](issues/62-routine-ensemble-saws.md): `w2::Oscillator::Routine::SawEnsemble`,
  eight saws detuned by the record's ratio table, the spread from the shape word; 1208 oscillator cases (2026-12-11).
- [63 Bank 0 wave 40](issues/63-routine-ensemble-squares.md): `w2::Oscillator::Routine::SquareEnsemble`,
  wave 18's ensemble with seven soft squares; 1249 oscillator cases (2026-12-11).
- [64 Fast attack](issues/64-attaque-rapide-transient.md): TRANSIENT is CC 81 (`DM(0xC1B31)`),
  the fast attack table and a gain boost of up to 2.5 that decays after the attack;
  `w2::AdsrEnv`, 55 / 58 / 72 envelope cases (2026-12-11).
- [65 Wheel directions and targets](issues/65-ids-molette-et-cibles.md): OSC / FILTER / LFO wheel
  directions make the wheel move the knob toward 127 (all three laws read), combined by a mode table;
  the targets are a slot-group rule; `0x83`, `0x96` write nothing (2026-12-11, research).
- [66 The wheel directions in the plugin](issues/66-molette-dans-le-plugin.md): `w2_wheel.h`,
  three per-layer host toggles on the Wave 2's law and mode table; 81 words and 8 masks from the
  ARM (2026-12-11).
- [67 SKIP ATK and the key-on start flags](issues/67-skip-atk-et-depart.md): `0xE8` clears
  the start flags `DM(0xC20BA/BB)` in bank 4; type 0 sets them, others clear; a flag starts
  amp / second envelope at 0.9 / 1 at attack 0; 37 ARM events (2026-12-11).
- [68 TRANSIENT in the plugin](issues/68-transient-dans-le-plugin.md): a per-layer host toggle
  AMP ENV TRANSIENT, the fast attack and its boost on the Wave 2 amp envelope only, so it acts
  once SUSTAIN is set (2026-12-11).
- [69 The four ids left by 65](issues/69-ids-restants-molette-cibles.md): `0x83`, `0x96`, `0x6C`
  never read through the getter (2072 calls traced); `0x6A` shares a part's arpeggiator in a slot
  group; no edit case for any; nothing to port (2026-12-11, research).
- [70 GateSeqDivider with the arpeggiator running](issues/70-diviseur-gate-arp-en-marche.md):
  divider 0 and 8 give identical arp runs (120 note-ons each; rate control 95); read only by the
  pattern copy and paste; nothing to port (2026-12-11, research).
- [71 Reads of 0x83 and 0x6C outside the getter](issues/71-lectures-hors-getter-83-6c.md): a
  read watch on their value-table slots sees none (controls read 10 to 13 times); nothing to
  port (2026-12-11, research).
- [72 The key-on start flag and SKIP ATK in the plugin](issues/72-depart-key-on-dans-le-plugin.md):
  SAMPLES sets the flag (amp from 0.9, filter envelope from 1, at attack 0 with SUSTAIN set)
  unless the per-layer SKIP ATK; ANALOG never (the user's mapping, 2026-12-11).
- [73 The sample filter](issues/73-filtre-sample.md): `0xC3..0xC7` reach `DM(0xC1B35..37)` and
  `DM(0xC1C27)`. The key on computes a clipped cutoff, the end of the sample voice routine
  `0x1243A9` runs two cascaded state-variable stages, and feeding `DM(0xC0100 + 4 v)` gives the
  oracle an input. Port next (2026-12-11, research).
- [74 The sample filter, ported](issues/74-port-filtre-sample.md): `w2::SampleFilter`, 18 of 18
  oracle cases and 61 ARM events word for word; velocity 127 is `0x7FFFFFFF` and the key-on
  additions saturate. Not in the plugin: placement is the user's call (2026-12-12).
- [75 The sample filter in the plugin](issues/75-filtre-sample-dans-le-plugin.md): per-layer host
  parameters `synth.<l>.smpflt.*`, played by the SAMPLES voice before the Stage 4's filter (the
  user's choice, 2026-12-12).
- [76 Sample vibrato and loop fluctuation](issues/76-vibrato-sample.md): `0xC8..0xE7` post
  messages `0x32..0x50` only in banks 3 and 4 with `SmpVibState` set; `SmpVibRate` overrides the
  panel's vibrato rate. No control sets them: every sample file carries a `sty` section the ARM
  accepts, inferred to hold them. Parser and DSP routine not read (2026-12-12, research).
- [77 The `sty` parser](issues/77-parseur-sty.md): 24 bytes of `sty` 7..11 into the sample
  record at `+0xF8`; on `.nsmp3` they are per-sample defaults by instrument family, no C2 / C4 /
  C7 triplet, so ticket 76's inference fails. What feeds `0xC8..0xE7` stays open (2026-12-12,
  research).
- Step 3 of inventory 24, "Oracle SHARC Wave 2" (the user's choice, 2026-12-12), cut into
  [78 the sample stream door](issues/78-porte-du-flux-sample.md),
  [79 the key word](issues/79-mot-de-touche.md),
  [80 the dual oscillator](issues/80-oscillateur-double.md),
  [81 the wavetable](issues/81-table-d-ondes.md) (after 78) and
  [82 the sample vibrato routine](issues/82-routine-vibrato-sample.md) (after 78). The oracle
  already boots and plays (tickets 03 to 05); what each function lacks is its own input.
  78 resolved: the request word is f / F (F within 1.2e-6 of the plugin's), the stream gives 2
  stereo frames per pass at F, and a fixed x2 interpolator makes the voice's 4 frames at 2F
  (2026-12-12, research; rates corrected 2026-12-15, 2.2.79).
  79 resolved: the key word's note carries OCTAVE SHIFT and the transposes, and its velocity is
  an ARM curve (not the MIDI velocity, not the Stage 4 key byte). The plugin's sample filter is
  corrected to take both (2026-12-13, research + port).
  81 resolved: no wavetable position exists; `OscPos` is the packed wave selection. WAVE TABLES
  is bank 2: 55 tables in the ARM image, uploaded to the voice core on selection; one played in
  the oracle (`data/wave2/wavetable.json`). Port: [83 the WAVE TABLES
  oscillator](issues/83-oscillateur-tables-d-ondes.md) (2026-12-13, research).
  82 resolved: the sample vibrato is a block of the sample voice routine whose pitch output
  multiplies the stream request word; with the panel vibrato on and `SmpVibState` set it plays a
  delayed 5.4 Hz vibrato scaled per note by the C2 / C4 / C7 table (golden candidate
  `smpvib-oracle.json`). No port: nothing at hand sets `SmpVibState` (2026-12-13, research).
  80 resolved: the dual mode (CC 39) is a record, not a routine; banks 0..2 write each channel's
  ratios, mix and gain (one, two or four detuned copies), banks 3 and 4 only rebuild; the ported
  routines play it, 5 oracle cases equal (2026-12-13, research).
  83 resolved: the WAVE TABLES routine `0x12406F` ported (`w2::Oscillator::Routine::WaveTable`),
  its 55 tables and interpolation table read from the user's Wave 2 image at run time
  (`w2::WaveTableImage`), 9 of 9 oracle cases word for word; panel wiring left (2026-12-13, port).
- [84 One engine or two](issues/84-un-moteur-ou-deux.md): one engine; the Wave 2 oscillator is a
  fourth OSC TYPE `W2` of the Stage 4 voice (SAW with DUAL on a WAVEFORM page 2, WAVE TABLE picked by
  the WAVE dial), fed the voice's pitch; never chosen by a Stage import; the second
  engine of 69c74f1 rejected (2026-12-13, grilling).
- [85 OSC CTRL to wave table position](issues/85-osc-ctrl-vers-position.md): there is none; CC 38
  writes only `DM(0xC1CF0)`, unread by the wave table routine whatever the envelope or LFO; 9 of
  9 cases equal for every OSC CTRL value. OSC CTRL stays unwired under `W2` WAVE TABLE
  (2026-12-13, research).
- [86 The Wave 2 oscillator on another channel](issues/86-etage-w2-autre-canal.md): every channel
  reads the one record `DM(0xC1D8A..)`; saw with dual and a wave table equal to the word on
  channels 1 and 7, so one `w2::Oscillator` per voice holds. Only the pitch differs per channel:
  a boot offset `DM(0xC16B4 + 2N)` (-0.96..+0.90 cent) that `w2::Pitch` fixes at channel 0's
  (2026-12-13, research).
- [89 DUAL on the panel](issues/89-dual-sur-le-panneau.md): page 2 of the WAVEFORM cap, the ARM's
  records through the voice, stereo on modes 1..3 (2026-12-15, port).
- [90 WAVE TABLE in the voice](issues/90-w2-wave-table-dans-la-voix.md): the 55 tables from the user's
  image; their samples are signed, against ticket 83's reading (2026-12-16, port).
- [91 The sample filter's rate](issues/91-cadence-filtre-sample.md): a Wave 2 pass is 4 frames at
  2F, not F (2.2.79); the plugin's sample filter ran at half its rate, an octave low. Corrected
  (2026-12-16): the Wave 2's interpolator, the filter at 2F, every second frame kept.
- [93 The bank 0 waves in the voice](issues/93-ondes-analog-w2.md): W2 CAT 0 is ANALOG, 37 waves under
  their edit's words (`w2_bank0.h`, held to the goldens), OSC CTRL the shape word's base; the corpus's
  silent layers fall from 554 to 107 (97 FM, 10 Analog 41..43) (2026-12-19, port).
- [94 Bank 0 waves 41 to 44](issues/94-ondes-analog-41-44.md): the table ensemble 0x1241F5 (41, 42, 44 on
  records 8, 24, 25) and the smoothed noise 0x121C68 (43), held to the oracle; W2 ANALOG 41 waves; the
  corpus's silent layers fall to 97, all FM (2026-12-19, port).
- [95 The osc envelope and the LFO on the W2 shape](issues/95-modulations-forme.md): the control
  block's F8 term and its three words, held to the oracle; the voice's osc envelope and LFO reach
  every W2 ANALOG shape routine (2026-12-19, port).
- [96 W2 FM: bank 1](issues/96-banque-fm.md): routines 0x123B22 / 0x123DF8 ported, the ARM's words
  of the 640 waves in `content/wave2/fm_words.bin`, ten categories A..E Harmonic (25 waves) and A..E
  Inharm (61), confirmed by the ARM's sound list; the corpus has no silent layer left
  (2026-12-20, port).

## Not yet specified

- Which parameters have a CC (ticket 07 found 45 CCs that reach the voice core, not named one by
  one), and a door for those that have none (the edit framework of ticket 01, or the message
  switch `0xC0009FD0`).
- One golden plan per function (what to sweep in the oracle, which DSP routine it ends up as):
  envelopes done (ticket 08); sample filter ported (ticket 74, through the voice's fed sample
  buffer); then wavetable / dual oscillator, sample vibrato model, wheel direction.
- The `k*Target` ids act only in a slot group (tickets 65, 69); `kGateSeqDivider` changes no arp
  event (ticket 70).
- Plugin controls for each surviving function (host parameter or panel addition).
- Whether the Wave 2 samples features need the Wave 2's own sample format or play from the
  `.nsmp3` the plugin already reads, and how a sample gets into the emulated sample flash (blank
  in `tools/wave2/w2_flash.py`, which models no program or erase yet) so the sample filter and
  sample vibrato have something to play. For the oracle, ticket 73 found the voice's input
  buffer `DM(0xC0100 + 4 v)`: the DSP writes none of it, so message lines can feed it.

## Out of scope

- The 4 parts and the morph groups: multitimbral workflow, not the voice; the plugin follows
  the Stage 4 panel (2026-12-02).
- The `kGateTrig*` / `kGateStereo` trigger gate sequencer: obsolete in OS v1.24 (schema v0 only).
