# 11 Port the Wave 2 amp envelope to C++

Type: task
Status: resolved
Blocked by: 09, 10

## Question

Ticket 08's port order puts the amp envelope after the capture tool. Can the record chain read
in tickets 08..10 be written as direct C++ and held word for word to the ticket 09 goldens?

Note: this ticket crosses the map's "no code is written on this map" line, at the user's
request ("Yes, port it", 2026-12-04). The port is a header and a test; nothing in the plugin
calls it yet.

## Answer

**Yes: 42 of 42 cases, level and gain word for word over passes 2496..4499** (2026-12-04, run).
Detail: `docs/research/wave2-firmware.md` 2.2.7.

- `source/synth/w2_amp_env.h` (`nordvst::synth::w2::AmpEnv`): the step is the Stage 4's
  `adrStep` arithmetic (40-bit register `round32`, truncating `storeF32`), with the Wave 2's
  ceiling (ticket 10) and the gain clipped to 1. Attack tables are the image's words
  (`0xC08EB`, fast `0xC096C`); the decay / release table is `adr_tables::kDecayBits`, equal to
  the image's `0xC09ED` at 129 of 129 words. The Stage 4's `kAttackB` is not: 63 of 128 words.
- `tests/w2_amp_env_test.cpp` (ctest `w2_amp_env`) parses `env-amp.json` and compares. Seen
  failing twice: one bit of `kAttackBits[0]` changed gives 30 failing cases from pass 2501; a
  built-in negative control (key on taken before the step of its pass) fails at pass 2500 on
  every run.
- Key timing: a key on takes effect after the step of its pass, a key off before it.
- The capture had a fault the port exposed: `w2_env.py` wrote sustain 64 as `0x3B810204`
  (`v / 127 - 0.5` in double) where the ARM writes `0x3B810200` (`v / 127` rounded to float32,
  then `- 0.5` in float32). Fixed, asserted against the five ARM words of ticket 07, and the four
  sustain 64 cases recaptured.

## Not ported (inputs for now)

- The sustain threshold: the core smooths the sustain word per pass (`0x1262C8..0x1262FB`);
  the test feeds the settled value per sustain word (five values read in the oracle).
- The modulation terms added to each rate index and to the ceiling sum (0 at note 60,
  velocity 100, slot 0): velocity or key tracking, not read.
- Fast attack (CC 81, `DM(0xC1B31)`): its table is in the header but no golden covers it.
  Done by ticket 64, with the gain boost it also arms.
- The frame rate: one step per pass of 4 frames; the pass rate is F / 2 (found later,
  wave2-firmware.md 2.2.79).
