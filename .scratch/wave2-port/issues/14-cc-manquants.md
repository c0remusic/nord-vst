# 14 Find the CCs of the envelope words left without one

Type: task
Status: resolved
Blocked by: 13

## Question

Ticket 13 left three envelope behaviours behind words whose CC was not found: the third
envelope's other mode (`DM(0xC1B34)`) and the key-on start levels of the amp and second
envelopes. Which CCs write them, and what do those modes do?

## Answer

**One found and ported, two have no CC** (2026-12-04, run). Detail:
`docs/research/wave2-firmware.md` 2.2.10.

- All 120 CCs at 0, 64 and 127 after a note on, then targeted sequences.
- **CC 46 is the third envelope's hold mode.** < 64 writes `DM(0xC1B34)` = 0, >= 64 writes 1.
  Mode 1: the attack holds at 1 while the key is held; the decay starts at the key off. Poking
  the one word gives the same envelope as CC 46's whole 132-word block. `w2_env.py` adds 19
  `mode=1` cases to `env-3.json` (the 37 earlier ones recaptured identical); `AdSettings::hold`
  ports it, latched at the key on as the listing does. ctest `w2_env`: 146 of 146. Seen failing
  without the hold: 13 of the 19 mode cases (the other 6 never reach 1 before the key off).
- **Ticket 13 misread the start-level flags.** A trace at `0x120657` shows `I4` = `0xC20CA`, so
  the flags are `DM(0xC20BA)` / `DM(0xC20BB)`, not `DM(0xC1B1A)` / `DM(0xC1B1B)`. Only the boot
  writes them (0); no ARM message, no CC, no store by the voice core. Neither start level
  (amp 0.9, second envelope 1) is reachable from MIDI: nothing to port.
- Found on the way, inferred: CC 45 writes `DM(0xC1CF8)` bipolar (-1 / 0 / 1 at 0 / 64 / 127);
  CC 62 writes `DM(0xC1CF9)` = `v / 127`, negated by CC 57 >= 64 (sign word `DM(0xC1C0B)`); CC 56
  writes `DM(0xC1CFB)` / `DM(0xC1C0D)`. Read as the second envelope's amount, invert and a
  switch; what they do to the sound is not run.
- Sweeps at 64 and 127 moved the edited part (words landed `0x3C` / `0x12` / `0x20` per part
  further): one CC at those values selects the part. Not identified.
