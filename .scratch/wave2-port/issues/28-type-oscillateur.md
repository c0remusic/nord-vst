# 28 The oscillator type

Type: task
Status: resolved
Blocked by: 27

## Question

Every run keeps oscillator type 2. What sets the oscillator type of a rebuild?

## Answer

Detail: `docs/research/wave2-firmware.md` 2.2.25 (2026-12-09, run + snapshot + listing).

- No MIDI reaches it: the panel's `Edt_Syn_kOscBank` (`0xA7`) and `kOscWave` (`0xA8`) do. The
  edit is emulated by rewriting the parameter id of CC 12 / 13 / 14 on the CC path
  (`w2_boot.py --set-midi`, `w2_routine.py --panel`, `panel.json`).
- Type = the wave object of the bank's boot list (bank 0 by wave, bank 1 by wave >> 6 with a
  variant, bank 2 by wave >> 7, banks 3 / 4 one object each); the wave is clamped to the bank,
  and bank 3 drops the edit from wave 10.
- `RoutineWords::oscType` (`source/synth/w2_routine.h`), held on the routine of every new
  oscillator word of the three panel cases; four spoils fail.

Not ported: how panel edits rebuild (every edit rebuilds, bank 4's double new word, banks 3 / 4
without old word, bank 4 to 0 rebuilding the filter), one zero old word in `bank0` not understood,
and bank 2's objects past the first (waves from 128, out of the carrier's reach).
