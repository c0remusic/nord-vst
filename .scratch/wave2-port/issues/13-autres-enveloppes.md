# 13 Port the second and third envelopes

Type: task
Status: resolved
Blocked by: 12

## Question

Ticket 07 found two more envelope CC groups (52 / 53 / 54 / 55 and 42 / 43 / 60 / 48). Where are
these envelopes in the voice core, how do they differ from the amp envelope, and does a port
follow them word for word?

## Answer

**Second envelope: the amp chain with its attack stopped at 1. Third envelope: an AD envelope.
Both ported, word for word in all their cases** (2026-12-04, run + listing). Detail:
`docs/research/wave2-firmware.md` 2.2.9.

- Second envelope: level `DM(0xC179E)`, stage `DM(0xC17A0)`, records `0xC1488..0xC1493`, sustain
  `DM(0xC1CF7)` smoothed as element 7. Same step, same tables, same smoothing as the amp; its
  attack stops at 1 (no ceiling table, so no hold with decay 0).
- Third envelope, default mode: level `DM(0xC17AE)`, stage `DM(0xC17B0)`, records attack
  `0xC1494` {1, attack[i]} and decay `0xC1496` {decay[i], 0}. Attack to 1, then decay to 0 with
  the key held or not; a key off ends the attack; no threshold. The key on sets the level to 1
  when attack is CC 0 (`0x12061A..0x12067F`), else to 0. Release (CC 48) and the CC 60 word
  change nothing in this mode. Boot decay: CC 59.
- `tools/wave2/w2_env.py --env env2|env3` writes `env-2.json` (45 cases) and `env-3.json`
  (37 cases); the rewrite reproduces `env-amp.json` (`--check`: 45 of 45).
- `source/synth/w2_amp_env.h` becomes `source/synth/w2_env.h`: `AdsrEnv` (amp, or second with
  `AdsrEnv(false)`) and `AdEnv`. `tests/w2_env_test.cpp` (ctest `w2_env`): 127 of 127 cases.
- Seen failing: the second envelope with the amp's ceiling table, 4 cases (decay 0 and small
  attack + decay); the third without the attack-0 jump, 23 cases; each file's negative control
  (key on before its step).

## Found, not ported

- **Retrigger during the release is a voice steal.** A key on at pass 3720 while the amp
  releases sends the amp to a fast damp record (`0xC1484`: {0.98, -0.0005, -1e-5}); the note
  restarts only at pass 3837, when the damp has reached its threshold, with all three
  envelopes. That is voice allocation, not the envelope step: a ticket of its own.
- **Key-on starting levels behind flags.** (Corrected by ticket 14: the flags are
  `DM(0xC20BA)` / `DM(0xC20BB)`, not the words below, and no CC reaches them.) The key on sets the amp level to 0.9 when
  `DM(0xC1B1A) > 0` (smoothed `DM(0xC1CF8)`) and attack is CC 0, and the second envelope to 1
  when `DM(0xC1B1B) > 0` (smoothed `DM(0xC1CF9)`) and its attack is CC 0. Both words are 0 at
  boot; their CC is not found.
- **The third envelope's other mode.** At the key on its next record comes from `DM(0xC17A4)`
  instead of `DM(0xC17A6)` when `DM(0xC1B34) > 0`; that word's CC is not found, so the mode is
  not captured.
- What the second and third envelopes modulate (likely the panel's "Filter" and "Mod" envelopes,
  section 2.3 names), and their amounts (`DM(0xC17A2)` = an amount times the second envelope).
