# 64 Fast attack (TRANSIENT)

Type: task
Status: resolved
Blocked by: 11

## Question

The amp envelope's fast attack (`AmpEnvAtkFast 0xB0`, ATTACK shift TRANSIENT on the panel;
inventory 24, `.scratch/analog-port/issues/24-wave-2-panel-inventory.md`): what reaches it from
the ARM, what does it do in the voice core, and does `w2::AdsrEnv` hold to goldens with it?

## Answer

Detail: `docs/research/wave2-firmware.md` 2.2.62 (2026-12-11, run + listing).

- **The ARM path (run).** CC 81 writes `DM(0xC1B31)` through message `0x17`: 1 at 64 and up, 0
  below, on a crossing only (sequence 127, 0, 64, 63, 1, 0 after a note on: four writes). The CC
  sweep of 2.2.10 had seen the word at CC 81 = 0, and at 64 / 127 on another part's block.
- **The voice core (listing, run).** The key on reads the attack from the fast table `0xC09AC`
  when the word is above 0 (known since ticket 11), and arms a gain boost that the goldens had not
  seen: `x = (1 - clip(5 a, 0, 1))^2` with `a` = attack CC / 128 (0 without the fast attack), a
  count `5 x + 1`, a cap `1.5 x + 1`, the boost `1.5 x + 1`, and with the fast attack a count
  step of -0.015 per pass. The gain is the level clipped to 1, times the boost; each pass the count
  steps, floored at 1, and the boost becomes min(count, cap). Attack CC 0: a 2.5 boost held 234
  passes, then a ramp to 1 over 100. CC 16: 1.21 for 33 passes. CC 26 and up: none.
- **Goldens.** `env-amp.json` 55 cases (+10: `fast=1` and `fast=1,attack=` 0..127), `env-2.json`
  58 (+1), `env-3.json` 72 (+1). The fast attack changes neither the second nor the third
  envelope (level and output equal to `default`; the voice's frames differ through the amp).
- **Port.** `AdsrSettings::fastAttack` (the table, already there) and the boost in `AdsrEnv`
  (`noteOn`, `step`). 55 / 58 / 72 of 55 / 58 / 72. Before the boost: 3 amp cases failed (`fast=1`,
  attack 0 and 16), the gain 2.5 and 1.21 times the expected.

Spoils, by a temporary edit of `source/synth/w2_env.h`:

| spoil | amp cases failing |
|---|---|
| boost not applied to the gain | 3 |
| fast table ignored | 8 |
| boost armed without the fast attack | 38 |
| count not floored at 1 | 10 |
| no cap (boost = count) | 3 |
| boost stepped before the gain of the same pass | 3 |
| count step never armed | 3 |

## Not done

- **A plugin control.** `analog_voice.h` never sets `fastAttack`, so the plugin plays as before. Done by ticket 68 (`synth.<l>.ampenv.transient`).
  TRANSIENT has no host parameter or rack part: the same design choice as SUSTAIN and INV ENV
  (inventory 24 step 2), left to the user.
- **`SmpFastAtk 0xE8`** (SKIP ATK, the sample section's): not the amp's word. Its handler `0xC00B8508` posts message 5, which a bank edit also sends
  (2.2.26); what it does to a sample voice needs a sample in the emulated flash (map: not yet
  specified). Open. Answered by ticket 67: it clears the key-on start flags in bank 4.
- Not read: the modulation term added to `a` (0 here), and a second gain factor `DM(0xC16E0)`
  (1 in every golden).
