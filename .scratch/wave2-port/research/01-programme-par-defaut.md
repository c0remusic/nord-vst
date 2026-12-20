# 01: Is a Wave 2 program in the OS v1.24 update?

- **Checked:** 2026-12-02
- **Ticket:** `.scratch/wave2-port/issues/01-programme-par-defaut.md`
- **Inputs (local, read only):** the unpacked update `wave2_out/` (`bank0_CODE.bin` 3,880,504 B
  linked at `0xC0000000`, `bank1_CODE.bin` 976,960 B, `bank0_SRAM.bin` 64,640 B, `bank1_SRAM.bin`
  49,344 B, `bank0_ARM0.bin` / `bank1_ARM0.bin` 732 B) and the container
  `Update Nord Wave 2 OS v1.24.exe`. nd-matrix-1 (`C:\tools\src\nd-matrix-1-fx`) was only read.
- **Scripts (scratchpad, not committed):**
  `C:\Users\LEETJ\AppData\Local\Temp\claude\d062cc698a67582e\04a350e8-8ca0-4dfb-bd70-845fba01be71\scratchpad\research01\`
  (`v7_schema.py`, `table.py`, `cmp_ids.py`, `survey.py`, `strs.py`, `magics.py`, `hexd.py`,
  `callees.py`, `codeshare.py`, `fieldreaders.py`). Run with
  `uv run --no-project --python 3.13 --with unicorn python -I v7_schema.py <bank0_CODE.bin> tools/wave2 --json v7.json`.

Tags: **run** = executed in the unicorn emulator (nothing from the inputs ran natively),
**listing** = read in the disassembly, **string** = string / byte match, **inferred** = reasoning.

## Answer

**No stored program exists in the update.** No program record, factory bank or init-program blob
is in `bank0_CODE`, `bank1_CODE`, the SRAM blocks or the container; and the SPI flash content
(where programs live) is not part of the update at all. **But the firmware carries a complete
default program implicitly:** the v7 schema routine `0xC01106B8` registers every field with
`{min, max, default, flags}`, and the default word is what the firmware's own defaults are made
of. On the Stage 4, the same edit framework (same descriptor layout, same `+0x18` default word)
boots a blank store into exactly these registry defaults (nd-matrix-1, verified there); on the
Wave 2 that last step is **inferred**, not run, because the Wave 2 boot does not reach the program
recall yet (`docs/research/wave2-firmware.md` 2.2.2).

So for ticket 04: a "minimal hand-built v7 program" needs no hand-chosen values. It is the table
below: 240 fields (213 `Edt_*`), each with its firmware default, grouped in the buffers the schema
registers; the Wave 2 program content proper is `Buffer_kMultiCommon` (40 fields) plus ten
`Buffer_kSlot*` buffers (144 fields per slot, slots A..D). What is **not** known is the
serialized byte format of a stored program (the bit order of a record); an injection at the
edit-value level (set field id = value through the edit framework) avoids needing it.

## Evidence

### 1. Where a program could be, and what each place holds

| Place | What it is | Program? | Tag |
|---|---|---|---|
| `bank0_CODE.bin` | the OS (ARM A32). File-kind tags `nw2s` `0xC03AA74C`, `nw2l` `0xC03AA754`, `nw2p` `0xC03AA75C`, `nlxp` `0xC03AA764` are names of storage volumes, used by the volume constructors `0xC015D258` ("Settings", record `0x2A0` B), `0xC015D320` ("Live", 5 x `0x2A0`), `0xC015D3EC` ("Program", `0x10` x `0x19` = 400 locations, record up to `0xA3E` B) | no record: the only strings are tags and screen text ("Reset Prog or Layer %c" / "to defaults" `0xC01D6E90` / `0xC01D6EA8`, "Layer Init" `0xC01D91BC`, "<empty>" `0xC01D1A40`) | listing (`0xC015D3EC..0xC015D41C`), string |
| `bank1_CODE.bin` | a second ARM image with the same reset code (first 16 words identical): the **factory test firmware** ("NW2 Test v%d.%02d" offset `0x936C4`, "NW2 Heat v%d.%02d" `0x936D8`, "Flash Erase OS/TP" `0x93864`, "Keyboard Calibration" `0x9382C`, DSP bus tests "FX to S2C1" `0x75BF8`) | no: zero `Edt_` strings; its "Program" / "Category" / "Waveform" (`0x75BD8..0x75BEC`) are labels of a dial test (`0xC000BE58`, ids `0xAC`/`0x8C`); non-code pages `0x76000..0x8FFFF` are a DSP test image (`0x76000`) and lookup tables (`0x80000`, descending words `0x2F, 0x2E, ...`) | string, listing |
| `bank0_SRAM.bin`, `bank1_SRAM.bin` | ARM code for internal RAM: 84 % / 79 % zero words, no page under 50 % code-or-zero, no string of 6+ chars, no `Edt_` | no | run of `codeshare.py`, `survey.py` |
| `bank*_ARM0.bin` | 732-byte ARM stub (91 % AL-condition words) | no | `codeshare.py` |
| container `.exe` | no `CBIN`, `nw2p`, `ns4p`, `p4sn` magic | no | `magics.py` |
| SPI flash | not in the update; the boot reads board configuration at `0xC014D8A4` (2.2.2 of the research doc) | not available on this machine | inferred |

### 2. The v7 schema carries a default for every field (run)

`0xC01106B8(obj, cfg)` calls `0xC00A6E64(obj, 7, cfg)` (stores the schema at `[0xC03B3638 + 4*7]`,
`0xC00A6E80`) and then 260 registrations through four functions (`callees.py`: `0xC00A5ED0` x133,
`0xC00A6458` x62, `0xC00A6490` x18, buffers `0xC00A4E08` x14; `0xC00A6E64` adds the SysFunc group
through `0xC00A64D8`). The two wrappers tail into `0xC00A5ED0(obj, id, name, desc, s0, s1)`, which
allocates a `0xD0`-byte field object and stores (listing `0xC00A5EF4..0xC00A6018`):

| Field object offset | Value | Source |
|---|---|---|
| `+0x00` | id | `r1` |
| `+0x04` | `[obj + 0xC68]` (current buffer) | |
| `+0x10 / +0x14 / +0x18 / +0x1C` | `desc[0..3]` = **min / max / default** / flags | `0xC00A6014`, `0xC00A6018`, `0xC00A6004`, `0xC00A6010` |
| `+0x70..+0x78` | 3 words of `s1` (`[0x74]` = width override, 0 = computed) | `0xC00A5F8C` |
| `+0x74` | if 0: bit count of `max - min` | loop `0xC00A6150` |
| `+0xC4..+0xCC` | 3 words of `s0`; `s0[0]` is the **MIDI CC** (`0x07` PipeVolume/MIDIVolume, `0x40` Sustain, `0x42` Sostenuto, `0x43` Soft, `0x0A` Pan, `0xE0000` pitch bend, `0xD0000` aftertouch), `0xFFFF` = none | `0xC00A5FE4`, run |
| `+0x80 + 0xC k`, k < 6 | per-variant words (width, span, ...); 6 = `cfg[0]` | meaning open |
| schema `[obj]`, `[obj + 4 + 4 i]`, `[obj + 0x5CC + 4 id]` | count, field list, id -> index | `0xC00A62AC..0xC00A62D4` |

The config `cfg` is the one the boot builds on its stack (`0xC00A7BCC..0xC00A7C30`:
`{6, 2, 2, 0, 4, 0x7D, ...}`), then `0xC00A7C70` calls the builder on a `0xC70`-byte object.

`v7_schema.py` runs `0xC01106B8` on such an object (operator new `0xC016CD6C` stubbed by a bump
allocator), logs every registration on entry and reads the 240 field objects back:
**240 fields, version word `[obj + 0xC6C]` = 7, logged descriptor = stored `+0x10/+0x14/+0x18`
for all 240**.

Checks, each seen failing first:
- the descriptor / field cross-check reports 50 MISMATCH lines when told to read the default from
  `+0x1C` (`--bad`), 0 with `+0x18` (it only bites on non-zero defaults: 50 of 240);
- the ids agree with the independent static extractor `tools/wave2/param_ids.py`
  (`--prefix Edt_`): 207 of 207 names whose id is a `mov r1, #imm` inside `0xC01106B8..0xC0114728`
  have the same id (6 `Edt_` ids are not `mov`-immediate and the 27 `Fnc_`/`Kbd`/`Morph` fields
  have another prefix); restricting the static list to the v1 routine `0xC01041F8..0xC0107BC4`
  instead gives 150 differing ids (`cmp_ids.py`);
