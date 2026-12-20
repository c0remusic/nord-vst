# 67 SKIP ATK (SmpFastAtk 0xE8) and the key-on start flags

Type: task
Status: resolved
Blocked by: 64

## Question

`Edt_Syn_kSmpFastAtk` (`0xE8`, SKIP ATK; inventory 24, left open by ticket 64): what does it send
to the voice core, and what does that do?

## Answer

Detail: `docs/research/wave2-firmware.md` 2.2.64 (2026-12-11, run + listing).

- **The edit (listing).** The handler `0xC00B8508` reads kOscBank (`0xA7`) and the parameter and
  sends the oscillator module message 5 with `0x10000` when the bank is 4 and SKIP ATK is 1, else
  0. A bank edit sends message 5 too (2.2.26). Message 5 (`0xC000BDEC`) stores the flag in the
  module and starts the deferred commit.
- **What reaches the voice core (run).** Carried on CC 14 (parameter `0x5A` rewritten to `0xE8`,
  as `w2_routine.py --panel` carries the oscillator), SKIP ATK in bank 4 changes two words only:
  the key-on start flags `DM(0xC20BA)` / `DM(0xC20BB)` (both equal), 0 with SKIP ATK, 1 without.
- **The rule (listing `0xC012250C..0xC0122598`, run).** Every oscillator commit writes the flags:
  1 for type 0 (bank 0 wave 0), the inverse of the SKIP ATK field for type 49 (banks 3 and 4),
  0 for every other type (type `0x2D`, bank 1, by a path of its own: 0 for variants 0 and 1). So
  SKIP ATK acts in bank 4 only; in bank 3 a bank edit clears the field.
- **What the flags do (oracle, run).** At the key on, with attack CC 0 and the flag set, the amp
  envelope starts at 0.9 and the second envelope at 1 (2.2.9's start levels); at any other attack,
  or flag 0, nothing changes. SKIP ATK therefore makes a bank-4 note start its envelopes from 0.
- **Goldens.** `skip.json` (`tools/wave2/w2_skip.py`): 37 events in 3 cases (bank 4 with SKIP
  ATK toggled and bank changes around it; SKIP ATK set before bank 4; bank 1's variants and bank
  0's waves). `env-amp.json` and `env-2.json` gain the start flag at each attack value (and with
  the fast attack, amp).
- **Port.** `RoutineWords::keyOnStartFlag`, `RoutineWords::skipField`
  (`source/synth/w2_routine.h`); `AdsrSettings::startFlag` in `w2::AdsrEnv`
  (`source/synth/w2_env.h`). ctest `w2_skip` (37 of 37 events; negative controls: the flag as SKIP
  ATK in bank 4 without the type, the field without the bank) and `w2_env`.

## Not done

- **A plugin control, and the flag in the plugin.** Done by ticket 72 (SAMPLES sets it unless SKIP
  ATK; ANALOG never). Before it, the plugin's voice never set `startFlag`.
  On the Wave 2 every rebuild of bank 0 wave 0 (the sine) sets it, so a sine note with attack 0
  starts its amp at 0.9 there and at 0 in the plugin. Wiring it changes how existing layers
  sound: the user's call.
- What a sample voice (bank 4) does with the module's SKIP ATK field beyond the flags: no core-1
  word other than the flags differs, so nothing more reaches the voice core in this emulation.
- Type `0x2D` variants 2..4 (waves 128 and up, beyond the carrier) and the listing's `else 0`
  start (a key on over a live level: a voice steal, not ported).
