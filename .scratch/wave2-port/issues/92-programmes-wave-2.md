# 92 Wave 2 programs in the plugin, and a WAVE 2 source in the browser

Status: in-progress (2026-12-18)
Asked by the user on 2026-12-18 ("il faudrait une catégorie wave 2 dans le browser"), admitted
into v1 the same day ("Avant la v1"), an exception to the v1 freeze.

## Corpus

400 `.nw2p` under `content/nw2p/` (not committed, as all Nord content): `usine/` the Wave 2 Factory
Restore RevC v1.14 (350, banks A..N), `J3PO/` (26), `SynthSei/` (24). The 226 samples of the
restore the collection lacked went to `content/samples/` (816 to 1042 files).

## Format (VERIFIED on the 400 files)

The Stage 4's container: `CBIN`, u32 LE 1, tag `nw2p`, bank and slot u16 LE at 0x0C / 0x0E,
category byte at 0x10, version 301 LE at 0x14 and BE at 0x2C, CRC-32 of 0x2C..EOF at 0x18; then 41
length-prefixed blocks ending exactly at EOF: MultiCommon (63 B), and for each of the four slots
A..D ten blocks in buffer-id order: Common 54, Arp 32, LFO 14, Flt 45, AmpEnv 25, Fx 14, EQ 11,
Dly 27, Rvb 9, Vib 3. All 400 files clean (header, CRC, chain).

Field layout: OpenNord's `src/lib/nw2/layout.generated.ts` (rsteel1/opennord at b815d86, AGPL-3.0,
"Wave 2 OS 1.24 registry"), 1196 fields, downloaded with the user's agreement on 2026-12-18. Every
field of every file is in its range (the four sample hashes are raw u32, read as such). The v7
schema of `research/01-programme-par-defaut.md` agrees on names, ranges and defaults. A
morphable knob carries five morph buffers after its value: Impulse (8 bits, target - min + 1, 0
none), then Wheel, Pedal, After Touch, Velocity (8 bits, -127..127 offset).

## Slices

1. Reader: `source/nw2/` (layout generated from the JSON, reader on the CBIN chain), held to the
   corpus (every file read, every value in range) and to a Python reference.
2. Import: a Wave 2 program onto the SYNTH section (mapping below), through `openLater` like a
   Stage program.
3. Browser: a WAVE 2 source (`content/nw2p/<source>/Bank X/`), its banks and slots from the CBIN
   place.

## Open decisions (the user's)

- Four slots, three SYNTH layers.
- The Wave 2's effects per slot (Fx, EQ, Delay, Reverb) onto the Stage 4's layer effects.
- Morphs: the Wave 2's five sources against the Stage 4's three.

## Answer (2026-12-18)

Decisions taken with the user: the three recommended answers (first three lit slots on SYNTH A..C,
a fourth named; effects on the Stage units type for type, EQ on AMP without model; Wheel / AT /
Pedal morphs, Impulse and Velocity counted). Value lists read from the OS image's registration
code (0xC00FEE68..). Code: `tools/nw2_layout.py`, `source/nw2/`, `source/plugin/Wave2Import.h`,
the `W2 <folder>` sources of `patch_library.h`. Tests `nw2_program`, `wave2_import`, `patch_library`.

Census of the first three lit slots (948 layers): 240 samples, 98 W2 SAW, 56 W2 WAVE TABLE, 554
silent and named (Analog waves other than the saw, and FM: no stage in the voice yet). Wiring the
ported bank 0 routines of `w2_osc.h` would recover most of them: a follow-up for the user.