- the `fieldreaders.py` scan first returned nothing because its LDR mask ignored the U bit; seen
  on three known `ldr` words, fixed. Its output (339 windows) was too generic to name the routine
  that applies defaults: see "not checked".

### 3. Default = the value the machine starts with (Stage 4: verified; Wave 2: inferred)

The Stage 4 edit registry is the same framework: `0xD4`-byte descriptors, `+0x10/+0x14/+0x18` =
min / max / default, `+0x70..+0x78` copied from the call (nd-matrix-1
`docs/research/arm-organ-messages.md` section 2, `tools/arm_boot.py` `ENTRY_DEFAULT = 0x18`).
There the booted machine holds those defaults: the default program's drawbars are the registry's
`8 8 8 8 0 0 0 0 0` (`organ-vox-start-state.md`, `keydown-zones.md` section 5), value cells read
the registry default in the settled snapshot (`fx-contexts.md` line 48, `kFx1Amt` 64), and the
boot sends `Fnc_Swell` at its registry default 100 (`organ-output-law.md` line 30). The Wave 2
defaults read the same way: `kArpRateClkDiv` default 54 is the Stage 4's registry default 54 that
nd-matrix-1 measured as 120 BPM (`crates/nord-core/src/synth/arp_rate.rs` line 94),
`kMstClkRate` default 120, `kFltFreq` 127, `kAmpEnvSus` 127, `kGainLevel` 95. The Wave 2 also
has a "Reset Prog or Layer %c to defaults" screen (draw `0xC00BEA54` / `0xC00BEAD0`, vtable
`0xC01DB100`, key handler `0xC00BF588`), whose action was not followed.

