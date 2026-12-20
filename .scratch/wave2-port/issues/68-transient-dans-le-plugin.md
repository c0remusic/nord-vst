# 68 TRANSIENT in the plugin (design)

Type: design
Status: resolved (built 2026-12-11 with the three recommended choices, the user's word)
Blocked by: 64

## What the firmware does (ticket 64, run + listing)

- `AmpEnvAtkFast 0xB0` (ATTACK shift TRANSIENT) is CC 81: the ARM writes `DM(0xC1B31)` = 1 at 64
  and up, 0 below, on a crossing.
- In the voice core it changes the amp envelope only: the key on reads the attack from the fast
  table `0xC09AC`, and arms a gain boost of up to 2.5 (attack CC 0: 2.5 held 234 passes, then a
  ramp to 1 over 100; CC 16: 1.21 for 33 passes; CC 26 and up: none). The second and third
  envelopes are unchanged.
- Ported: `w2::AdsrSettings::fastAttack`, `w2::AdsrEnv` (`source/synth/w2_env.h`), held by
  ctest `w2_env` (55 / 58 / 72 cases).

## What the plugin has

- The amp envelope of a layer runs the Wave 2's `AdsrEnv` only when AMP ENV SUSTAIN is set
  (`synth.<l>.ampenv.sustain` not OFF; `analog_voice.h` `AdsrLanes::start`). With SUSTAIN OFF
  (the default, and every imported Stage 4 program) the layer plays the Stage 4's ADR, which has
  no fast attack.
- `AdsrLanes::start` never sets `fastAttack`, so TRANSIENT is unreachable today.
- Wave 2 options are per-layer host parameters, host only (no rack part), OFF by default:
  SUSTAIN, INV ENV, OSC ENV MODE, the three wheel directions (ticket 66).

## Proposal

1. **Plugin**: one per-layer toggle, host only, OFF by default: `synth.<l>.ampenv.transient`
   (label AMP ENV TRANSIENT), next to `synth.<l>.ampenv.sustain` in `tools/emit_layout.py`
   (SYNTH_LAYERED + HOST_ONLY; regenerates `PanelLayout.h`). `AdsrLanes::start` takes it into
   `AdsrSettings::fastAttack`, the amp lanes only (the filter envelope's `AdsrEnv` never reads
   it, as the firmware's second envelope).
2. **Tests**:
   - `w2_env` already holds the port to the oracle (the fast table, the boost).
   - `panel_audio_test`: with SUSTAIN set and attack 0, TRANSIENT ON differs from OFF and is
     louder over the first passes (the boost); OFF plays bit for bit as before; with SUSTAIN OFF
     (choice 1a) ON plays as OFF.
   - Spoils: the toggle never read; the toggle read on the filter envelope's lanes; the toggle
     read with SUSTAIN OFF.
3. **Import**: Stage 4 programs have no TRANSIENT; an import leaves the toggle as it is, as for
   SUSTAIN, INV ENV and the wheel toggles (the import writes only the fields it reads).

## The choices (the user's: the recommended ones)

1. **With AMP ENV SUSTAIN OFF.** (a) Recommended: TRANSIENT acts only on the Wave 2 envelope,
   so it does nothing until SUSTAIN is set; the Stage 4's ADR stays the Stage 4's, and every
   imported program plays as before. (b) TRANSIENT ON switches the layer to the Wave 2 envelope
   by itself, with a sustain of 127: then it also changes the decay law, which is not what the
   switch does on the Wave 2.
2. **The boost's level.** (a) Recommended: as the firmware, a gain up to 2.5 (+8 dB) on the first
   ~330 passes at attack 0; the plugin's output stage takes it as it takes any level. (b) Clip the
   boosted gain at 1: safer for the output, but no longer the Wave 2's transient.
3. **Per layer or global.** (a) Recommended: per layer, as every Wave 2 option so far and as the
   Wave 2's program slots. (b) One global switch.

## Built

- `synth.<l>.ampenv.transient` (AMP ENV TRANSIENT), host only, OFF; `VoiceAdrs::ampFast` and the
  section's `Settings::ampFast` carry it to `AdsrLanes::start`, which hands it to the amp lanes'
  `w2::AdsrEnv` as `fastAttack`; the filter envelope's lanes get `false`.
- `analog_section`: a TRANSIENT lane and a plain one, both SUSTAIN 100, attack 4, decay 0
  (ceiling 3.2), 600 passes against `w2::AdsrEnv`: every amp and filter level equal at the bit,
  the TRANSIENT lane peaks at 2.07; the plain attack for the TRANSIENT lane misses (238 of 2400
  levels).
- A retrigger without rest (MONO) during the boost continues from at most 1: the lane's `amp.y`
  is the boosted gain, and without the clamp the new note's attack starts above any unboosted
  retrigger's (found by /code-review; held by the same test, a second key once the gain passes 1).
  ASSUMED: the boosted note's level taken as 1; the Wave 2 keeps its own level.
- `panel_audio`: FILTER ON off, attack 0, SUSTAIN 100: TRANSIENT ON peaks 0.0279 over the first
  512 samples against 0.0111 OFF; with SUSTAIN OFF, ON renders as OFF sample for sample.
- Spoils, each restored: the toggle never read; the filter envelope's lanes reading it; the toggle
  read with SUSTAIN OFF (as choice 1b); the retrigger clamp removed (9 levels off).
