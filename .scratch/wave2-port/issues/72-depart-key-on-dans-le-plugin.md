# 72 The key-on start flag and SKIP ATK in the plugin

Type: task
Status: resolved
Blocked by: 67

## Question

Ticket 67 ported the Wave 2's key-on start flags (`DM(0xC20BA)` / `DM(0xC20BB)`) into
`w2::AdsrEnv` (`AdsrSettings::startFlag`) and the rule that sets them
(`RoutineWords::keyOnStartFlag`, `skipField`), but the plugin's voice never set the flag. When
does the plugin set it?

## Decision

The user's choice (2026-12-11, "SAMPLES + SKIP ATK"): the plugin plays no Wave 2 oscillator, so
the firmware's rule is mapped onto its two modes.

- **SAMPLES** stands for the Wave 2's sample banks (oscillator type 49): the flag is set unless
  SKIP ATK is on, as the firmware does in bank 4 (`skipField(4, 1)`).
- **ANALOG** plays Stage 4 waves, not the Wave 2's bank 0 wave 0 (type 0, the only other type
  that sets it): the flag is never set.
- **SKIP ATK** is a per-layer host-only toggle, `synth.<l>.skipatk`, OFF by default, with no rack
  part (like AMP ENV TRANSIENT, ticket 68).

The flag acts only on the Wave 2's ADSR, so only on notes whose AMP ENV SUSTAIN (amp) or FILTER
ENV SUSTAIN (filter envelope) is set, and only at attack 0: the amp starts at 0.9, the filter
envelope at 1. Defaults (SUSTAIN OFF) and imported programs sound as before; a SAMPLES layer with
SUSTAIN set and attack 0 now starts its envelopes as the Wave 2's sample banks do.

## Done

- `VoiceAdrs::startFlag` (`source/synth/analog_voice.h`) reaches both `AdsrLanes::start` calls,
  amp and filter envelope, into `AdsrSettings::startFlag`.
- `AnalogSection::Settings::skipAttack`; `adrs()` sets the flag in SAMPLES through `RoutineWords::keyOnStartFlag` for bank 4 (type 49) and `skipField(4, skipAttack)`
  (`source/synth/analog_section.h`).
- `synth.skipatk` in `tools/emit_layout.py` (HOST_ONLY, SYNTH_LAYERED), read in
  `PluginProcessor::applyPanel`.

## Tests

- `analog_section`: a flagged SUSTAIN lane and a plain one, attack 0, against `w2::AdsrEnv`: 0 of
  1200 amp and filter levels off. Calibrations: the reference's flag ignored (296 off), the flag on
  the reference's amp envelope alone (103 off: the filter envelope's start from 1 shows).
- `panel_audio`: SAMPLES, SUSTAIN 100, attack 0: SKIP ATK changes the render, and the note's first
  96 frames are louder without it (2.887e-05 against 2.111e-05); in ANALOG SKIP ATK changes
  nothing, sample for sample.

## Not done

- A SAMPLES MONO retrigger without rest at attack 0 now restarts at 0.9 whatever the lane sounded:
  the firmware's key-on writes 0.9 under the flag whatever the level was (listing
  `0x1205ED..0x12067F`, ticket 67). Its `else 0` start over a live level is still not ported.
- A rack part for SKIP ATK: decided by the user on 2026-12-11, it stays a host parameter only,
  like AMP ENV SUSTAIN and TRANSIENT. The rack's parts are fixed by the Blender render; no part
  is bound to it.