### 4. What a program is made of (the v7 field layout)

Groups follow the buffer registered before them (`0xC00A4E08(obj, id, name, desc)`). Program
content is `Buffer_kMultiCommon` plus the ten `Buffer_kSlot*` buffers; `Buffer_kSysGlobal`,
`SongCommon`, `ProgPos` and the six function groups (`SysFunc` 14 fields, `Kbd Pedal` 5,
`Morph` 5, `KbdSignal` / `KbdKey` / `KbdNoise` 1 each) are system state, not program (inferred from
the names). Bits are the widths `+0x74` the register function computes (or the override). Per slot:
772 bits (97 bytes); with `MultiCommon` 151 bits, four slots come to about 407 bytes, well under
the `0xA3E`-byte record of the Program volume, so the stored record is not just these fields
packed at these widths (inferred; record format not read).

A minimal program for ticket 04 = every program field at its **default** column; the values a
first note needs to differ from it are a choice for ticket 04 (e.g. `Edt_Com_kSlotEnable` default 1,
range 1..15, read as a slot mask = slot A only: inferred; `Edt_Syn_kOscMainCat` 0 / `kOscBank` 0 /
`kOscWave` 2 is the default oscillator choice, its meaning not traced).

### 5. Field table (run, `v7_schema.py` + `table.py`)

**Buffer_kProgPos** (buffer id `0x7`, descriptor word 1 = 6; 3 fields, 44 bits at the computed widths)

| id | name | min | max | default | bits | CC |
|---|---|---|---|---|---|---|
| `0x32` | Edt_Program_kPos | 0 | 399 | **0** | 10 | 0xc0 |
| `0x3f` | Edt_Program_kNameHash_Private | -2147483647 | 2147483647 | **0** | 32 |  |
| `0x40` | Edt_Program_kPosStatus | 0 | 2 | **0** | 2 |  |

**Buffer_kMultiCommon** (buffer id `0xa`, descriptor word 1 = 43; 40 fields, 151 bits at the computed widths)

