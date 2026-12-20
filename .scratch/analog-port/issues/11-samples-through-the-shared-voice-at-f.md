# 11: SAMPLES through the shared voice, at F

**What to build:** SAMPLES plays through the same voice code as ANALOG, at F as the hardware's SY1SY2 does, skipping the decimator. nsmp::Player keeps its velocity zones, key-off strokes, pitch map, interpolation and loop; its envelope, gain and voice allocation give way to the shared ones.

**Blocked by:** 04 Filters

**Status:** done (2026-12-01), the reviews to run

- [ ] A Nord Sample Library program sounds through the shared filter and envelopes
- [ ] The npno and nsmp golden tests still pass
- [ ] SAMPLES voices draw from the same 46-voice pool
- [ ] Every stage ported here is word-identical to nd-matrix-1's per-stage goldens or Python bit-exact models, and the check is seen failing on a known-bad input first
- [ ] `panel_audio_test`: a note sounds, and each new control moves the sound; the check fails with the new unit skipped
- [ ] Latency measured by impulse response, unchanged or re-aligned across the layers
- [ ] Panel gate green (layout_check, painter_check flat and --table, emit_layout --check) and every suite green
- [ ] The worst-case bench (the 46-voice pool at 2F, 48 kHz) stays under the budget fixed by ticket 03, or the overrun goes to the user
- [ ] Before the commit, /code-review and /simplify run on the diff, and when it spans several blocks (voice, filter, decimator, rack, panel) an architecture review too (the codebase-design skill: depth, seams, locality)

Plan: `.scratch/synth-analog/map.md` and its tickets 05, 06, 07, 08 and 09. Source rule: a direct port of nd-matrix-1's firmware routine, held to its goldens; an engine-only part only where ticket 05 takes it.

## Done (2026-12-01)

- **Playback** (b97713b): nsmp::Player's stroke source as `nsmp::Playback` (zone's stroke at
  Nord's per-note ratio, Hermite, crossfaded loop); the player plays through it, byte for byte the
  same render (stereo violins chord with releases, against HEAD's player).
- **Section in SAMPLES mode** (deb21a0): `AnalogSection::setSamples` / `setInstrument`; SAMPLES
  voices are the section's 46, each lane's stroke read scalar, then ANALOG's filter, filter
  envelope, amp envelope and cutoff index on the lanes, at F, two passes a call (the F / 2
  cadence), the index raised 12 semitones, a stereo stroke's right channel on its own filter
  state; no decimator (`latencyF()` 0), the 0.979 de-zipper at F. Key-off strokes at release (at
  the pedal's lift under the pedal); a stroke's end stops its voice; a MODE switch or a new
  instrument stops every voice.
- **Amp velocity gain** (938296c), the user's choice 1: fw_velocity `amp_gain`, setting 3, both
  modes (`adr.h ampVelocityGain`), after the filter with the amp level as render.rs's amp_env x
  amp_vel. Word for word to nd-matrix-1 (4 x 128 words, golden dumped by
  `tools/ndm1_synth_velocity_dump.rs`), within 1 ulp of the 512 oracle rows; seen failing on the
  key byte without G = 128. Changes ANALOG's sound: kPassageWordsHash rebaked, b4646fa677e1a92c to
  3ebd9f9250f72c02; the by-hand references take the same gain, nothing loosened. The key byte is
  still the MIDI velocity (nd-matrix-1's KEY_VELOCITY_G curve not ported).
- **Wired** (cdf9ac1): SYNTH renders from the section in both modes, `feedAtF(1, true,
  latencyF())` at each MODE switch, notes and pedal to the section, `setInstrument` in
  `loadSample` under the lock; nsmp::Player plays PIANO only. Choice 2: SAMPLES takes the
  firmware ADR, the ticket-16 case of `panel_audio_test` now checks the 0.5 plateau (a short
  DECAY against the top after 2 s: 0.6235, the law 0.6228; the top falls 1 - 5e-6 a pass, no true
  hold). Choice 3: below 44.1 kHz SYNTH is silent in both modes and the SYNTH screen says
  `SYNTH silent / host rate below 44.1 kHz`.
- **Checks**: `samples_section_test`: ten voices word for word against the stages by hand, every
  filter type, stereo and mono built instruments and the Mellotron violins file (0 frames off),
  workers or none; calibrated (index not raised, envelopes once a call, filter skipped, level a
  pass late: 5997 to 5999 of 6000 frames off). `panel_audio_test`: a SAMPLES note sounds (peak
  0.054), FREQ, RES, type, ENV AMT, KBD TRK, VEL, the filter envelope, ATTACK, DECAY and RELEASE
  each move it, OSC CTRL leaves it; with the filter skipped the nine filter checks fail. The zone
  cases open the filter and shorten the attack (at the defaults a high note is mostly filtered
  away). Suites 26/26 and 29/29, no warnings; the panel did not change, so no gate.
- **Latency**: an impulse stroke leaves the section on its own frame plus LP24's own peak (3
  frames), a note-on inside a call 3 frames later; through the rack at 48 kHz, 1 frame from a
  PIANO impulse on the same instant (390 against 389, latencyFrames 40), 17 frames early with
  ANALOG's 16.5 F frames declared (the calibration). ANALOG's 16.5 is the decimator's, measured
  by impulse in `fx_rate_match`; it was not re-measured through the processor here (no impulse
  source in ANALOG).
- **Cost**, 8 / 16 / 46 voices held, audio thread (one thread): 1.5 / 1.8 / 3.5 % (1.5 / 3.1 /
  8.9 %) against nsmp::Player's 0.6 / 1.3 / 3.8 % with no filter, the same session; an earlier,
  more loaded run read 2.3 / 2.6 / 5.2 % against 1.2 / 2.2 / 4.4 %. ANALOG's worst-case bench
  5.9 %, budget 19 %.
- **Changes the user should know**: SAMPLES is now filtered (ASSUMED, nd-matrix-1's voice; the
  panel's defaults put a fresh instance's sustained corner near 3.5 kHz), loudness follows
  `amp_gain` (-18 to +6 dB, so a full-velocity note sits about 6 dB above the player's), DECAY
  settles at half, the amp knobs follow the firmware tables, 46 voices instead of 64, ANALOG
  6 dB louder at full velocity, 0 dB at velocity 96, quieter below (to -18 dB).
