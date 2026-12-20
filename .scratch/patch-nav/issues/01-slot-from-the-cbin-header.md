# 01: A patch's bank and slot, read from its CBIN header

Status: done (2026-12-14)
Blocked by: none

**What to build:** a framework-free reader that gives a `.ns4p`, `.ns4n` or `.ns4y` its bank (byte `0x0C`) and slot (byte `0x0E`, 0..63), and the display address: `A:21` for programs (bank letter, page = slot / 8 + 1, position = slot % 8 + 1), `1:21` for presets (bank number from 1). Spec, decision 2.

Facts measured on 2026-12-13: every RevK program bank holds 64 distinct slots; the 11 bundles have no duplicate slot inside a bundle, bytes `0x0D` and `0x0F` are 0 everywhere; RevK presets: piano banks 0–1 (96 files), synth banks 0–5 (384), slots 0..63.

- [x] Test over every factory program and preset, and the 11 bundles: the bank byte matches the `Bank X` folder, no slot is out of 0..63, White Grand reads `A:21` and Felt Upright `A:13` (the manual's examples)
- [x] Seen failing first on a known-bad input (one file's slot byte changed)
- [x] A file too short, or with another tag, gives no slot (not slot 0)

## Comments

2026-12-14: `source/ns4/slot.h` (`readSlot`, `address`) on `source/ns4/cbin.h`, which now holds the CBIN magic and tag check that `program.h`'s `validate` also calls. Test `patch_slot` (`tests/patch_slot_test.cpp`) over `content/ns4p/revk`, `content/ns4n/revk`, `content/ns4y/revk` (the RevK presets, copied from the Factory Restore backup) and `content/programs`. Known-bad, on a copy of revk: Felt Upright's slot set to 8 fails "no slot shared" and "A:13"; its bank set to 1 fails "the bank is the folder's" and "A:13". Worktrees need `content/ns4n` and `content/ns4y` junctions (added to gate25).