| id | name | min | max | default | bits | CC |
|---|---|---|---|---|---|---|
| `0x52` | Edt_Com_kSlotFocus | 0 | 3 | **0** | 2 | 0x9 |
| `0x53` | Edt_Com_kSlotEnable | 1 | 15 | **1** | 4 | 0x8 |
| `0x55` | Edt_Com_kSlotSolo | 0 | 1 | **0** | 1 |  |
| `0x54` | Edt_Com_kSlotGroup | 0 | 15 | **0** | 4 |  |
| `0x56` | Edt_Com_kSlotLock | 0 | 1 | **0** | 1 |  |
| `0x57` | Edt_Com_kSlotEnableLock | 0 | 15 | **0** | 4 |  |
| `0x71` | Edt_Com_kSplEnable | 0 | 1 | **0** | 1 |  |
| `0x72` | Edt_Com_kSplEnableLow | 0 | 1 | **0** | 1 |  |
| `0x73` | Edt_Com_kSplEnableMid | 0 | 1 | **1** | 1 |  |
| `0x74` | Edt_Com_kSplEnableHigh | 0 | 1 | **0** | 1 |  |
| `0x75` | Edt_Com_kSplPosLow | 0 | 7 | **1** | 3 |  |
| `0x76` | Edt_Com_kSplPosMid | 0 | 7 | **4** | 3 |  |
| `0x77` | Edt_Com_kSplPosHigh | 0 | 7 | **7** | 3 |  |
| `0x78` | Edt_Com_kSplWidthLow | 0 | 2 | **0** | 2 |  |
| `0x79` | Edt_Com_kSplWidthMid | 0 | 2 | **0** | 2 |  |
| `0x7a` | Edt_Com_kSplWidthHigh | 0 | 2 | **0** | 2 |  |
| `0x60` | Edt_Com_kTransposeEnable | 0 | 1 | **0** | 1 | 0x15 |
| `0x61` | Edt_Com_kTransposeValue | -6 | 6 | **1** | 4 | 0x16 |
| `0x66` | Edt_Com_kKbdHold | 0 | 1 | **0** | 1 | 0x17 |
| `0x62` | Edt_Com_kMstClkRate | 30 | 240 | **120** | 8 |  |
| `0x63` | Edt_Com_kMstClkKBS | 0 | 1 | **0** | 1 |  |
| `0x67` | Edt_Com_kGainLevel | 0 | 127 | **95** | 7 | 0x3 |
| `0x58` | Edt_Com_kSlotLevelA | 0 | 127 | **127** | 7 | 0xc |
| `0x59` | Edt_Com_kSlotLevelB | 0 | 127 | **127** | 7 | 0xd |
| `0x5a` | Edt_Com_kSlotLevelC | 0 | 127 | **127** | 7 | 0xe |
| `0x5b` | Edt_Com_kSlotLevelD | 0 | 127 | **127** | 7 | 0xf |
| `0x5c` | Edt_Com_kSlotPanA | -60 | 60 | **0** | 7 | 0x10 |
| `0x5d` | Edt_Com_kSlotPanB | -60 | 60 | **0** | 7 | 0x11 |
| `0x5e` | Edt_Com_kSlotPanC | -60 | 60 | **0** | 7 | 0x12 |
| `0x5f` | Edt_Com_kSlotPanD | -60 | 60 | **0** | 7 | 0x13 |
| `0x68` | Edt_Com_kPitchStickRange | 0 | 9 | **1** | 4 | 0x14 |
| `0x50` | Edt_Com_kOctShiftGlobalEnable | 0 | 1 | **0** | 1 |  |
| `0x4f` | Edt_Com_kOctShiftGlobal | -6 | 6 | **0** | 4 | 0x18 |
| `0x7b` | Edt_Com_kMIDISlotA | 0 | 16 | **0** | 5 |  |
| `0x7c` | Edt_Com_kMIDISlotB | 0 | 16 | **0** | 5 |  |
| `0x7d` | Edt_Com_kMIDISlotC | 0 | 16 | **0** | 5 |  |
| `0x7e` | Edt_Com_kMIDISlotD | 0 | 16 | **0** | 5 |  |
| `0x7f` | Edt_Com_kVibFocus | 0 | 1 | **0** | 4 |  |
| `0x64` | Edt_Com_kMultiStorageResult | 0 | 9 | **0** | 4 |  |
| `0x65` | Edt_Com_kMultiEdit | 0 | 1 | **0** | 1 |  |

**Buffer_kSlotCommon** (buffer id `0xb`, descriptor word 1 = 8; 64 fields, 380 bits at the computed widths)

