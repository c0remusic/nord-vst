# 29 How panel edits rebuild

Type: task
Status: resolved
Blocked by: 28

## Question

The panel cases of ticket 28 rebuild in ways the CC rule (ticket 27) does not cover: every bank or
wave edit rebuilds, banks 3 / 4 write new words without old words, bank 4 writes two new words,
leaving bank 4 rebuilds the filter. What decides it?

## Answer

Detail: `docs/research/wave2-firmware.md` 2.2.26 (2026-12-09, listing + run).

- The oscillator module's message handler `0xC0009FD0`: a message stores its field and, with no
  rebuild pending, writes the old word and starts a timer whose callback commits (the new word).
  Message 0 to type 49 over a module built at 49 commits at once instead.
- A bank edit sends 6, 7, the wave object's records, 5; a wave edit the records (none when
  dropped); a dual mode edit 6, 7. The filter rebuilds the first time the bank leaves 4.
- The zero old word of `bank0` was a capture fault in `w2_ports.pairs` (count `0x28` read as an
  address after the filler zero), fixed.
- `RoutineWords::panel` (`source/synth/w2_routine.h`): five panel cases write for write; five
  spoils fail, message 5 is a blind spot.

Leaving bank 4 (2026-12-09, follow-up): a fixed parameter list is re-applied; filter enable = 1
is in it while the filter is on, its store is empty until then, so the first departure with the
filter on resends the filter type (message 0x25) and the filter rebuilds, same type. Cases
`leave4c` / `leave4d` / `leave4e`; port 8 of 8.

Panel state per slot (2026-12-09, follow-up): bank, wave, dual mode, the module's type and the
leave-bank-4 rebuild are each the focused slot's own (cases `slotbank`, `slotdual`, `slot4`,
slots 0 and 2); port 11 of 11.

The boot words
`w2_env.py` and `w2_pitch.py` replay, re-made with the fixed parser from a fresh capture, are
identical at the byte.
