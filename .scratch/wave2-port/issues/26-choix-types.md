# 26 Which types a rebuild picks

Type: task
Status: resolved
Blocked by: 25

## Question

Ticket 25 found the slot of a rebuild. What picks its oscillator and filter types?

## Answer

Detail: `docs/research/wave2-firmware.md` 2.2.23 (2026-12-09, run + listing).

- **Filter.** `Edt_Syn_kFltType` (parameter `0xB6`, CC 65, `value * 6 >> 7`) through
  `0xC01D3418` while `Edt_Syn_kFltEnable` (`0xB5`, CC 58, `value * 2 >> 7`) is 1; type 6
  (`0x125360`, the filter off) when it is 0. Translator `0xC00B88BC` / `0xC00B9540`, message
  `0x25` to the filter module.
- **Oscillator.** No CC reaches its type: every run keeps type 2.
- `RoutineWords::filterType` and the CC scalings (`source/synth/w2_routine.h`); `w2_routine`
  builds every word from the case's MIDI: 7 of 7 cases (new `cc65`, `cc58,61,65`), 55 rebuilds;
  two spoils fail, one passes (the enable's scaling below 64 makes no rebuild to check).

Not ported: the oscillator type, which events rebuild, and the translator's other parameters.