| id | name | min | max | default | bits | CC |
|---|---|---|---|---|---|---|
| `0x80` | Edt_Syn_kOctaveShift | -6 | 6 | **0** | 4 | 0x1c |
| `0x81` | Edt_Syn_kPitchStickEnable | 0 | 1 | **1** | 1 | 0x1a |
| `0x82` | Edt_Syn_kSustainEnable | 0 | 1 | **1** | 1 |  |
| `0x84` | Edt_Syn_kKbdHoldEnable | 0 | 1 | **1** | 1 | 0x1b |
| `0x83` | Edt_Syn_kWheelDirect | 0 | 4 | **0** | 3 |  |
| `0x87` | Edt_Syn_kVibratoMode | 0 | 5 | **0** | 3 | 0x33 |
| `0x85` | Edt_Syn_kVoiceMode | 0 | 2 | **0** | 2 | 0x31 |
| `0x86` | Edt_Syn_kGlideRate | 0 | 127 | **0** | 7 | 0x30 |
| `0xa6` | Edt_Syn_kOscMainCat | 0 | 3 | **0** | 2 |  |
| `0xa7` | Edt_Syn_kOscBank | 0 | 4 | **0** | 3 |  |
| `0xa8` | Edt_Syn_kOscWave | 0 | 4095 | **2** | 16 |  |
| `0xa9` | Edt_Syn_kOscPos | 0 | 16383 | **0** | 14 | 0xc2 |
| `0xaa` | Edt_Syn_kOscCtrl | 0 | 127 | **0** | 7 | 0x26 |
| `0xab` | Edt_Syn_kOscTuneFine | -50 | 50 | **0** | 7 | 0x24 |
| `0xac` | Edt_Syn_kOscTuneCoarse | -24 | 24 | **0** | 7 | 0x25 |
| `0xad` | Edt_Syn_kOscDualMode | 0 | 3 | **0** | 2 | 0x27 |
| `0xa0` | Edt_Syn_kOscEnvAtk | 0 | 127 | **0** | 7 | 0x2a |
| `0xa1` | Edt_Syn_kOscEnvDcy | 0 | 127 | **59** | 7 | 0x2b |
| `0xa2` | Edt_Syn_kOscEnvAmt | -60 | 60 | **0** | 7 | 0x2d |
| `0xa5` | Edt_Syn_kOscEnvDst | 0 | 2 | **0** | 2 | 0x2c |
| `0xa3` | Edt_Syn_kOscEnvMode | 0 | 1 | **0** | 1 | 0x2e |
| `0xa4` | Edt_Syn_kOscEnvVel | 0 | 1 | **0** | 1 | 0x2f |
| `0xae` | Edt_Syn_kOscWhlDir | 0 | 1 | **0** | 1 |  |
| `0xeb` | Edt_Syn_kSmpNameHash_Private | -2147483647 | 2147483647 | **0** | 32 |  |
| `0xea` | Edt_Syn_kSmpPosStatus | 0 | 2 | **0** | 2 |  |
| `0xe9` | Edt_Syn_kSmpPresets | 0 | 1 | **0** | 1 | 0x29 |
| `0xe8` | Edt_Syn_kSmpFastAtk | 0 | 1 | **0** | 1 | 0x28 |
| `0xc3` | Edt_Syn_kSmpFltEnable | 0 | 1 | **0** | 1 |  |
| `0xc4` | Edt_Syn_kSmpFltType | 0 | 5 | **0** | 3 |  |
| `0xc5` | Edt_Syn_kSmpFltFreq | 0 | 127 | **127** | 7 |  |
| `0xc6` | Edt_Syn_kSmpFltKbdTrk | 0 | 3 | **0** | 2 |  |
| `0xc7` | Edt_Syn_kSmpFltVelAmt | 0 | 127 | **0** | 7 |  |
| `0xc8` | Edt_Syn_kSmpVibRateUsage_EOL | 0 | 1 | **0** | 1 |  |
| `0xc9` | Edt_Syn_kSmpVibState | 0 | 127 | **0** | 7 |  |
| `0xca` | Edt_Syn_kSmpVibPitchModEnable | 0 | 127 | **0** | 7 |  |
| `0xcb` | Edt_Syn_kSmpVibPitchModC2 | 0 | 127 | **0** | 7 |  |
| `0xcc` | Edt_Syn_kSmpVibPitchModC4 | 0 | 127 | **0** | 7 |  |
| `0xcd` | Edt_Syn_kSmpVibPitchModC7 | 0 | 127 | **0** | 7 |  |
| `0xce` | Edt_Syn_kSmpVibPitchInvert | 0 | 127 | **0** | 7 |  |
| `0xcf` | Edt_Syn_kSmpVibAmpModEnable | 0 | 127 | **0** | 7 |  |
| `0xd0` | Edt_Syn_kSmpVibAmpModC2 | 0 | 127 | **0** | 7 |  |
| `0xd1` | Edt_Syn_kSmpVibAmpModC4 | 0 | 127 | **0** | 7 |  |
| `0xd2` | Edt_Syn_kSmpVibAmpModC7 | 0 | 127 | **0** | 7 |  |
| `0xd3` | Edt_Syn_kSmpVibFltModEnable | 0 | 127 | **0** | 7 |  |
| `0xd4` | Edt_Syn_kSmpVibFilterRatioC2 | 0 | 127 | **0** | 7 |  |
| `0xd5` | Edt_Syn_kSmpVibFilterRatioC4 | 0 | 127 | **0** | 7 |  |
| `0xd6` | Edt_Syn_kSmpVibFilterRatioC7 | 0 | 127 | **0** | 7 |  |
| `0xd7` | Edt_Syn_kSmpVibRate | 0 | 127 | **0** | 7 |  |
| `0xd8` | Edt_Syn_kSmpVibPolyphony | 0 | 127 | **0** | 7 |  |
| `0xd9` | Edt_Syn_kSmpVibFltLFOShape | 0 | 127 | **0** | 7 |  |
| `0xda` | Edt_Syn_kSmpVibResEnable | 0 | 127 | **0** | 7 |  |
| `0xdb` | Edt_Syn_kSmpVibResNotchNum | 0 | 127 | **0** | 7 |  |
| `0xdc` | Edt_Syn_kSmpVibResTargetPartial | 0 | 127 | **0** | 7 |  |
| `0xdd` | Edt_Syn_kSmpVibResFeedB | 0 | 127 | **0** | 7 |  |
| `0xde` | Edt_Syn_kSmpVibResFeedFW | 0 | 127 | **0** | 7 |  |
| `0xdf` | Edt_Syn_kSmpVibResDirect | 0 | 127 | **0** | 7 |  |
| `0xe0` | Edt_Syn_kSmpVibFluctAmt | 0 | 127 | **0** | 7 |  |
| `0xe1` | Edt_Syn_kSmpLoopFluctEnable | 0 | 127 | **0** | 7 |  |
| `0xe2` | Edt_Syn_kSmpLoopFluctRate | 0 | 127 | **0** | 7 |  |
| `0xe3` | Edt_Syn_kSmpLoopFluctPitchModAmt | 0 | 127 | **0** | 7 |  |
| `0xe4` | Edt_Syn_kSmpLoopFluctAmpModAmt | 0 | 127 | **0** | 7 |  |
| `0xe5` | Edt_Syn_kSmpLoopFluctResModAmt | 0 | 127 | **0** | 7 |  |
| `0xe6` | Edt_Syn_kSmpLoopFluctNotchNum | 0 | 127 | **0** | 7 |  |
| `0xe7` | Edt_Syn_kSmpLoopFluctTargetPartial | 0 | 127 | **0** | 7 |  |

**Buffer_kSlotVib** (buffer id `0x14`, descriptor word 1 = 10; 2 fields, 14 bits at the computed widths)

| id | name | min | max | default | bits | CC |
|---|---|---|---|---|---|---|
| `0x88` | Edt_Syn_kVibratoRate | 0 | 60 | **35** | 7 | 0x1e |
| `0x89` | Edt_Syn_kVibratoAmount | 0 | 50 | **25** | 7 | 0x1d |

**Buffer_kSlotArp** (buffer id `0xc`, descriptor word 1 = 31; 17 fields, 138 bits at the computed widths)

| id | name | min | max | default | bits | CC |
|---|---|---|---|---|---|---|
| `0x8c` | Edt_Syn_kArpRun | 0 | 1 | **0** | 1 | 0x4d |
| `0x6a` | Edt_Syn_kArpTarget | 0 | 1 | **0** | 1 |  |
| `0x8a` | Edt_Syn_kArpMode | 0 | 2 | **0** | 2 | 0x48 |
| `0x8b` | Edt_Syn_kArpModePtn | 0 | 1 | **0** | 1 | 0x49 |
| `0x8d` | Edt_Syn_kArpKbdSync | 0 | 1 | **0** | 1 | 0x47 |
| `0x8e` | Edt_Syn_kArpRange | 0 | 127 | **0** | 7 | 0x4c |
| `0x8f` | Edt_Syn_kArpPattern | 0 | 3 | **0** | 2 | 0x4b |
| `0x90` | Edt_Syn_kArpZigZag | 0 | 1 | **0** | 1 | 0x45 |
| `0x91` | Edt_Syn_kArpClkEnable | 0 | 1 | **0** | 1 | 0x44 |
| `0x92` | Edt_Syn_kArpRateClkDiv | 0 | 127 | **54** | 7 | 0x4a |
| `0x95` | Edt_Syn_kGateSeqLength | 1 | 15 | **7** | 4 |  |
| `0x97` | Edt_Syn_kGatePtnAcc | -2147483648 | 2147483647 | **0** | 32 |  |
| `0x98` | Edt_Syn_kGatePtnDur | -2147483648 | 2147483647 | **0** | 32 |  |
| `0x99` | Edt_Syn_kGatePtnPan | -2147483648 | 2147483647 | **0** | 32 |  |
| `0x96` | Edt_Syn_kGateSeqDivider | 0 | 8 | **4** | 7 |  |
| `0x93` | Edt_Syn_kGatePreset | 0 | 32 | **0** | 6 |  |
| `0x94` | Edt_Syn_kGatePresetDirty | 0 | 1 | **0** | 1 |  |

**Buffer_kSlotLFO** (buffer id `0xd`, descriptor word 1 = 3; 7 fields, 22 bits at the computed widths)

| id | name | min | max | default | bits | CC |
|---|---|---|---|---|---|---|
| `0x9a` | Edt_Syn_kLFODst | 0 | 3 | **0** | 2 | 0x6d |
| `0x69` | Edt_Syn_kLFOTarget | 0 | 1 | **0** | 1 |  |
| `0x9b` | Edt_Syn_kLFOWave | 0 | 4 | **0** | 3 | 0x50 |
| `0x9c` | Edt_Syn_kLFOClkEnable | 0 | 1 | **0** | 1 | 0x6e |
| `0x9d` | Edt_Syn_kLFORateClkDiv | 0 | 127 | **0** | 7 | 0x4f |
| `0x9e` | Edt_Syn_kLFOAmt | 0 | 127 | **0** | 7 | 0x4e |
| `0x9f` | Edt_Syn_kLFOWhlDir | 0 | 1 | **0** | 1 |  |

**Buffer_kSlotFlt** (buffer id `0xe`, descriptor word 1 = 5; 15 fields, 61 bits at the computed widths)

| id | name | min | max | default | bits | CC |
|---|---|---|---|---|---|---|
| `0x6b` | Edt_Syn_kFltTarget | 0 | 1 | **0** | 1 |  |
| `0xb6` | Edt_Syn_kFltType | 0 | 5 | **1** | 3 | 0x41 |
| `0xb7` | Edt_Syn_kFltFreq | 0 | 127 | **127** | 7 | 0x3b |
| `0xb8` | Edt_Syn_kFltRes | 0 | 127 | **0** | 7 | 0x3c |
| `0xb9` | Edt_Syn_kFltKbdTrk | 0 | 3 | **0** | 2 | 0x3f |
| `0xba` | Edt_Syn_kFltDrive | 0 | 3 | **0** | 2 | 0x3d |
| `0xbb` | Edt_Syn_kFltEnvAmt | 0 | 127 | **0** | 7 | 0x3e |
| `0xbc` | Edt_Syn_kFltEnvAtk | 0 | 127 | **0** | 7 | 0x34 |
| `0xbd` | Edt_Syn_kFltEnvDcy | 0 | 127 | **64** | 7 | 0x35 |
| `0xbe` | Edt_Syn_kFltEnvSus | 0 | 127 | **127** | 7 | 0x36 |
| `0xbf` | Edt_Syn_kFltEnvRls | 0 | 127 | **0** | 7 | 0x37 |
| `0xc0` | Edt_Syn_kFltEnvVel | 0 | 1 | **0** | 1 | 0x38 |
| `0xc1` | Edt_Syn_kFltEnvInv | 0 | 1 | **0** | 1 | 0x39 |
| `0xc2` | Edt_Syn_kFltWhlDir | 0 | 1 | **0** | 1 |  |
| `0xb5` | Edt_Syn_kFltEnable | 0 | 1 | **1** | 1 | 0x3a |

**Buffer_kSlotAmpEnv** (buffer id `0xf`, descriptor word 1 = 6; 7 fields, 32 bits at the computed widths)

| id | name | min | max | default | bits | CC |
|---|---|---|---|---|---|---|
| `0x6c` | Edt_Syn_kAmpEnvTarget | 0 | 1 | **0** | 1 |  |
| `0xaf` | Edt_Syn_kAmpEnvAtk | 0 | 127 | **0** | 7 | 0x52 |
| `0xb0` | Edt_Syn_kAmpEnvAtkFast | 0 | 1 | **0** | 1 | 0x51 |
| `0xb1` | Edt_Syn_kAmpEnvDcy | 0 | 127 | **64** | 7 | 0x53 |
| `0xb2` | Edt_Syn_kAmpEnvSus | 0 | 127 | **127** | 7 | 0x54 |
| `0xb3` | Edt_Syn_kAmpEnvRls | 0 | 127 | **0** | 7 | 0x55 |
| `0xb4` | Edt_Syn_kAmpEnvVel | 0 | 3 | **0** | 2 | 0x56 |

**Buffer_kSlotFx** (buffer id `0x10`, descriptor word 1 = 6; 6 fields, 20 bits at the computed widths)

| id | name | min | max | default | bits | CC |
|---|---|---|---|---|---|---|
| `0x6d` | Edt_Effects_kFxTarget | 0 | 1 | **0** | 1 |  |
| `0xee` | Edt_Effects_kFxClkEnable | 0 | 1 | **0** | 1 | 0x58 |
| `0xed` | Edt_Effects_kFxType | 0 | 6 | **0** | 3 | 0x57 |
| `0xef` | Edt_Effects_kFxRateClkDiv | 0 | 127 | **64** | 7 | 0x5a |
| `0xf0` | Edt_Effects_kFxAmt | 0 | 127 | **64** | 7 | 0x59 |
| `0xec` | Edt_Effects_kFxEnable | 0 | 1 | **0** | 1 | 0x5b |

**Buffer_kSlotDly** (buffer id `0x12`, descriptor word 1 = 9; 12 fields, 52 bits at the computed widths)

| id | name | min | max | default | bits | CC |
|---|---|---|---|---|---|---|
| `0x6f` | Edt_Effects_kDlyTarget | 0 | 1 | **0** | 1 |  |
| `0xf2` | Edt_Effects_kDlyClkEnable | 0 | 1 | **0** | 1 | 0x5c |
| `0xf3` | Edt_Effects_kDlyRateClkDiv | 0 | 16383 | **8192** | 14 | 0x5e |
| `0xf4` | Edt_Effects_kDlyRateTap_DNU | 0 | 16383 | **8192** | 14 |  |
| `0xf5` | Edt_Effects_kDlyMix | 0 | 127 | **64** | 7 | 0x5d |
| `0xf6` | Edt_Effects_kDlyMode | 0 | 1 | **0** | 1 | 0x60 |
| `0xf7` | Edt_Effects_kDlyFbkPingPong | 0 | 1 | **0** | 1 | 0x62 |
| `0xf8` | Edt_Effects_kDlyFbkFilt | 0 | 3 | **0** | 2 | 0x63 |
| `0xf9` | Edt_Effects_kDlyFbkAmt | 0 | 127 | **64** | 7 | 0x5f |
| `0xfa` | Edt_Effects_kDlyFbkFx | 0 | 3 | **0** | 2 | 0x6c |
| `0xfb` | Edt_Effects_kDlyFbkDeep | 0 | 1 | **0** | 1 | 0x64 |
| `0xf1` | Edt_Effects_kDlyEnable | 0 | 1 | **0** | 1 | 0x61 |

**Buffer_kSlotEQ** (buffer id `0x11`, descriptor word 1 = 8; 8 fields, 38 bits at the computed widths)

| id | name | min | max | default | bits | CC |
|---|---|---|---|---|---|---|
| `0x6e` | Edt_Effects_kEqTarget | 0 | 1 | **0** | 1 |  |
| `0x100` | Edt_Effects_kEqType | 0 | 1 | **0** | 1 | 0x6a |
| `0xfd` | Edt_Effects_kEqTreble | -60 | 60 | **0** | 7 | 0x68 |
| `0xfe` | Edt_Effects_kEqBass | -60 | 60 | **0** | 7 | 0x66 |
| `0x101` | Edt_Effects_kEqMidFreq | -60 | 60 | **0** | 7 | 0x6b |
| `0x102` | Edt_Effects_kEqMidGain | -60 | 60 | **0** | 7 | 0x67 |
| `0xff` | Edt_Effects_kEqDrive | 0 | 127 | **0** | 7 | 0x65 |
| `0xfc` | Edt_Effects_kEqEnable | 0 | 1 | **0** | 1 | 0x69 |

**Buffer_kSlotRvb** (buffer id `0x13`, descriptor word 1 = 6; 6 fields, 15 bits at the computed widths)

| id | name | min | max | default | bits | CC |
|---|---|---|---|---|---|---|
| `0x70` | Edt_Effects_kRvbTarget | 0 | 1 | **0** | 1 |  |
| `0x104` | Edt_Effects_kRvbType | 0 | 4 | **2** | 3 | 0x73 |
| `0x105` | Edt_Effects_kRvbColor | 0 | 2 | **0** | 2 | 0x75 |
| `0x107` | Edt_Effects_kRvbModulate | 0 | 1 | **0** | 1 | 0x76 |
| `0x106` | Edt_Effects_kRvbAmt | 0 | 127 | **64** | 7 | 0x71 |
| `0x103` | Edt_Effects_kRvbEnable | 0 | 1 | **0** | 1 | 0x74 |

## Not checked

- **The routine that writes the defaults into the edit values on the Wave 2** (boot init or the
  "to defaults" action behind `0xC00BF588`). Found on neither path; the claim that the Wave 2
  starts from these defaults rests on the Stage 4 runs (section 3).
- **The serialized program record** (`nw2p` volume, record up to `0xA3E` bytes): bit order, header,
  name, CRC. Not read. The per-variant words `+0x80 + 0xC k` (6 variants) probably belong to the
  serializer; meaning open.
- **Which fields are per slot.** The four `Edt_Com_kSlotLevelA..D` show slots A..D; that the
  `Buffer_kSlot*` fields exist once per slot is inferred from the buffer names, not traced.
- **The SPI flash content.** Not available; a dump of a real unit would hold the factory programs.
- `bank1_CODE.bin` was surveyed (strings, code density, the uses of its "Program" string), not
  disassembled in full.
- The descriptor flags word `desc[3]` (`+0x1C`) is 0 for all 240 fields; `s1[0]` takes 1, 2 or 6
  (6 on continuous knobs, 2 on most switches); meaning not established.
