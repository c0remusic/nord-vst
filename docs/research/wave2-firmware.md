# Nord Wave 2 OS v1.24: what the firmware holds for nord-vst

- **Checked:** 2026-12-02
- **Inputs (local, never committed):** `Update Nord Wave 2 OS v1.24` unpacked to
  `bank0_CODE.bin` (3,880,504 bytes, SHA-256 `602c1355…191294b`), the Stage 4 image
  `content/firmware/ns4_bank0_CODE.bin` (SHA-256 `bfc4d8b8…4f758a708d`). Both are ARM (A32) code
  linked at `0xC0000000`, the same reset code word for word.
- **Tools (read-only analysis, this repo):** `tools/wave2/` — `strings_grep.py`, `strings_range.py`,
  `xref.py`, `arm_dis.py`, `fnmatch.py`, `param_ids.py`, `param_reads.py`, `jumptable.py`, `w2emu.py`
  (own unicorn harness), `w2_arp.py`, `events_summary.py`. nd-matrix-1 was only read (its
  `ns4_dsp_images.py` and `ns4_dsp_ldr.py` were run on copies into the scratchpad); its git status
  stayed clean.
- **Committed numbers:** `docs/research/data/wave2/` (`arp-presets.json`, `arp-compile.json`,
  `arp-player.json`, `arp-rates.json`), derived values only.

Tags: **run** = executed in the unicorn emulator, **listing** = read in the disassembly,
**string** = string or pointer match only, **inferred** = reasoning, not checked.

## 0. Summary

1. The Wave 2's arpeggiator and gate pattern engine **is the Stage 4's**. The pattern compiler,
   the record player, the rate update, the 128-entry rate table, the step grids and the 28 pattern
   presets agree with the Stage 4 on every input tried (run). The one code difference found: the
   Wave 2 player has no `0x10000` hit window (run). The "gate sequencer" is the pattern of the
   Stage 4's Arp/Gate section under new names (`kGatePtn*` = Stage 4 `kArpPtn*`); it reaches the
   sound as **note events** to the voice note-on, with pan and accent in the event (run for the
   events, listing for the consumer).
2. The `kGateTrigMask/Shape/Duration(R)` "trigger" gate sequencer and `kGateStereo` exist **only in
   the oldest program schema (version 0)** and carry the `_EOL` marker; the live schema (version 7)
   does not register them (listing). They are a converter's input, not a feature of v1.24.
3. RANDOM and ZIG ZAG are **not Wave-2-only**: the Stage 4 has `kArpDir` (values UP, DOWN,
   UP/DOWN, RANDOM, used by 8 factory layers) and `kArpZigZag` (nd-matrix-1
   `tools/ns4_arp_modes.py`, factory census). The note walk is the same routine in both images
(Stage 4 `0xC01DC280`, Wave 2 `0xC012936C`, section 1.5) and is ported in
`source/synth/arp_walk.h`.
4. Of the Wave-2-only synth functions, the **sample vibrato / loop-fluctuation model** (32 ids), the
   **sample filter** and the **dual oscillator mode** are forwarded by the ARM to the DSP as raw
   messages (listing): their logic is DSP-side. Envelope sustain, filter env invert, wheel
   direction, wavetable position and fast attack are read by table-driven code the getter scan
   does not see: side open.
5. The Wave 2's two loader-format DSP images parse with nd-matrix-1's `ns4_dsp_ldr.py` (run); its
   voice cores share 58-60 % of their 12-byte chunks with the Stage 4's synth voice core (PNO
   core 2), against 8-11 % with the unrelated cores (run). Running them needs a Wave 2 message
   stream; not tried.

## 1. Arpeggiator and gate sequencer

### 1.1 Routine map

| role | Stage 4 | Wave 2 v1.24 | how found | tag |
|---|---|---|---|---|
| pattern compiler (Dur/Pan/Acc words to 16-byte records) | `0xC02424DC` | `0xC014CB84` | W2: the call after the store `[obj+0x24] = steps * 2` at `0xC00B7F30`, and after the three pattern-word stores at `0xC00B8DB4` | listing |
| record player (pattern object listener) | `0xC023B3EC` | `0xC014BE68` | signature `bic #0xe00000` / `lsr #0x15` / `orr ..., lsl #11` (`0xC014BE8C`, `0xC014BF14`) | listing |
| Glue rate update (dial to clock rate) | `0xC011A51C` | `0xC00B61E8` | holds the constants `24000.0`, `2**19`, `60.0` of the rate formula (pool `0xC00B636C..0xC00B6374`) | listing |
| Glue arp listener (records to voice) | `0xC0123A18` | `0xC00BDA24` (devirtualised from vtable method `0xC00B8290`, compared at `0xC014C028`) | same shape: `[ev] == 1`, byte `+0x648` / `+0x850`, time `+0xF0`, `[obj+0x24] == 1` gives `0x80` | listing |
| voice note-on called by the listener | `0xC01E81DC` | `0xC0131CD4` | `bl` at `0xC00BDAB0` with `r1 = 0x80`, `r3` = pan | listing |
| arp object setter (mode, direction, zig zag) | the Glue's cases: kArpDir (id 0x110) `0xC011C0A8`, `{0, 1, 2, 3}` to `{0, 1, 2, 4}` at `[eng+0x20]`; kArpZigZag (id 0x111) `0xC011C530`, `!= 0` at `[eng+0x2C]` (run, `tools/ndm1_arp_oracle.py`) | `0xC0131F8C` (field 3 mode, 2 direction, 4 zig zag; called at `0xC00B8B0C..0xC00B8B64`) | listing |
| arp tables per layer: pattern object / clock | `0xC054CBD0` / `0xC054CC10` | `0xC03C3AEC` / `0xC03C3964` | listing |
| data base of grids and rate table | `0xC02BBF98` | `0xC01D2358` (free-run grid `+0x620` = `0xC01D2978`, boot grid `+0x828` = `0xC01D2B80`, rate table `+0xA9C` = `0xC01D2DF4`, Master Clock division table `+0xA30`) | listing |
| pattern presets (28 entries) | `0xC02BA860`, 20 bytes each | `0xC01DACF0`, **24 bytes** each (one more word, always 0) | pointer to `"Alien Font1"` (`0xC01D9DF8`) | run |
| time base counter | `0x80001DC0` | `0x8000C008` | listing |

The Wave 2's Glue offsets differ from the Stage 4 (layer index `+0x58` for `+0x64`, Master Clock
flag `+0x94` for `+0xCC`, dial `+0x90` for `+0xC8`, clock rate `[clock+0x40]` for `+0x38`); the
pattern object keeps the Stage 4 layout (`+0x10` grid, `+0x14` previous phase, `+0x18/0x1C/0x20`
pattern words, `+0x24` slots, `+0x28` gate flag, `+0x2C/0x30..` records, `+0xB4` ticks, `+0xB8`
accent count, `+0xBC` sounding, `+0xC0/0xC4` listeners) (listing, then run).

### 1.2 Goldens: both firmwares on the same inputs

`tools/wave2/w2_arp.py` runs the Stage 4 and the Wave 2 routine in two unicorn instances and diffs
the outputs. Every check was first seen failing on a known-bad input.

| check | result | known-bad seen failing | tag |
|---|---|---|---|
| `presets`: 28 entries, name / flag / steps / both step strings | **0 of 28 differ**; the extra Wave 2 word is 0 in all 28 | with the Stage 4 stride (20 bytes) on the Wave 2 table: 28 of 28 differ | run |
| `compile`: records `{type, tick, pan, acc}` per slot, `[obj+0xB4]`, `[obj+0xB8]` | **0 of 528 differ** (28 presets + 500 seeded random Dur/Pan/Acc words, 1..16 steps) | `--selftest` (Wave 2 run with one step more): 78 of 78 differ | run |
| `player`: events handed to the listener over 2 cycles, both grids, gate flag `[obj+0x28]` 0 and 1, call every `2**15` phase units | **0 of 120 runs differ** in (phase, kind, index); all six event words also agree in the inspected runs (`events_summary.py`) | `--selftest`: 8 runs differ | run |
| `player` with calls every `0x18000` units | **120 of 120 differ**: the Stage 4 drops a grid point more than `0x10000` behind the call, the Wave 2 plays it late | the difference itself | run |
| `rates`: rate table bytes and `[clock+rate]` for raw 0..127 (free run, not triplet) | tables equal; **0 of 128 rates differ** (raw 0: 11.6508 units per tick, raw 127: 873.81) | — (a real difference would show; not provoked) | run |

The Wave 2's missing window (listing `0xC014BEC4..0xC014BEE8`: it tests `g <= phase` and
"crossed since the previous call", without the Stage 4's `phase < g + 0x10000` at `0xC023B46C`)
only matters when the player is called less often than every `0x10000` phase units.

Event words the listener receives (`0xC014C0D4..0xC014C120`, run): `+0` kind (1 note on, 0 note
off), `+4` arp note index (`cycle quotient * ticks + record tick`), `+8` ticks per cycle
(`[obj+0xB4]`), `+0xC` pan code of the step (0 C, 1 L, 2 R), byte `+0x10` "pattern has accents"
(`[obj+0xB8] != 0`), `+0x14` "this step is accented" (`acc == 1`). With gate flag 0, a legato record
first sends a pseudo note-off (event of zeros); with gate flag 1 it does not.

Golden files: `arp-presets.json` (28 Wave 2 presets), `arp-compile.json` (Wave 2 records of the 28
presets), `arp-player.json` (Stage 4 and Wave 2 events, 30 cases x 2 grids x 2 flags),
`arp-rates.json` (raw, table BPM, Wave 2 clock rate).

### 1.3 How the gate pattern reaches the sound

**Note events, not an amplitude gate word.** The player hands each record to the Glue arp
listener (run, events above). The Wave 2 listener `0xC00BDA24` is the Stage 4's `0xC0123A18`
(listing, same structure); on a note on it calls the voice note-on `0xC0131CD4(obj, 0x80, 0, pan)`
(`0xC00BDAB0`), then builds a ring message from a value it clamps to 600 (`cmp r3, #0x258` at
`0xC00BDABC`, ring table `0xC03BF954`; meaning of the value not read) (listing). On the Stage 4 the same path ends in a key word
whose two low bits are the pan lane (nd-matrix-1 `docs/research/arp-pan-lanes.md`, run there);
that the Wave 2 does the same is **inferred** from the identical listener and event.

### 1.5 The note walk: UP, DOWN, UP/DOWN, RANDOM, ZIG ZAG (found, ported)

The arp object setter `0xC0131F8C` stores the direction in the walk object at `+0x1C` (panel value
through `0xC01D3408` = `{0, 1, 2, 4}`), the mode at `+0x24`, ZIG ZAG at `+0x28` and the range at
`+0x640/+0x644` (listing). The only readers of `+0x640/+0x644` are the walk `0xC012936C` and its
UP/DOWN helper `0xC012926C` (listing). The Stage 4 has the same routine at `0xC01DC280` (fields
`+0x20`, `+0x28`, `+0x2C`, step `+0x40`, pool `+0x844..+0x84C`), found through the RANDOM constants.

| direction | Arp mode, pool size `N = n (o + 1) + min(n, p)` | ZIG ZAG |
|---|---|---|
| 0 UP | `s mod N` | step map `s/2 + 2 (s mod 2)`: 0 2 1 3 2 4 .. |
| 1 DOWN | `N - 1 - (s mod N)` | same map |
| 2 UP/DOWN | `r = s mod (2N - min(N, 2))`, reflected above `N` | own cycle of period `4 (N - 3)` (N > 3) |
| 3 DOWN/UP | `N - 1 -` UP/DOWN (not reachable from the panel) | |
| 4 RANDOM | `((lcg + lfsr) & 0xFF) N >> 8` | ignored |

RANDOM: LCG `x * 0x0BB38435 + 0x3619636B` and Galois LFSR (shift, XOR `0x1D872B41` on carry), both
seeded `0x12345678` in the image data (Wave 2 `0xC03AE9D8` / `0xC03AE9C4`, Stage 4 `0xC052B8B8` /
`0xC053B608`); newlib `rand()` is not used. Poly / Gate modes return the whole chord with its first
`(q - 1) mod n + 1` notes lifted one octave block, `q` walking `n o + min(n, p) + 1` positions.

`tools/wave2/w2_walk.py`: Stage 4 vs Wave 2, 1360 sequences x 48 steps (5 directions, ZIG ZAG,
Arp / Poly, n 1..6, o 0..3, p 0 / 1 / n) plus 2 x 1000 RANDOM steps: **0 differ** (run); with the
Wave 2's ZIG ZAG inverted, 882 of 1360 differ. Ported to `source/synth/arp_walk.h`, held step for
step by `tests/arp_walk_test.cpp` (67,280 steps); seen failing on a mutated LFSR polynomial (10,013
failures) and a mutated ZIG ZAG map (10,296) before passing.

### 1.4 Parameters: what is new on the Wave 2

The Wave 2 registers three program schemas (`0xC00A6E64(obj, version, ...)`): version 0 at
`0xC0107BC4` and version 1 at `0xC01041F8`, both built in the converter `0xC00B4774` /
`0xC00B4904`, and version 7 at `0xC01106B8`, built at boot (`0xC00A7C70`) (listing; `param_ids.py`
extracts the 112 / 86 / 90 ids).

| Wave 2 v7 id | name | Stage 4 counterpart | handler on the Wave 2 (dispatcher `0xC00B8298`) |
|---|---|---|---|
| `0x8C` | ArpRun | `kArpRun` | |
| `0x8A` | ArpMode | `kArpMode` (Arp / Poly / Gate) | setter field 3 (`0xC00B8B0C`) |
| `0x8F` | ArpPattern | `kArpDir` | mapped through `0xC01D3408` = `{0, 1, 2, 4}` then setter field 2 (listing): four directions, internal code 3 unused |
| `0x90` | ArpZigZag | `kArpZigZag` | setter field 4, as a bool |
| `0x8B` | ArpModePtn | `kArpPtnEnable` (inferred: value 1 compiles the words, else zeros, `0xC00B8D90`) | |
| `0x95` / `0x97` / `0x98` / `0x99` | GateSeqLength / GatePtnAcc / GatePtnDur / GatePtnPan | `kArpPtnLen/Acc/Dur/Pan` | read at `0xC00B8D5C..0xC00B8D7C`, stored at `[obj+0x18/0x1C/0x20]` |
| `0x93` / `0x94` | GatePreset / GatePresetDirty | `kArpPtnPreset/PresetDirty` | |
| `0x96` | **GateSeqDivider** | none | never read by the getter; read inline only by the pattern copy and paste (2.2.66) |
| `0x6A` | **ArpTarget** | none (also `LFOTarget 0x69`, `FltTarget 0x6B`, `AmpEnvTarget 0x6C`) | read at `0xC00B8A70`, next to the ArpClkEnable case `0xC00B8A34`; `0x69` / `0x6B` are read in the FltWhlDir case; meaning open |
| v0 only | GateStereo_EOL, GateTrigMask/Shape/Duration, ...R | none | not in v7: **obsolete** |

## 2. Wave-2-only synth functions

"Wave-2-only" here means: registered in the live v7 schema and absent from the Stage 4's 72
`Edt_Syn_k*` names, checked by meaning and not only by string (the Stage 4's `kVibMode / kVibRate /
kVibAmt` are the Wave 2's `kVibrato*`, for instance). Side: an id the ARM reads with
`0xC008A874(glue, id)` and immediately posts with `0xC0139DF8(dsp, msg, &value)` is forwarded raw,
so its logic is in the DSP (`param_reads.py`, listing; the post found in a 40-instruction window
is reported, not data-flow proven).

| function | Wave 2 v7 ids | Stage 4 | where its logic is | tag |
|---|---|---|---|---|
| ADSR sustain, amp and filter env | `AmpEnvSus 0xB2`, `FltEnvSus 0xBE` | ADR only (`kAmpEnvAtk/Dcy/Rls`, `kFltEnvAtk/Dcy/Rls`, no Sus) | not read by an immediate getter: **open**. The Stage 4's envelope generator was found on no DSP and is probably ARM-side (nd-matrix-1 `synth-voice-control.md`) | listing (schema) |
| filter env invert | `FltEnvInv 0xC1` | absent | open, as above | listing (schema) |
| fast attack (skip attack) | `AmpEnvAtkFast 0xB0`, `SmpFastAtk 0xE8` | absent | `0xB0`: **DSP**, CC 81, message `0x17`, `DM(0xC1B31)`: the fast attack table and a gain boost (2.2.62); `0xE8`: open | run |
| mod envelope modes | `OscEnvMode 0xA3` | absent (the Stage 4 has `kOscEnvRls`, the Wave 2 has not) | open | listing (schema) |
| LFO / mod wheel direction | `WheelDirect 0x83`, `LFOWhlDir 0x9F`, `FltWhlDir 0xC2`, `OscWhlDir 0xAE` | absent | ARM: the `FltWhlDir` case `0xC00B88EC` reads ids `0x54`, `0x6B`, `0x69`, `0xC2`, `0xAE`, `0x9F` and sets three wheel flags; at 1 a direction makes the wheel move its knob's word (2.2.63); `0x83` writes nothing | listing, run |
| wavetable position | `OscPos 0xA9`, `OscMainCat 0xA6` | absent | **ARM**: no position exists. `OscPos` is the packed wave selection (category `<< 12` \| wave); a deferred job turns it into `kOscBank` / `kOscWave` (2.2.76). The WAVE TABLES category is bank 2: 55 tables in the ARM image, uploaded to the voice core on selection, played by `0x12406F` | listing, run |
| dual oscillator | `OscDualMode 0xAD` | absent | **DSP**: read at `0xC00B8858`, posted as messages 6, 7 (value through table `0xC018FD40`, banks 0..2 only); the record words (ratios, mix, gain) the ported routines already read (2.2.77) | run |
| sample filter | `SmpFltEnable/Type/Freq/KbdTrk/VelAmt 0xC3..0xC7` | absent | **DSP**: enable and type posted as message `0x51` (`0x10000` / `0x20000`, `0xC00B8578`) into `DM(0xC1B35)`; Freq, KbdTrk, VelAmt as words `DM(0xC1B37)`, `DM(0xC1B36)`, `DM(0xC1C27)`; cutoff computed at the key on, filter at the end of the sample voice routine `0x1243A9` (2.2.69); ported as `w2::SampleFilter` (2.2.70) | listing, run, port |
| sample vibrato and loop fluctuation | `0xC8..0xE7` (25 `SmpVib*` + 7 `SmpLoopFluct*`) | absent | **DSP**: each id is read once and followed by its own message post, messages `0x32..0x50` (`0xC00B90C0..0xC00B94F8`); pitch, amp and filter amounts at three key points C2 / C4 / C7, resonator notch and feedback; the block runs in banks 3 and 4 with `SmpVibState` set, the values' source is open: not `sty` 7, which the ARM parses into the sample record (2.2.71, 2.2.72) | listing, run |
| velocity morph | morph groups `Morph_Grp_kOne..kFive` (strings) | not compared | not examined | string |
| 4 parts | `SingleA..SingleD` (loaded at `0xC0104104..0xC0104188`), `Edt_Com_kMIDISlotA..D`, `Edt_Com_kSlotPanA..D` | 3 layers A..C | ARM-side slot objects (inferred from the names) | string |

Hidden traps met on the way, kept for whoever continues: `fnmatch.py`'s masked sliding match finds
identical routines (`0xC01E6368` clock: 0.88) but not recompiled ones (the compiler and player
score 0.08-0.12 although they are the same algorithm), and a "match" of 1.00 also happens on zero
fill (`0xC0400000` of the Stage 4). `xref.py`'s function start (nearest `push {.., lr}`) is wrong
when the compiler schedules loads before the push (`0xC00B61E8`, `0xC014BE68`, `0xC0165690`). The
newlib `rand()` (`0xC0165690`, LCG `0x5851F42D4C957F2D`) is called only by a boot-time sequence
builder (`0xC01178B4..0xC01183B0`), not by the arp: the RANDOM walk uses something else.

### 2.1 Wave 2 DSP images and a SHARC oracle

nd-matrix-1's `ns4_dsp_images.py` finds a chain of **3** images in the Wave 2 (170,784, 245,916
and 45,964 bytes; the Stage 4 has 5); the FX / PNO / ORG names it prints are its Stage 4
assumption. `ns4_dsp_ldr.py --sram` parses the first two (four core sections, 56..105 data blocks
each) and refuses the third, as it refuses the Stage 4's headerless SY1SY2 (run). Three of the four
cores (image-0 core 2, image-1 cores 1 and 2) share the entry value `0x12546F`, and the two core-2
sections write the same L2 image (SHA-256 `30e14955…`), so they are likely copies of one voice
program (inferred).

12-byte chunk overlap (stride 6, run): Wave 2 voice core vs Stage 4 PNO core 2 (the Stage 4's synth
voice core) **0.58 / 0.60**; vs Stage 4 PNO core 1 / FX cores 0.08-0.11. Wave 2 image-0 core 1 vs
Stage 4 FX / PNO core 1: 0.43-0.45.

nd-matrix-1's SHARC runner (`sharc-sys` / `sharc-org`) runs flat SRAM images of this format, so the
Wave 2 cores can be produced in its input format today (run). Running them as an oracle additionally
needs the Wave 2 message stream (the ids of 2. above, message numbers `0x05..0x51`) and the device
registers its boot expects: **not tried**.

### 2.2 The Wave 2 voice core runs in the SHARC oracle

nd-matrix-1's `sharc-org` (built with `--locked` into a scratch target dir; nd-matrix-1 left
clean) boots the Wave 2 voice program (image 1 core 1, entry `0x12546F`) once five device reads
and one flag input are scripted; each was found by `--rwatch` on the loop the boot spun in and the
`sharc-disasm` listing of that loop (run):

| boot waits at | on | scripted |
|---|---|---|
| `0x1253FA` | `DM(0x3108D008)` | 5, as on the Stage 4 |
| `0x1280A9` | `DM(0x3108C06C)` bit `0x400` | `0x400`, as the Stage 4 FX core 1 |
| `0x1280C4` | `DM(0x3108C00C)` bit 4, a handshake after it sets bit 4 of `0x3108C008` | 4 |
| `0x1254AB` | `DM(0x28B00800)` | 1 |
| `0x1254B5` | FLAGS bit `0x4` (FLAG1 input) | high |

It then idles in the mailbox poll loop `0x1254C7` on `DM(0xC0201)` (Stage 4: `0x125DDF` on
`DM(0xB00E2)`). Each trigger runs one pass of 4216 steps back to the loop with **0 skipped
operations** (Stage 4 ORG core 2: 4264); the idle pass calls `0x1249A2` and `0x125360` 8 times
each, i.e. 8 voice slots (run). `tools/wave2/w2_oracle.py` holds the recipe. Image 0 core 1 (a
different program) faults at `0x12C000` under the same recipe, and image 0 core 2 stops at
another wait (`0x1254A1`): the recipe is for the voice core only.

Not done yet, and needed before any goldens: the Wave 2's ARM-to-DSP message layout (message base,
the key word of a voice, the parameter messages `0x01..0x54` posted by `0xC0139DF8`) so that a
note can be played and a parameter swept in the oracle.

### 2.2.1 Toward a note in the oracle: what is known (2026-12-02, second pass)

- **Message map (run).** `0xC0139DF8` tail-calls the 89-case switch `0xC0009FD0(obj, msg,
  &value)`. Each case writes (port address, value) pairs to the DSP host ports
  `[[0xC03B867C] + 0x40 + 4k]`; a parameter goes to three cores at once (`0x2830xxxx` on one port,
  `0x28B0xxxx` on two). DM word = `(address & 0x7FFFFF) / 4`, e.g. message 1 and 2 write
  `0x283073A8` = `DM(0xC1CEA)`. `tools/wave2/w2_msgs.py` runs every case with a fake port object
  (`docs/research/data/wave2/dsp-msgs.json`, value `0x10000`): 84 of 89 cases return; 0x04, 0x1F,
  0x22, 0x24 and 0x31 call through state the fake object lacks. Cases 0x36..0x50 (sample vibrato)
  address a slot the fake object does not give: their addresses are those of slot 0.
- **Pass layout (listing).** At the start of a pass the voice program reads the cycle counter
  into `DM(0xC3006..0xC300C)`, clears the mailbox and picks the audio buffer pair by comparing
  `DM(0xC3A69)` (a DMA pointer) with `0x28300400`: `DM(0xC0204/0xC0205)` = `0xC0000/0xC0100` or
  `0xB7000/0xB7100`, 0x100 words each.
- **Channels are routine pointers (run + listing).** Each channel record holds the address of
  the DSP routine to run (`I8 = DM(0xC16E4); CALL (M8, I8)` at `0x126C3x`); after boot every
  pointer is `0x1249A2`, a stub that zeroes four words (`--dump 0xC16D4:0x20`). This is the Stage
  4's strip architecture.
- **The ARM keeps a module catalog (listing).** At boot `0xC01344C0..0xC0134F8C` allocates 0x2C-byte
  module objects `{index, ?, DSP routine}` (`0x1216B0`, `0x121105`, `0x1214CF`, `0x1215CC`,
  `0x122B5E`, `0x12176B`, ..., the stub `0x1249A2` for unused indexes); `tools/wave2/stage_ids.py`
  lists the 100-odd DSP routine addresses the ARM holds. Not validated: on the Stage 4 image it
  does not list the known stage id `0x061215FB` (3 words only), so the Stage 4 builds its ids some
  other way and the list may also miss Wave 2 ids.

So a voice is set up by the ARM writing module routine addresses and their parameter words into a
channel record. Playing a note in the oracle means reproducing that write sequence: emulate the
ARM voice set-up (the module catalog plus the program load that picks modules), capture its port
writes with the `w2_msgs.py` harness, replay them as `--msg` / `--pre` pokes, then capture
`0xC0000` / `0xB7000`. That is the next step, several sessions of work.

### 2.2.2 Booting the Wave 2 host firmware (third pass, partial)

To get the ARM's own voice set-up writes, `tools/wave2/w2_boot.py` boots the Wave 2 image from
its reset entry in unicorn, the method of nd-matrix-1's `arm_boot_full.py` for the Stage 4. Library
anchors found by masked match: `__rt_lib_init` `0xC017B394` (1.00 against the Stage 4's
`0xC026BA04`), `operator new` `0xC016CD6C` (0.88).

What the boot needed, in order (run):

| blocker | at | scripted | tag |
|---|---|---|---|
| PSC module state (`0x01C10834 & 0x3F == 3`) | `0xC004F638` | `--mem 0x01C10834=3` (also found by `--auto`) | run |
| SPI / GPIO wait with a timeout on the 24 kHz time base `0x8000C008` (no timer IRQ) | `0xC004A21C` | `--clock 0x8000C008` (+16 per read) | run |
| transfer done flag, cleared by an interrupt that never comes (method `0xC0048200`) | `0xC014DD54` | `--ret 0xC0048200=1` | run |
| I2C bus recovery (`0x01C22050` bits 0, 1) | `0xC0049D4C` | `--mem 0x01C22050=3` | run |
| logger `0xC01431F0` called before its object exists ("Not Calibrated", keyboard calibration) | `0xC0148500` | `--ret 0xC01431F0=0` | run |
| USB0 reset bit (`0x01E00004` bit 0) | `0xC0049310` | `--mem 0x01E00004=0` | run |
| `0x01C14184` bit `0x20000` | `0xC00493DC` | `--auto` | run |

`--auto N` reads a stuck peripheral poll (`ldr` from a peripheral window, then `tst` or `cmp` and
a branch back) and scripts the value that ends it; it rediscovered the PSC value by itself (the
known-good check).

**Correction (fourth pass).** The first reading of the stop was wrong: the 320 M-instruction loop
at `0xC000D064` is not storage but a **clock detect** on McASP1 (`0x01D0401C` bit 26 sampled 64
times, retried `0x2712` times, until the bit toggles), and the stop at `0xC0162088` is not an
error halt: it is the end of the boot `main`, which parks in `b .` once `[0xC043D470 + 0xF]` is 0
(listing `0xC016206C..0xC0162088`); from there the firmware runs on interrupts. With two more
scripted values the init completes in ~28 M instructions:

| blocker | at | scripted |
|---|---|---|
| McASP1 clock detect | `0xC000D0A4` | `--toggle 0x01D0401C=0x4000000` (bit flips on every read) |
| McASP1 FIFO count (`r1 > [0x01D05014]` loop) | `0xC000D19C` | `--mem 0x01D05014=0x7FFFFFFF` |
| `0x01D040C0` bit `0x20` | `0xC000D3FC` | `--auto` |

`--snapshot DIR` saves all memory at that point and `Emu.from_snapshot` reloads it
(`tools/wave2/snap_peek.py` reads words). In the snapshot the DSP host port object exists
(`[0xC03B867C]` = `0xC043D9B0`) but the synth layer objects do not (`0xC03C3AEC` / `0xC03C3964`,
the per-layer arp and clock tables, are all zero).

**Fifth pass: the `b .` is a failed start, not the idle loop.** Unlike the Stage 4 (whose boot
reaches a main event loop, `arm_steady.py`), the Wave 2 `main` takes the `b .` branch only when
the byte `[0xC043D470 + 0xF]` is 0; non-zero continues into the application start (it formats
"OS v%u.%02u", `0xC0162144`) (listing). Forcing the byte (`--set-at 0xC016206C:0xC043D47F=1`)
faults at `0xC0162104` on the null global `[0xC03FF718]`, which only the system-init routine
`0xC014CCF4` stores (`0xC014EBF8`) (run + listing). In the run, `0xC014CCF4` leaves early: at
`0xC014D8A4` it tests bit 0 of a configuration word (`[[sp + 0x34] + 4]`), takes one board path,
issues one command whose completion the stub of `0xC0048200` reports, and returns from
`0xC014DDDC` (run). So the flag is 0 because the system init did not run its full path, and the
path depends on board configuration words the bootloader or the hardware would supply.

Where this leaves the harness: every further step is a guess about board state (configuration
words, command answers), each to be checked against what it unblocks. That is several sessions
of bring-up, of the size nd-matrix-1 spent on the Stage 4 (`arm_boot.py`, `arm_boot_full.py`,
`arm_steady.py`, ~1,100 lines), before the synth layers exist, a program can be injected and a
voice's writes captured.

**Sixth pass: the interrupt pump, and the flag is board status, not SPI flash** (ticket 03 of
`.scratch/wave2-port/`, 2026-12-03).

- Interrupts (run + listing). The vectors at `0xFFFF0000` branch into the 732-byte
  `bank0_ARM0.bin`, which loads at `0xFFFF0020` (reset `0xFFFF0020`, IRQ `0xFFFF008C`, FIQ
  `0xFFFF0060`). The IRQ vector reads HIPVR2 (`0xFFFEF604`) and calls `ldr pc, [HIPVR2]` in SYS
  mode with IRQs on, so an ISR is a plain call. The AINTC state after the boot: VBR
  (`0xFFFEE050`) = `0xC03BEB74`, VSR = 0 (4-byte entries), channels mapped for system interrupts
  3, 14, 22, 58, 61 (CMR). ISRs: 3 `0x8000047C`, 14 `0x800006CC`, 22 `0x800007DC`, 58
  `0x8000069C`, 61 `0x800004D4`. Interrupt 22 is the 24 kHz timer, as on the Stage 4: it adds 1
  to the time base `0x8000C008` and drains the context 3 ring. Early in the boot its slot holds
  `0x80000458`, which only adds 1.
- `w2_boot.py --tick N` tracks the enables (EISR/EICR/ESR/ECR, GER, HIEISR) and calls the ISR of
  22 every N instructions when it is enabled and the CPSR I bit is clear. Its call returns to a
  sentinel inside the image, because once the firmware turns the MMU on, `0x7010_0000` is not in
  its page table. Known-bad control: with neither `--clock` nor `--tick`, the boot stalls at
  `0xC004A21C`. The timeout there is `0x5DC0` ticks (1 s), so `--clock` stays for timed waits.
- The `b .` flag (run + listing). `[0xC043D470 + 0xF]` is written once, at `0xC014CD94`, as
  bit 7 of the byte `[0x6000_0020]` AND bit 7 of `[0x6000_0010]`. Those are EMIFA CS2 board-logic
  registers, read after the writes `[0x6000_0025] = 1` and `[0x6000_0015] = 2`. No SPI flash is
  involved. With both bits set, the system init takes its full path (`bne 0xC014E2D4`). It stores
  the system object (`[0xC03FF718]` = `0xC044B0E8`, at `0xC014EBF8`), and `main` enters the
  application start.
- Further blockers, in order:

| blocker | at | scripted | tag |
|---|---|---|---|
| board status bits (see above) | `0xC014CD38` | `--mem 0x60000010=0x80 --mem 0x60000020=0x80` | run |
| McASP1 `+0xC0` bit `0x20`: rising, then falling edge | `0xC000D3F0` | `--toggle 0x01d040c0=0x20` | run |
| `0xFF - [0x01C320A5]` must exceed `0x21`; the byte is in PRU1 data RAM, written by a PRU program not emulated | `0xC0153724` (method `0xC0047BFC`) | `--mem 0x01c320a5=0x80` (a guess) | run |
| GPIO handshake: the ARM toggles output bit 7 (`0x01E26068` / `0x01E2606C`) and waits for input bit 8 of `0x01E26070` to follow | `0xC002F4D8`, `0xC004BA94` | `--toggle 0x01e26070=0x100` | run |
| sample flash: CFI query (`0xF0`, `0x98` at `0x55`, then `0x10..0x12` must read "QRY"). Every flash access is a message on that serial link (`0xC004BA60`: `0x0800_0000 | page`, then `0x0400_0000 | offset`), so the toggle acks the writes but every read returns garbage. The init logs "Sample Flash Error / Init fail [%d]" (`0xC03AB398`) through the stubbed logger and traps (`0xC015FD84`). | `0xC015FA44`, called from `main` at `0xC0162268` (its result is ignored) | none; `--ret 0xc015fa44=0` skips it | run |
| null object after the skip: `ldr r5, [fp]` with `fp = 0` | `0xC000C6E4` | none | run |

With all of the above, the boot reaches `0xC000C6E4`: the application start runs past the sample
flash, but the synth layer tables (`0xC03C3AEC`, `0xC03C3964`) and the per-slot table
`[0xC03B9148]` are still zero (run). `--ret 0xc0048200=1` (the transfer-done stub of the third
pass) is still in the recipe; whether the timer pump now completes those transfers by itself was
not checked. The recipe as one argument list:

```
--clock 0x8000c008 --tick 200000 --ret 0xc0048200=1 --ret 0xc01431f0=0 --mem 0x01c22050=3
--mem 0x01e00004=0 --toggle 0x01d0401c=0x4000000 --mem 0x01d05014=0x7fffffff --auto 40
--toggle 0x01d040c0=0x20 --mem 0x60000010=0x80 --mem 0x60000020=0x80 --mem 0x01c320a5=0x80
--toggle 0x01e26070=0x100 --ret 0xc015fa44=0
```

**Seventh pass: the boot reaches its idle loop; the synth tables are filled** (ticket 06 of
`.scratch/wave2-port/`, 2026-12-04).

- **The null object was the skipped flash init (run + listing).** `0xC000C52C` loads
  `fp = [0xC03BEB70 + 0x2B0]` = `[0xC03BEE20]`, and the only store there is the first thing the
  sample flash init `0xC015FA44` does (`str r0, [0xC03BEE20]`, its first argument, a fresh
  8-byte object from `main`). `--ret 0xc015fa44=0` skipped that store. So items 2 and 3 of the
  ticket are one blocker, and `--ret 0xc015fa44=0` leaves the recipe.
- **The "serial link" is a mailbox in another processor's memory (run + listing).**
  `0xC004BA60(chan, address, value)` writes `address` then `value` to `0x6200_0008` (EMIFA CS3)
  after the GPIO credit handshake; reads go through `0xC004BC10(obj, address, count, out)` and
  SPI0 (`0x01C41000`, `0xC004832C`). The flash open (`0xC002F448`) writes 1 to `0x93BDC` and polls
  `0x93BDD` for 1 up to `0x2711` times, then flags the flash object in error (`[obj + 0x18] = 1`).
  Flash cycles are writes to `0x0800_0000 | page` and `0x0400_0000 | word`; reads are SPI reads of
  `0x0400_0000 | word`. `0x93BDx` is in a SHARC's block 1 data memory, so the other side is most
  likely a DSP that owns the sample flash (inferred: no DSP image was searched for these
  addresses).
- **The flash driver (listing).** CFI query: "QRY" at `0x10..0x12`, command set at `0x13` must be
  1 (Intel) or 2 (AMD); geometry from `0x27` and `0x2C..0x30`. AMD path: autoselect manufacturer
  `0x01`, `0x89` or `0xC2`, device `0x7E` then one of eight (cycle 2, cycle 3) pairs in the table
  at `0xC03AB73C` (`0x13/01`, `0x12/01`, `0x12/00`, `0x21/01`, `0x22/01`, `0x23/01`, `0x28/01`,
  `0x48/01`). Word `x` of the window is flash address `(x & 0xF) | ((x >> 2) & ~0xF)` (`0x55` is
  sent as `0x145`). Each read carries the same byte on both lanes, checked at `0xC002F404`.
- **`tools/wave2/w2_flash.py`, installed by `w2_boot.py --sample-flash`,** answers that mailbox.
  It replaces the read routine `0xC004BC10` (driver code) and observes the write routine. Its
  scripted values, each with what it unblocked (run):

| value | unblocked | tag |
|---|---|---|
| `0x93BDC` (request) echoed into `0x93BDD` (grant) | the flash open, `0xC002F448` | run |
| a blank Spansion S29GL01GP behind the window: CFI table, autoselect `01 / 7E / 28 / 01`, array reads `0xFF` | the init `0xC015FA44`; then the flash file system scans every 128 KB sector, finds them blank, and the boot goes on | run; the part is a guess |
| `0x93BDB` (the other side's sequence count) starts at 1 and follows `0x93BDA` | the wait at `0xC01278D4` (the ARM waits until the count reaches its own) | run; a guess |

- **Result (run).** With the recipe below, the boot reaches a steady loop from ~300 M instructions
  on: `0xC013C230` scans a list of queues for pending work, about 355 blocks per 8 M
  instructions, the 24 kHz pump running. At 400 M the synth layer tables hold 4 entries each
  (`0xC03C3964` = 4, `0xC182CBD0`, ...; `0xC03C3AEC` = 4, `0xC182CD70`, ...), written at
  `0xC00A8B78..0xC00A8C30`, and `[0xC03B9148]` = `0xC14C9A20` (written at `0xC0163F9C`).
  Known-bad control: the same recipe without `--sample-flash` spins in the flash open until the
  120 M-instruction limit (`0xC002F590..0xC002F670`).
- **Flagged for ticket 04.** No board id or keyboard variant was touched. The flash part does
  decide what the firmware believes the sample memory is (one 128 MB part, 1024 sectors); the
  real instrument's part and count are unknown. No program or erase command reached the flash in
  400 M instructions, so the model has none; it prints any it is sent.
- **Tool fixes.** `--snapshot` now also saves when the run ends at `--insns` (the idle loop is
  not a stop). The stop heuristic (6 blocks or fewer per chunk) misreads the buffer clear at
  `0xC014C650` (a 16-nop delay per word, ~2.6 M instructions) as a poll: use `--chunk 8000000`.

```
--clock 0x8000c008 --tick 200000 --ret 0xc0048200=1 --ret 0xc01431f0=0 --mem 0x01c22050=3
--mem 0x01e00004=0 --toggle 0x01d0401c=0x4000000 --mem 0x01d05014=0x7fffffff --auto 40
--toggle 0x01d040c0=0x20 --mem 0x60000010=0x80 --mem 0x60000020=0x80 --mem 0x01c320a5=0x80
--toggle 0x01e26070=0x100 --sample-flash --insns 400000000 --chunk 8000000 --snapshot DIR
```

### 2.2.3 The oracle plays one Wave 2 note (ticket 05, 2026-12-04)

The writes the booted ARM sends to the DSPs, replayed into the voice core in `sharc-org`, give a
voice that sounds from the note on and stops at the note off (run).

- **The DSP host ports (run + listing).** The port object `[0xC03B867C]` (`0xC04704F8` after the
  boot) holds two port registers, `+0x40` = `0x62004018` and `+0x44` = `0x6200401C` (EMIFA CS3,
  like the sample flash mailbox). The ARM writes a DSP word as address, value, with a zero word
  between them when byte `+0x90` / `+0x91` of the object is set (listing `0xC0083038..0xC0083060`).
  Bit 23 of the address picks the core of the DSP on that port (`0x2830xxxx` / `0x28B0xxxx`, also
  `0x2820xxxx`, `0x2880xxxx`... for other DM ranges), and the DM word is `(address & 0x7FFFFF) / 4`.
  A message goes to `0x6200401C` core 1, `0x6200401C` core 2 and `0x62004018` core 2: the three
  copies of the voice program (2.1). The voice core of `w2_oracle.py` is port `0x6200401C`, core 1.
- **The boot writes (run).** 400 M instructions of the seventh-pass recipe with `--watch
  0x62004018` log 117,285 port writes, 39,017 (address, value) pairs (78 groups of another
  shape dropped, not read). Core 1 of `0x6200401C` gets 11,538 distinct words (first counted
  11,512: `w2_ports.py` took values `0x20xxxxxx` for addresses until 2.2.5; the note, pitch and
  sustain results below were rerun with the corrected words and did not change):
  `DM(0x96310..)` (~6,000 words from the loop at `0xC0132958`, a table), `DM(0xB0000..0xB4A00)`
  (three blocks of ~880 words) and `DM(0xC16B4..0xC2xxx)` (channel records and parameters).
  `tools/wave2/w2_ports.py` turns the log into a `sharc-org` message script.
- **Replayed (run).** With all the boot words poked before pass 0, the voice core installs one
  channel per pass (the channel routine set changes from `0x1207A3` / `0x120AB5` / `0x1249A2` /
  `0x125360` at pass 0 to `0x12142D` x16, `0x12474C` x32, `0x124D66` x16 from pass 32), and stays
  silent: the buffer at `0xC0000` is zero for 400 passes.
- **MIDI in (run).** The host reads MIDI on UART2 (`0x01D0D000`, interrupt 61, ISR `0x800004D4`
  in SRAM, which loops on LSR bit 0 and pushes RBR into a ring). The boot sets divisor `0x1C8`,
  8N1, RX interrupt only: 31,250 baud from a 228 MHz UART clock (inferred from the divisor).
  `tools/wave2/w2_midi.py` (`w2_boot.py --midi AT:BYTES`) answers RBR / IIR / LSR and calls the
  ISR when the bytes are due. Note on `90 3C 64` at 330 M instructions makes the ARM write one
  word: `DM(0xC222C)` = `0x0B007000` (`0xC0121CC4`). Control: the same run without `--midi`
  writes nothing to the ports after 320 M.
- **The key word (run).** `0x283088B0 + 4 * slot` = `DM(0xC222C + slot)` on core 1 for slots 0..15
  (`0x28B0..` for 16..31, port `0x62004018` above; listing `0xC0121C3C..0xC0121CD4`). Byte 2 is
  the note in semitones from MIDI 60, signed (60: `0x00`, 72: `0x0C`, 48: `0xF4`); bits 8..14
  depend on the velocity (100: `0x70`, 40: `0x1B`); byte 3 is `0x0B` on note on and `0x08` on note
  off (`80 3C 00`: `0x08007000`). A second note took the next slot (`DM(0xC222D)`). The CCs
  `B0 4A 0A` and `B0 49 64` produced no port write at all (receive or mapping of CCs not read).
- **The note (run).** The boot words, then the key word before pass 4: the voice writes 4 stereo
  frames per pass (L = R) at words 80..87 of `0xC0000` (the oracle's fixed DMA pointer keeps one
  slot); they are non-zero from pass 33 (first value `5.9e-14`). Joined, they are a falling saw with
  a one-sample transition at each reset, peak 0.25, reached by an attack of ~250 passes. A note
  off key word before pass 300 takes it below 0.006 within 20 passes and to 0 by pass 400.
- **Pitch tracks the key (run).** Period of the joined saw over passes 300..1000: note 60 331.0
  samples, note 72 165.9, note 48 662.5 (ratios 2.00 per octave). The absolute pitch is not
  checked: at 48 kHz, 331 samples is 145 Hz, not the 261.6 Hz of a C4, and neither the sample
  rate of the joined frames nor the default program's tuning is read.
  Settled in 2.2.79: the frames run at 2F = 86804.69 Hz, note 60 is 261.76 Hz.
- **Velocity: no change.** The velocity bits swept by hand in the key word (`0x10..0x7F`) leave the
  peak at 0.2509 (exploration: these key words were not produced by the ARM).
- **Coverage (run).** Before the note: `0x1207A3`, `0x120AB5`, `0x1249A2`, `0x125360` (install
  passes), then `0x12142D` (which calls `0x12474C` twice) and `0x124D66` per channel; with the
  note, `0x120300` runs once per pass from pass 4 to 32 and `0x120A4C` once at pass 32. Steady
  state, note or not: `0x12142D` x16, `0x12474C` x32, `0x124D66` x16. The note is played by
  routines that already run on silence.

Replay recipe (`$B` = the seventh-pass recipe of 2.2.2, `$O` = `sharc-org`, `$V` = the voice core
SRAM `core1_sram.bin`):

```bash
$UV tools/wave2/w2_boot.py W2_CODE --sram W2_SRAM $B --watch 0x62004018 --midi 330000000:903c64 > on.log
py -3.13 -I tools/wave2/w2_ports.py on.log boot.txt            # all boot words, pass 0
py -3.13 -I tools/wave2/w2_ports.py on.log key.txt --from 1    # the key word
sed 's/^0 /4 /' key.txt | cat boot.txt - > note.txt
py -3.13 -I tools/wave2/w2_oracle.py $O $V --passes 400 --msg-base 0 --msg-script note.txt \
    --buf 0xC0000:0x100:f32 --csv note.csv
```

The CC route was first judged closed on two CCs (`B0 4A`, `B0 49`); 2.2.4 sweeps all of them.

### 2.2.4 A panel parameter through the ARM: amp envelope sustain (ticket 07, 2026-12-04)

- **CC sweep (run).** After the note on, CC 0..119 at value 17, one every 2 M instructions
  (`--midi`), with the DSP words each produces (core 1 of `0x6200401C`, matched to the message
  map of 2.2.1): 90 of the 120 make the ARM write to some port, 45 of them to this core; 73, 74
  and 75 write nothing (hence the first, wrong conclusion of 2.2.3). Single-word
  CCs: 42 / 43 / 60 / 48 (msgs `0x0C`, `0x0D`, `0x27`, `0x31`), 52 / 53 / 54 / 55 (`0x18`,
  `0x19`, `0x1A`, `0x1B`), 82 / 83 / 84 / 85 (`0x12`, `0x13`, `0x14`, `0x15`): three groups of
  four, read as the three envelopes' attack, decay, sustain, release (inferred from the grouping:
  the third member of each group takes the same value form, below). CC 39, 40, 44, 46, 47 rewrite a
  channel's routine pointer (`DM(0xC1B0A)` = `0x8512142D`, `0x8612142D`...) with 132 words; CC
  16..19 write thousands of words to the other cores (not read).
- **The sustain word (run).** CC 84 writes `DM(0xC1CF6)` (msg `0x14`) = `v / 127 - 0.5` as a float (`v / 127` rounded to float32, then `- 0.5` in float32; in double, 64 would give `0x3B810204`):
  value 0 `0xBF000000`, 32 `0xBE7DFBF8`, 64 `0x3B810200`, 96 `0x3E83060C`, 127 `0x3F000000`. The
  boot leaves it at `0x3F000000`, i.e. 127, the v7 default of `kAmpEnvSus` (ticket 01). CC 54 and
  60 give the same values to `DM(0xC1CF7)` (msg `0x1A`) and `DM(0xC1CF1)` (msg `0x27`).
- **Swept in the oracle (run).** Boot words, the decay word CC 83 = 17 writes (`DM(0xC1B23)` =
  `0xD1000000`; the boot's 0 decays too slowly to see in 1,500 passes), the ARM's sustain word for
  each value, then the key word: steady peak (passes 1,100..1,500) of the voice

  | CC 84 | 0 | 32 | 64 | 96 | 127 |
  |---|---|---|---|---|---|
  | peak | 0.000 | 0.064 | 0.127 | 0.190 | 0.252 |

  linear in the CC value (0.252 x v / 127). After the attack (~0.23 at passes 200..300) the level
  falls to these values. The CC-17 word (`0xBEBB76EE`) on `DM(0xC1CF7)` changes nothing over
  1,200 passes; on `DM(0xC1CF1)` the peak drifts up by ~0.01: so msg `0x14` is the amp envelope's sustain (inferred from the
  default 127, the level it sets and the two controls).
- **What this gives the golden plans.** A parameter reaches the DSP from MIDI CCs in the
  emulation, as ARM-written words; any envelope or filter parameter with a CC can be swept the
  same way. Parameters with no CC (wavetable position, the sample filter and sample vibrato
  `0xC3..0xE7` ids, if they have none) still need another door (the edit framework or a direct
  call of the message switch `0xC0009FD0`).

### 2.2.5 The envelopes in the voice core (ticket 08, 2026-12-04)

- **Time words (run).** CC 82 / 83 / 85, 52 / 53 / 55 and 42 / 43 / 48 at 0, 16, ..., 112, 127
  write `(v - 64) << 24` (0 `0xC0000000`, 64 `0x0`, 96 `0x20000000`, 127 `0x3F000000`) to
  `DM(0xC1B22..0xC1B2A)` in that order; the sustains (CC 84 / 54 / 60) write `v / 127 - 0.5`
  (2.2.4). The boot leaves the amp group at attack 0, decay 64, release 0 (`0xC0000000`, `0x0`,
  `0xC0000000`), the second group the same, the third at 0, 59, 0. An earlier `w2_ports.py` dropped the value
  `0x20000000` as an address; fixed (values are told from addresses by the top byte `0x28` only).
- **The amp envelope level (run).** With the amp attack at 127, the words that differ from the
  default run at pass 200 are `DM(0xC1790)` / `DM(0xC1794)` (level, 0.978 against 0.00017),
  `DM(0xC1792)` (`0xC1478` against `0xC1474`) and `DM(0xC223E)` (`0x7D` against 0). The level is
  stored at `0x126764` / `0x126767` once per pass (slot 0), in the pass body, not in a channel
  routine; `0xC1792` points into per-slot records at `0xC1474 + 0x24 k` and moves when a stage
  ends: a record chain, as the Stage 4's ORG core 2 envelope (2.3). `0xC147A + 0x24 k` holds the
  smoothed sustain of slot k (0.997 at 127, 0.504 at 64), i.e. the decay record's threshold,
  which the Stage 4 fixes at 0.5 and the Wave 2 takes from the sustain.
- **It responds to its four controls (run, level at slot 0, note on pass 4, off pass 1000):**
  default: 1.0 at pass 43, 0.9967 before the off, under 0.01 65 passes after it. Attack 32 / 64
  / 96: 0.82 / 0.044 / 0.005 at pass 1000 (still rising). Decay 32 / 64 with sustain 64: 0.504 /
  0.873 before the off. Release 32 / 64: still above 0.01 400 passes after the off.
- **Second envelope (run).** `DM(0xC179E)` (stored at `0x12678B`) follows the CC 52..55 group
  (attack 127: 0.001 at pass 1000; sustain 0 with decay 0: 0.0033 before the off) and none of
  the amp group; it hardly changes the saw's level. Filter or mod envelope: not told apart. The
  third group's (CC 42 / 43 / 60 / 48) level word is not found.
- **Rate.** One level per pass, and a pass writes 4 frames (2.2.3): the envelope runs at a
  quarter of the frame rate (F / 2 passes a second, 2.2.79).

### 2.2.6 Amp envelope goldens (ticket 09, 2026-12-04)

`tools/wave2/w2_env.py` replays, per case, the boot words (now committed as
`docs/research/data/wave2/boot-core1-words.txt`, 11,538 lines), one amp control's ARM word, and
the key on / off words, and writes `docs/research/data/wave2/env-amp.json` (42 cases, 1.4 MB):
the raw level word `DM(0xC1790)` and applied gain `DM(0xC1794)` of each pass 2496..4499, the stage pointer `DM(0xC1792)` at
each change, and a SHA-256 of the frames. `--check GOLDEN` reruns and compares; seen failing on
a copy with one level word changed by one bit (`level first differs at pass 2596`, exit 1), and
passing on the file itself.

- **The note waits for the boot transient (run).** Words poked at pass 0 reach the core's
  smoothed copies slowly: the boot's sustain `DM(0xC147A)` goes from 0.5 at pass 0 to its last
  value `0x3F7FFFA4` at pass 2376. The key on is sent at pass 2500, the key off at 3700.
- **Stages (run).** The stage pointer goes `0xC1480` (idle) to `0xC1474` at the key on, to
  `0xC1478` when the level reaches its top, to `0xC147C` at the key off: attack, decay,
  release records of slot 0.
- **What the curves show (run).** Attack 0 / 16 / 32 reach 0.99 in 15 / 162 / 1,171 passes;
  attack 48 and up does not reach its top before the key off (0.205 at 48, 0.0012 at 127).
  Release 0 falls to `2.65e-25` by pass 4499, release 64 is at 0.89 and 127 at 0.996.
- **Decay 0 overshoots: a built-in hold, firmware design (run + listing, ticket 10).** With the
  decay word at `0xC0000000` (CC 83 = 0) the level climbs to 4.0 at pass 2544 before the decay
  record takes over (decay 16 and up stop at 1.0 by pass 2511). The attack's ceiling is
  `DM(0xC178E)`, set at the key on by `0x120300` (store `0x1205D2`): it adds the attack and
  decay words (one SIMD load at `0x1205B8` reads `DM(0xC1B22)` into R3 and `DM(0xC1B23)` into
  S3, both seen by `--rwatch`), a modulation term `R10 * DM(I5 - 8)` (not read; at velocity
  100 it does not change the index here), and `0x78000000`; clips to `+-0x08000000`; takes bits
  24..31 signed as an index -8..8 into a table of the DSP image at `0xC0B78`: 4.0, 3.8, ...,
  1.2 for -8..6 (step 0.2), 1.0 for 7 and 8. With the CC values that is
  `index = clip(attack + decay - 8, -8, 8)`: the target is above 1 only when attack + decay
  < 15. The level stays the envelope's state, but the gain the voice applies, `DM(0xC1794)`, is
  the level clipped to 1 (`F8 = CLIP F12 BY F9`, `0x12675E`, F9 = 1; times the fast attack's boost, 1 without it: 2.2.62): decay 0 gives full gain
  from pass 2512 to 2563, then the decay from 4 back down to the sustain (1.0 here), a hold of
  ~50 passes that a short attack and decay would otherwise not have. The table, the clip and
  the integer adds are in the image, so this is the firmware's behaviour, not an oracle fault;
  the remaining assumption is that the oracle's SIMD load fills S3 as the hardware does. The
  goldens now also hold `DM(0xC1794)` per pass.

### 2.2.7 The amp envelope in C++ (ticket 11, 2026-12-04)

`source/synth/w2_amp_env.h` (`nordvst::synth::w2::AmpEnv`; since ticket 13 `w2_env.h`, `AdsrEnv`, test `w2_env`) matches the goldens word for word:
level and gain of every pass 2496..4499 in all 42 cases (`tests/w2_amp_env_test.cpp`, ctest
`w2_amp_env`; run).

- **The step (listing `0x126741..0x126767`, run).** `y' = round32(round32(y a) + b)` in the
  SHARC's 40-bit register (31 fraction bits, nearest even), then: under the record's threshold,
  the threshold (0 if the threshold is negative); over the ceiling, the ceiling and the record's
  next stage; stored truncated to float32. It is the Stage 4's `adrStep` arithmetic
  (`adr_detail::round32`, `storeF32`). Plain float32 arithmetic is 1 ulp off in places; rounding
  the store instead of truncating is too.
- **The records (listing `0x126608..0x126689`, `0x120300`).** Attack `{1, attack[i], 0}` linking
  to decay; decay `{decay[i], 0, sustain}`; release `{decay[i], 0, 0}`; idle `{0.98, -0.0005}`.
  `i` = the ARM's word clipped to `+-0x40000000`, bits 24..31: the CC value - 64, plus a
  modulation term that is 0 here. Decay and release share the table at `0xC09ED`, equal to the
  Stage 4's `adr_tables::kDecayBits` at 129 of 129 words; the attack table `0xC08EB` differs from
  the Stage 4's `kAttackB` (6 significant digits) at 65 of 128 words, so the header carries the
  image's words, and the fast attack table `0xC096C` beside it.
- **Key timing (run).** A key on takes effect after the step of the pass it lands in; a key
  off before it.
- **Sustain threshold: an input.** The core smooths the sustain word into `DM(0xC147A)` per pass
  (`0x1262C8..0x1262FB`, not ported). Settled values: sustain 0 `0x36B70000`, 32 `0x3E810260`,
  64 `0x3F010202`, 96 `0x3F4182A6`, 127 `0x3F7FFFA4`. The test feeds these.
- **The capture was wrong at sustain 64.** `w2_env.py` computed `v / 127 - 0.5` in double, which
  gives `0x3B810204` where the ARM writes `0x3B810200`; the port's model matched every case but
  those four. Fixed (`sustain_word` now asserts the five ARM words of 2.2.4) and the four cases
  recaptured; the other 38 came out identical.
- **Seen failing.** One bit of `kAttackBits[0]` changed: 30 cases fail from pass 2501. Built in:
  the default case with the key on taken before its step must fail (it does, at pass 2500).
- **Not covered.** Fast attack (no golden), the modulation terms (other notes, velocities,
  slots), the sustain smoothing, the pass rate.

### 2.2.8 The sustain smoothing (ticket 12, 2026-12-04)

The decay threshold of 2.2.7 is now computed, not fed: 45 of 45 cases word for word.

- **Smoothing (listing `0x125623..0x12566C`, run).** One loop per pass over the words the ARM
  writes at `DM(0xC1CF0..)` into smoothed copies at `DM(0xC1B12..)`:
  `y = round32(round32(y * 0.995) + round32(x * 0.005))` (`0x3F7EB852`, `0x3BA3D70A`), stored
  truncated. The sustain is element 6: `DM(0xC1CF6)` into `DM(0xC1B18)` (`--watch 0xc1b18:1`:
  one store per pass, at `0x125662`). `y` starts at 0.
- **Threshold (listing `0x1262B1..0x1262FB`).** `DM(0xC147A)` = `clip(DM(0xC1B18) +
  DM(0xC2A2A), -0.5, 0.5) + 0.5`, stored only when `DM(0xC1998) > 0`. In every capture the
  modulation word `DM(0xC2A2A)` was 0 and the flag 1.
- **Model (run).** In Python, the 40-bit model matches `DM(0xC1B18)` and `DM(0xC147A)` at every
  pass 0..2599 for the five sustain words; plain float32 misses within 6 passes. 0.995^2376 =
  7e-6 explains why the boot transient lasts until pass 2376 (2.2.6).
- **Order in a pass (run).** Smoothing, threshold, envelope step. The three goldens added for
  this (`sustain=127>0`, `0>127`, `127>64`: second sustain word before pass 3000, key held) fail
  from pass 3000 when the port takes the threshold before the smoothing; the 42 earlier cases
  cannot see the order (their sustain has settled before the key on).
- **Seen failing.** One ulp on 0.005: 30 cases. No smoothing (the word's threshold at once): 31.
- **Open.** Who writes `DM(0xC2A2A)` and `DM(0xC1998)`; which parameters the other elements of
  the loop smooth.

### 2.2.9 The second and third envelopes (ticket 13, 2026-12-04)

Located by poking one control word each and diffing the core's words (run); stepped right
after the amp in the same pass body (listing). `source/synth/w2_env.h` matches all their goldens
(`env-2.json` 45 cases, `env-3.json` 37 cases; ctest `w2_env`, 127 cases with the amp's).

- **Second envelope (CC 52 / 53 / 54 / 55).** Level `DM(0xC179E)`, stage `DM(0xC17A0)`, records
  attack `0xC1488`, decay `0xC148C`, release `0xC1490`; words `DM(0xC1B25..0xC1B27)`, sustain
  `DM(0xC1CF7)` smoothed into `DM(0xC1B19)` (element 7 of the loop of 2.2.8) and its threshold
  into `DM(0xC148E)`. Its step (`0x12676B..0x12678E`) is the amp's with the attack stopped at
  `F0` = 1: no ceiling table, so decay 0 gives no hold. Two more differences change no level: the
  threshold is applied by `MAX`, and before its first note it sits on its release record. It
  also writes `DM(0xC17A2)` = an amount times its level plus an offset (not read further).
- **Third envelope (CC 42 / 43 / 48), default mode.** Level `DM(0xC17AE)`, stage `DM(0xC17B0)`,
  records attack `0xC1494` = {1, attack[i]} and decay `0xC1496` = {decay[i], 0}, two words each;
  step `0x126791..0x1267AC`: `y a + b`, no threshold, over 1 it takes 1 and the next record,
  `DM(0xC17A8)`. At the key on (`0x120458`) that next record is copied from `DM(0xC17A6)`, or
  from `DM(0xC17A4)` when `DM(0xC1B34) > 0` (hold mode, CC 46 >= 64: 2.2.10). Run: attack to
  1, then decay to 0 whether the key is held or not; a key off moves an unfinished attack to the
  decay; release (CC 48) and the CC 60 word `DM(0xC1CF1)` change nothing. Boot decay word
  `0xFB000000` (CC 59).
- **Key-on starting levels (listing `0x1205ED..0x12067F`, run).** Per envelope,
  `F = float(attack word) + mod + 0.5` (CC / 128 with mod 0); the key on stores a starting level:
  amp 0.9 if `DM(0xC20BA) > 0` and `F <= 0`, else 0; second 1 if `DM(0xC20BB) > 0` and `F <= 0`,
  else 0; third 1 if `F <= 0`, else 0. So the third envelope with attack 0 starts at 1. (Ticket
  13 read the flags as `DM(0xC1B1A)` / `DM(0xC1B1B)`, with `I4` = `0xC1B2A`; a trace at
  `0x120657` shows `I4` = `0xC20CA` there: 2.2.10.)
- **Rate tables.** The key on (`0x120706..0x12079A`) reads all three envelopes' table values in
  one pass: attack from `0xC092B` (or `0xC09AC` when `DM(0xC1B31) > 0`), decay and release from
  `0xC0A2D`, and writes them into the records (amp `0xC1475` / `0xC1478` / `0xC147C`, second
  `0xC1489` / `0xC148C` / `0xC1490`, third `0xC1495` / `0xC1496`).
- **Retrigger in the release: a voice steal (run, not ported).** A second key on at pass 3720,
  amp releasing: the amp goes to the damp record `0xC1484` = {0.98, -0.0005, -1e-5}, the other
  two keep their course, and at pass 3837 all three restart from their attack. Voice
  allocation, not the envelope step.

### 2.2.10 The envelope words without a known CC (ticket 14, 2026-12-04)

Found by sending all 120 CCs at 0, 64 and 127 after a note on (`w2_boot.py --midi`, 121 events
per run) and reading the voice-core words each one makes the ARM write; then targeted sequences
for the candidates (run).

- **Third envelope hold mode: CC 46.** CC 46 < 64 writes `DM(0xC1B34)` = 0, >= 64 writes 1
  (written on a crossing only; 0..63 and 64..127 tested in steps of 8). It comes in a 132-word
  block that also rewrites the routine pointer `DM(0xC1B0A)`, as CC 39 / 40 / 44 / 47 do; poking
  `DM(0xC1B34)` = 1 alone gives the same third envelope as the whole block (run, attack 0 and 64).
  Mode 1: the attack holds at 1 while the key is held, the decay starts at the key off. Goldens:
  19 `mode=1` cases in `env-3.json`; ported (`AdSettings::hold`), 56 of 56.
- **The key-on start-level flags have no CC.** They are `DM(0xC20BA)` / `DM(0xC20BB)` (2.2.9,
  corrected), written 0 by the boot only: no message of `dsp-msgs.json` writes them, the voice core
  does not store there (`--watch`), and no CC touches them. Neither start level (amp 0.9, second
  envelope 1) is reachable from MIDI; not ported.
- **What the candidate words are instead.** `DM(0xC1CF8)`: CC 45, bipolar, -1 at 0, 0 at 64, 1 at
  127 (17 values read), in a 6-word message `0x0E` with `DM(0xC1CF4)`, `DM(0xC1CEE)`, `DM(0xC1B1E)`,
  `DM(0xC1B20)`, `DM(0xC1C0A)`. `DM(0xC1CF9)`: CC 62, `v / 127` (0x3F010204 at 64, 1 at 127),
  negated when CC 57 >= 64 has set the sign word `DM(0xC1C0B)` = `0x80000000`; with
  `DM(0xC1CFB)` / `DM(0xC1C0D)` from CC 56, this reads as the second envelope's amount, invert and
  a switch (inferred, not run against the sound).
- **The part a sweep edits can move.** In the runs at 64 and 127 the CC words landed on another
  part's block (`0xC1B..` + `0x3C` per part, `0xC1CF..` + `0x12`, `0xC20..` + `0x20`): one of the
  CCs at those values changes the edited part. The targeted sequences, with no such CC, stayed on
  part 0.

### 2.2.11 The envelope amounts: CC 62 and CC 45 (ticket 15, 2026-12-04)

The second and third envelopes go on through an amount stage; its output is what they send on
(run; what it modulates is not read here). Second envelope: out `DM(0xC17A2)`, gain `DM(0xC179A)`,
offset `DM(0xC179C)`. Third: `DM(0xC17B2)`, `DM(0xC17AA)`, `DM(0xC17AC)`.

- **Amount.** The ARM's word is smoothed as the sustains are (2.2.8): `DM(0xC1CF9)` (CC 62) is
  element 9, `DM(0xC1B1B)`; `DM(0xC1CF8)` (CC 45) element 8, `DM(0xC1B1A)`. Both smoothed copies
  are 1 in the image and both words 0 at boot. Gain = the smoothed amount clipped to +-1.
- **Offset** = gain * (gain < 0 ? negative depth : positive depth). Second envelope: 0 and -1,
  `DM(0xC1B1F)` / `DM(0xC1B21)`, image constants no message writes, so an inverted amount gives
  `|gain| (1 - level)`. Third: `DM(0xC1B1E)` / `DM(0xC1B20)`, 0 / 0 at boot, 0 / -1 after CC 44 = 64,
  -1 / -1 after CC 46 >= 64 (run; the two CCs' full maps are not read). A -0 gain takes the
  positive depth.
- **Output** = gain * the step's 40-bit level register (before its store) + offset, rounded to the
  register at each operation, then stored. Zeros keep their sign: a -1 gain on level 0 stores -0.
- **Gate.** The second envelope's gain and offset are 0 until the pass after its first key on
  (-0 when inverted); the third's update from pass 2.
- **ARM words.** CC 62: `f32(v / 127)` (120 of 128 bit-exact as a formula), negated whole when
  CC 57 >= 64 (`DM(0xC1C0B)` = `0x80000000`, 128 of 128). CC 45: `k / 60`, `k = round((v - 64) *
  60 / 63.5)`, whose float bits match no simple expression (35 of 128). Both tables are copied
  from one ARM sweep each (`kAmount2Bits`, `kAmount3Bits` in `source/synth/w2_env.h`).

Goldens: `w2_env.py` adds 12 amount cases to `env-2.json` (CC 62 at 0 / 32 / 64 / 96 / 127, the
same inverted, two changes at pass 3000) and 15 to `env-3.json` (CC 45 the same, the two depth
pairs at four amounts), and records the output word of every case; the earlier 45 and 56 cases
are recaptured identical. Ported as `w2::EnvAmount`; ctest `w2_env` 173 of 173. Seen failing:
an unsigned store (7 cases), the stored level instead of the register (125), -0 taking the
negative depth (4), no smoothing (124); the gate open at boot fails its negative control.

### 2.2.12 Where the envelope outputs go (ticket 16, 2026-12-04)

Each output is loaded twice per pass, by two SIMD blocks that run before the envelope steps, so
they read the previous pass's output (`--rwatch`, then `--trace`). In both, PEx carries the
third envelope and PEy the second (`R9 <-> S8` after the two loads), each times a depth word that
is the smoothed copy of an ARM word.

- **Pitch block (`0x1257A6..0x1257FC`, per channel).** A fixed-point sum (base words, key, other
  modulations), plus `2 * depth * FIX(out, 30)`, clipped, split by `FEXT` / `FDEP` into an index
  and a fraction, and read through an interpolated table (`DM(0xC19EA)`). PEx: depth
  `DM(0xC1B10)` (smoothed `DM(0xC1CEE)`, fixed-point loop at `0x12570C`), result
  `DM(0xC23A5)`, read by the oscillator routine `0x12142D`. PEy: depth `DM(0xC1B11)` (smoothed
  `DM(0xC1CEF)` = `0x7F000000`, no CC writes it), base `DM(0xC1B0D)` (smoothed `DM(0xC1CEB)` =
  `0x52000000`), result `DM(0xC2C26)` / `DM(0xC2C28)`, read by the channel routine `0x124D66`.
- **Control block (`0x125E28..0x125E5E`).** A float sum `clip(base + depth * out, +-0.5) + 0.5`.
  Depths `DM(0xC1B16)` / `DM(0xC1B17)` (smoothed `DM(0xC1CF4)` / `DM(0xC1CF5)`, element 4 and 5
  of the loop of 2.2.8); PEx result stored at `DM(-7, I6)` = `DM(0xC23BB)` of the voice record.
- **Third envelope: CC 44 selects the target** (run, a clean sequence per value). 0 / 16 / 32:
  none (all depths 0). 48 / 63 / 64 / 80: the control block (`DM(0xC1CF4)` = 1, offset depths
  0 / -1, so the stage reads as unipolar). 96 / 112 / 127: pitch (`DM(0xC1CEE)` = `0x30000000`).
  The split points between 32 and 48 and between 80 and 96 are not read.
- **Pitch, run.** Hold mode, amount 1, pitch depth `0x30000000`: `DM(0xC23A5)` goes from
  `0x3BC5A073` to `0x3DC5A065` and the output period from 331.6 to 20.73 samples (x16.0, four
  octaves): `0x01000000` is a semitone on this scale (inferred from the one point).
- **Control target, run.** Amount 1, CC 44 = 64 words: `DM(0xC23BB)` goes from 0 to 1, and the
  output is bit-identical to the default's: the default oscillator routine `0x12142D` does not
  read that word (no load in `--rwatch`). 26 loads of `DM(-7, I2)` sit at `0x120C26..0x124201`,
  in other routines; read as the shape control of the other oscillator types (inferred: the CC that
  selects one is not found; CC 39 / 40 / 44 / 46 / 47 all rewrite the routine pointer to
  `0x12142D` here).
- **Second envelope: filter cutoff** (run). Fixed depth 0.99. With the default base
  (`0x52000000`) the sum sits on its clip, so the envelope changes nothing audible. Base
  `0x20000000`: `DM(0xC2C28)` falls from 1.99 to 0.064 and the output's first-difference RMS from
  0.0144 to 0.0036 (darker: a low-pass); with the second envelope's amount at 1 or 0.5 and
  sustain 127, the sum clips again and the output is the default's. So the second envelope is the
  filter envelope, the base word the cutoff (no CC found for it in the sweeps).

Not read: what `0x124D66` computes from the cutoff (a table at `0xC0CCB`, then a polynomial), the
control block's other two stores (`DM(9, I6)`, `DM(11, I6)`) and `DM(0xC2C2A)`, the PEy half of
the control block (depth `DM(0xC1CF5)` = 0 everywhere seen), and why the CC 46 sweep of 2.2.10
saw offset depths -1 / -1 where this ticket's clean CC 46 sequence leaves them 0 (they likely
follow target and mode together).

### 2.2.13 The oscillator pitch, ported (ticket 17, 2026-12-04)

The PEx half of the pitch block of 2.2.12 for channel 0, with the fixed-point smoothing before it,
in C++ (`w2::Pitch`, `source/synth/w2_pitch.h`), word for word against `pitch.json`
(`tools/wave2/w2_pitch.py`, 34 cases: notes 36..84, the third envelope routed to pitch at five
amounts, held or not, nine attack x decay pairs, the clip at both ends, the two tune words the ARM
was seen writing, and three changes with the key held).

- **Smoothing (`0x12570C`).** `DM(0xC1CEA + k)` into `DM(0xC1B0C + k)`, k = 0..5 per part (SIMD
  pairs): `y = SSF(y, 0x7F600000) + SSF(x, 0x00A00000)`, SSF the product's high word truncated
  (a rounded SSF fails 27 cases). Used: k = 0 the tune, k = 4 the pitch depth.
- **Sum.** `tune + key + 2 * SSF(depth, FIX(out3, 30))`, out3 the third envelope's output of the
  previous pass (the same pass's fails from 2501), FIX rounding to nearest (truncating fails 12).
  Key term `DM(0xC2A22)` = `(note - 60) << 24 + 0x00024DFE`, set at the key on, after the step of
  its pass; the offset is the default program's, not identified (without it all 34 fail). Clip
  +-`0x58000000`, 88 semitones.
- **Increment `DM(0xC23A5)`.** Table `DM(0xC07B9 + i)`, `i = sum >> 23`, interpolated by the low 23
  bits in the 40-bit register, then stored (a double interpolation fails 33). The table is the
  image's, 354 words, embedded; no formula found (5 of 354 equal `f32(t0 * 2^(i / 24))`).

ctest `w2_pitch`: 34 of 34, table 354 of 354, both negative controls failing (same-pass envelope
output from 2501, note 72's key before its step from 2500). Not ported: the three terms that are 0
in every capture (`DM(0xC1B0E)` + `DM(0xC2A24)` times `DM(0xC2284)`, `DM(0xC226E)` times
`DM(0xC17BA)`, read as other modulations), the PEy cutoff half, the other channels, the CC 36 /
37 maps to the tune word, and what the oscillator routine `0x12142D` does with the increment.

### 2.2.14 The oscillator, ported (ticket 18, 2026-12-04)

The channel routine `0x12142D..0x1214CE` for channel 0 (`I2 = 0xC23C2`), in C++
(`w2::Oscillator`, `source/synth/w2_osc.h`), word for word against `osc.json`
(`tools/wave2/w2_osc.py`, the 34 cases of `pitch.json`): the eight samples and the four phase
words of every pass from 2496 to 4499.

- **Where to read.** The routine writes four samples per lane to `DM(0xC23B3 + 2k + lane)`, but
  later routines of the pass (the filter `0x124D66`) rewrite them in place, so `--buf` reads the
  filter's words. The goldens come from the trace at `0x1214CE`, the routine's last instruction
  (R0..R3 for lane 0, S0..S3 for lane 1). Phases are `DM(0xC23AB..0xC23AE)`.
- **When.** The routine does not run on the key on's pass (2500): the phases hold, nothing is
  reset. It starts at pass 17 of the boot words' replay (2480 runs by pass 2496, solved from the
  phase word). It reads the pitch increment of the same pass (the previous pass's fails from
  2502).
- **Increment.** Per oscillator o and lane l: `FIX(increment * DM(0xC1D8A + 2o + l), 31)`, the
  ratios 1 in the default program.
- **Core `0x12474C`.** Phases `p + inc`, `p + 2 inc`, `p + 3 inc`, `p + 4 inc` (32-bit wrap; the last is
  the new phase). Per phase: `u = FLOAT(p xor 0x80000000) / 2^31`, a saw;
  `x = min(1, |FLOAT(p) / 2^31 * 0.5 / inc|)`, the distance to the wrap in increments; the sample
  is `(u - copysign((1 - x)^2, u)) * g`, a two-sided parabolic correction at the wrap (without it
  all 34 fail). `0.5 / inc` by `RECIPS` and two Newton steps (an exact division fails 9). The gain
  `g = -((clip(0.3456 - inc, +-0.1152) + 0.1152) * 4.3402)` is 1 up to an increment of 0.2304
  and falls to 0 at 0.4608 (without it all 34 fail). Every float operation is rounded in the
  40-bit register.
- **Mix.** `a = cross1[m] * s(m, osc 1) + direct1[l] * s(l, osc 1)`, stored;
  `b = (direct2[l] * s(l, osc 2) + a) + cross2[m] * s(m, osc 2)`, stored; `out = b * out[l]`,
  stored. The words are `DM(0xC1D9A / 0xC1D9C / 0xC1D9E / 0xC1DA0 + lane)` and `DM(0xC1DBA + lane)`;
  in the default program 1, 0 / 1, 0 / 0, 0 / 0, 0 and 0.25: both lanes play lane 0's oscillator
  1 (lane 1 through `cross1[0]`; corrected 2026-12-04, ticket 19). Stores keep a 0's sign: past the gain's knee the samples are -0, `0x80000000` (a
  flushing store fails 2, notes 96 and 108).

ctest `w2_osc`: 34 of 34, three negative controls failing (previous pass's increment from 2502,
the key on's pass run from 2500, a start one pass late from 2496). Not observable here: whether
`a` is stored before the second sum (with oscillator 2 at 0 both give the same words). Not
ported: the record's other words (`DM(0xC1D8E..0xC1D99)`, read by other routines), the
routine's other entry `0x1214CF` (another oscillator type), and the filter and later routines.

### 2.2.15 The filter, ported (ticket 19, 2026-12-04)

The routine `0x124D66..0x124EB1` for channel 0 (`I3 = 0xC2C46`, `I4 = 0xC23C2`), in C++
(`w2::Filter`, `source/synth/w2_filter.h`), word for word against `filter.json`
(`tools/wave2/w2_filter.py`, 18 cases: five of `pitch.json`'s, the CC 60 word at the five values
the ARM was seen writing, three cutoff base words, low cutoff with resonance or the second
envelope, two changes with the key held). A Python model of the listing first matched 118
traced entries on four channels.

- **Where.** It runs after the oscillator on the same pass and rewrites `DM(0xC23B3..0xC23BA)` in
  place; the next reader is `0x126ED6`, so the end of the pass holds its output. Like the
  oscillator it starts at pass 17 and does not run on the key on's pass, which zeroes its
  states (the next pass's first two samples are 0).
- **Words.** `DM(0xC2C28 + lane)`, the cutoff coefficient c, written in the same pass by the
  pitch block's PEy half (`0x1257F3`; the cutoff base word `DM(0xC1CEB)` moves it).
  `DM(0xC2C2A + lane)`, a table position, written by the control block (`0x125E5E`; CC 60's word
  `DM(0xC1CF1)` moves it, which is why ticket 13 saw CC 60 change no envelope). Bits 24..31
  index, the low 24 bits interpolate in the 40-bit register.
- **Coefficients.** The gain g is lane 0's position in `DM(0xC0CCB)`, stored (kept in the
  register fails 6); the damping k lane 1's in `DM(0xC0FD1)`, kept in the register (stored fails
  9). Both lanes use the same g and k. Per lane `y = 1 / sqrt(1 + c k + c^2)` by `RSQRTS` and two
  Newton steps (an exact root fails 5); `c1 = 2 c y`, `c2 = k y`, stored. `RSQRTS`'s seed: 8 bits
  of fraction by the exponent's low bit and the fraction's top 6 bits, a 128-byte table read
  from the oracle's build (equal on 312 traced inputs); exponent `-floor(e / 2) - 1`.
- **Stages.** Two in cascade per lane, states s1, s2, s3 each: input u (stage 1: the sample
  times g, without it 6 fail; stage 2: stage 1's output), `v = (u + s2) / 2`, `t = s3 + c1 s1`,
  `s1 = clip(c1 (v - t - c2 s1) + s1, +-1)`, `s2 = u`, `s3 = t`, output `(t + old s3) / 2` (either
  average left out fails all 18). A state-variable low-pass, two of them: 4 poles.
- **History.** The states keep it: the goldens carry the four words from pass 0, since words
  taken as settled before pass 2496 fail the low-cutoff and high-resonance cases from 2496.
- Stores keep a 0's sign, also one flushed from below the smallest normal (a flush to +0 fails
  note 108's case).

ctest `w2_filter`: 18 of 18, both tables equal, three negative controls failing (previous pass's
words from 2496, the key on's pass run and the states kept at the key on from 2501). Not
observable in these cases: the clip (never reached) and the sign of a register value flushed to
0. Not ported: the producers of the four words (the pitch block's PEy half, the control block
`0x125E28`; ported since, 2.2.16), the routine's other entry `0x124EB2`, and the routines after it.

### 2.2.16 The filter's words, ported (ticket 20, 2026-12-04)

The two producers of the filter's four words, in C++, held to `filter.json`'s words every pass
from 17 (where the filter starts) and through the filter to its samples: 19 cases (ticket 19's
and a cutoff base below the clip), word for word.

- **Cutoff, `DM(0xC2C28 + lane)`: the pitch block's PEy half** (`w2::Cutoff`, `w2_pitch.h`). The
  same smoothing loop as the pitch (k = 1: the cutoff base `DM(0xC1CEB)` into `DM(0xC1B0D)`, from
  0; k = 5: the second envelope's depth `DM(0xC1CEF)`, `0x7F000000` in the image and in its
  smoothed copy). `sum = base + 0x00024DFE + 2 * SSF(depth, FIX(out2, 30))`, out2 the second
  envelope's output of the previous pass. The key term `DM(0xC2A23)` does not follow the note
  (`0x00024DFE`, 0 at pass 0 only). The adds saturate: a wrap fails the two cases with the
  second envelope at full amount from a low base. Clip `+-DM(0xC19ED)` = `0x52000000`; the
  table at `sum >> 24` (signed, -82..83) through `I7 = 0xC0BD3` (from pass 1; `0xC0C78` at pass 0),
  interpolated by the low 24 bits in the 40-bit register, stored. The table runs from
  `0.000088` to `1.99`, exponential; its last word is 0.
- **Table position, `DM(0xC2C2A + lane)`: the control block's PEy half** (`w2::Control`,
  `w2_control.h`). A float smoothing loop (`0x125638`) takes `DM(0xC1CF0 + k)` into
  `DM(0xC1B12 + k)`: `y = y * 0.995 + x * 0.005` (`0x3F7EB852`, `0x3BA3D70A`), rounded in the
  register, stored, from 0. The block: `FIX((clip(y, +-0.5) + 0.5) BY 31)` with y CC 60's
  smoothed word `DM(0xC1B13)`. The PEx half writes `y0 + 0.5` (y0 the smoothed `DM(0xC1CF0)`) to
  `DM(0xC23BB)`, the oscillator's shape control of 2.2.12; not ported.
- The test also runs the second envelope (`w2::AdsrEnv`, `w2::EnvAmount` gated until its first
  key on) at the boot's settings; with its amount 0 its smoothed amount still decays from 1,
  so its output is not 0 (a few `1e-7` after the key on), and the cutoff word moves by a bit.

ctest `w2_filter`: 19 of 19 (words and samples), three tables equal; seven spoils seen failing
(wrapping adds 2, base not smoothed 19, no key term 19, interpolation in double 19, position not
smoothed 19, FIX truncating 1, position without its fraction 19). Not modelled: the PEy terms
that are 0 in every capture (the pitch block's two, the control block's `DM(0xC2A27)` and
`(DM(0xC2A29) + DM(0xC1B17)) * DM(0xC2283) + DM(0xC1B15) * mod`); the CCs behind the cutoff base
and `DM(0xC1CF0)` words (not identified here).

### 2.2.17 The output block, ported (ticket 21, 2026-12-05)

After the channels' routines the voice core runs one block per channel (`0x126EBB..0x126F51` for
channel 0, then fifteen more), each adding its channel's four sample pairs to a bus
`DM(0xC11D4..0xC11DB)` that `0x125530` zeroes earlier in the pass; `0x1278C1` reads the sum. In
C++ as `w2::Output` (`source/synth/w2_out.h`), word for word against `out.json`
(`tools/wave2/w2_out.py`, ticket 19's 19 cases and two amp envelope cases, attack and release at
CC 64): the bus at the end of every pass from 2496. Only channel 0 plays and the others add
zeros, so the bus is its block's output (channel 0 adds first: its bus input is 0, run).

- **Input gain** `F4 = amp * DM(0xC2C60) * DM(0xC1B38)`: the amp envelope's level of the same
  pass (`DM(0xC16E2)`, a copy of `DM(0xC1790)`; the previous pass's fails from 2501), 1 (the
  filter writes it) and 0.5.
- **Output gain** `F8 = DM(0xC2C62) * DM(0xC16E8) * DM(0xC1B3A)`: 1, a gate (0 before the first key
  on, 1 from its pass) and 2.
- **Shaper.** `FIX(sample * F4) BY 31`, then a table at `DM(0xC19F2)` = `0xB7A03` read by the
  word's sign bit (`FEXT 31:1`, sign extended, index -1 or 0) and its low 31 bits (`FDEP 0:31`,
  `FLOAT` by -31), interpolated in the 40-bit register. The default program's table is -1, 0, 1:
  the shaper is the sample quantized to 2^-31 (without it all 21 fail); a FIX out of range
  would give all ones, as the oscillator's, never reached here.
- **Out** `shaper * F8 + bus`, stored (a rounded store fails 18).

So the voice's output is the filter's samples times the amp level, quantized; the amp level's
0.5 and the output's 2 cancel. ctest `w2_out`: 21 of 21 with the whole channel ported from pass
0 (three envelopes, pitch, cutoff, control, oscillator, filter, output), the shaper table equal;
two negative controls failing from 2501 (the amp level and the filter's samples of the previous
pass); the gate open from pass 0 and the block skipped on the key on's pass do not show (the amp
level is 0 there). Not ported: the other fifteen channels' blocks, other programs' shaper
tables, the words `DM(0xC1B38)` / `DM(0xC1B3A)` and the gate's velocity (one key word played),
and what `0x1278C1` does with the bus (2.2.18).

### 2.2.18 The bus reader, ported (ticket 22, 2026-12-09)

`0x1278B5..0x127909` reads four buses of eight words, `DM(0xC11D4..0xC11F3)`, multiplies each by
its own gain (`DM(0xC19B8)`, `DM(0xC19C6)`, `DM(0xC19D4)`, `DM(0xC19E2)`) and stores the products
in address order into a frame at `DM(DM(0xC0204) + 0x50)`; the pointer is `0xC0000` in every pass
of the oracle (4500 passes), so the first bus lands in `DM(0xC0050..0xC0057)` and the three others
in the next 24 words. Only the first bus is fed in the cases (the others stay 0). In C++ as
`w2::Output::frame` (`source/synth/w2_out.h`), against the same `out.json`, which now holds the
frame at the end of every pass from 2496 too: `frame = store(r(bus * gain))`.

- **The gain is the boot's fade.** `0x125533..0x125579`, earlier in the pass, writes `DM(0xC19B8)`
  from a ramp state at `DM(0xC19A4..)` (a counter, a level stepped up and clipped, squared): 0 to
  pass 32, then about `((pass - 32) / 217)^2` (pass 39: `0x3A8860EE`, its product with the bus
  truncated, a rounded one is off by an ulp), 1 from pass 250 on. The same code runs for the other
  three buses' gains. Ported in 2.2.19 (before pass 250 the bus is 0 in every case here, so the
  fade does not show in this frame).
- ctest `w2_out`: 21 of 21, bus and frame; the gain equal to `out.json`'s; the frame from the
  previous pass's bus fails from 2501; a wrong gain word and a scaled product fail all 21. Lanes
  swapped do not show: both lanes play the same oscillator in these cases (2.2.14).

So with the fade done the frame is the bus. Not ported: the other three buses (what feeds them),
and what reads the frame (the frame pointer `DM(0xC0204)` never moves here, so whether it
double-buffers is not seen).

### 2.2.19 The fade, ported (ticket 23, 2026-12-09)

`0x12553D..0x125579` runs once per pass, in SIMD, on a state `DM(0xC19B4..0xC19BF)` (three more
copies follow for the other buses' gains, `I0 = DM(0xC19C0)`, `DM(0xC19CE)`...). Each lane, PEx at
the even word and PEy at the odd, holds the routine word it runs, the one pending, the gain, a
level, a counter and a step. The lanes watch channel 0's two routine words: `DM(0xC1B0A)` for PEx,
`0x8412142D` at boot (the oscillator `0x12142D`), and `DM(0xC1B0B)` for PEy, `0x84124D66` (the
filter `0x124D66`). Writing another word into `DM(0xC1B0A)` makes the oracle run it once the fade
has swapped it in (`0x84120000` faults at `0x120000` at that pass; `0x841214CF`, the oscillator
entry `0x1214CF`, runs). Per pass:

- counter + 1; the step, negated while the lane's word differs from its running routine, added to
  the level in the 40-bit register;
- level below 0: `IF LT R4 = DM(-26, I1)` loads 0. A load through `I1` broadcasts (`BDCST1`): when
  either lane's condition holds, PEx's register, 0 or its level, is written back to both lanes, cut
  to 32 bits. Then, where the word is negative as an integer (`COMP(R0, R13)` runs only where LT
  held), the step goes to 0, the word becomes pending, the boot word `DM(0xC19A8 + lane)` runs and
  the counter goes to -16 (broadcast likewise);
- level clipped to +-1; counter 0: the pending routine runs; counter >= 16: the step is
  `DM(0xC19A6 + lane)`, 1/217; counter clipped to +-16;
- `S5 = R4` swaps the lanes' levels, so each lane's gain is PEx level x PEy level; level and gain
  stored truncated.

So at boot both levels rise together (the counter starts at -16 with the oscillator pending) and
the gain is the square of a ramp: 0 to pass 32, 1 from pass 250. An oscillator routine change
fades the gain out linearly over up to 217 passes, runs the boot word for 16, swaps the routine
in, waits 16 more and fades back in. Quirks the port keeps, as `fade.json` shows them at pass
899: a PEy word change alone fades PEy out and runs its boot word `0x120AB5`, but its counter is
then PEx's, broadcast at 16, so it never reaches 0 and the new word never runs, and PEy's level
wanders (gain `0x3F348040`, `pey word`); a PEx word with the top bit clear holds the level at 0,
and the broadcast holds PEy's there too: the gain stays 0 (`top bit clear`).

In C++ as `w2::Fade` (`source/synth/w2_fade.h`), against `fade.json` (`tools/wave2/w2_fade.py`,
seven cases: the boot, an oscillator swap at pass 400, the word put back at 500, a swap at pass
100 during the boot's fade in, a word with the top bit clear, a PEy word alone, and both at once):
the twelve state words at the end of every pass from 1 to 899, from pass 0's state. ctest
`w2_fade`: 7 of 7; two negative controls (levels not swapped, no broadcast) and six spoils fail.
`w2_out` now takes the frame's gain from `w2::Fade` run with the boot's words from pass 1, still 21
of 21. Not ported: the three other instances, and what writes the routine words (the oscillator
and filter types of the program; 2.2.20).

### 2.2.20 Who writes the routine words (ticket 24, 2026-12-09)

The voice core never stores to the routine words (`--watch 0xC1B0A:2`, 20 passes: only the boot's
messages). The ARM writes them, read here from the CC sweep logs of 2.2.4 (`w2_boot.py --watch
0x62004018 --midi`, all 120 CCs at 0, 64 and 127 after a note on, and the CC 46 sequences), the
same words to the three voice-core copies (run):

- **Four records, one per fade instance.** The boot writes `DM(0xC1B0A)`, `DM(0xC1B46)`,
  `DM(0xC1B82)`, `DM(0xC1BBE)` (stride `0x3C`) and the odd word after each: first `0x00120B1D` /
  `0x00125360`, top bit clear, then `0x8n12142D` / `0x8n124D66` with n = 4, 3, 2, 1 from
  `DM(0xC1B0A)` to `DM(0xC1BBE)` (written in the order 1, 2, 3, 4). These are the `R0` words of
  the four fade instances (2.2.19).
- **The top byte counts rebuilds, per lane.** CC 39, 40, 44, 46 and 47 each write one record's
  oscillator word twice in the same event: the old word with the top bit clear (`0x0412142D`),
  then the next count with it set (`0x8512142D`, `0x86..`, up to `0x8D12142D` in 9 rebuilds).
  CC 58, 61 and 65 do the same on the filter word with their own count (`0x85..0x87`). So a
  rebuild always differs from the running word, and the fade of 2.2.19 crossfades it in even when
  the routine stays the same.
- **The routine follows the CC value.** The filter word's routine is `0x124D66` after CC 58 at 64
  and 127, `0x125360` after CC 58 at 0, `0x1251D4` after CC 65 at 127: filter types (not named
  yet). The oscillator word stayed `0x12142D` in every sweep.
- **The record is not always the first.** The sweep at 0 and the CC 46 sequences rebuild
  `DM(0xC1B0A)`; the sweep at 64 rebuilds `DM(0xC1B82)` and the one at 127 `DM(0xC1BBE)`. Which
  earlier CC moves it is not found.
- **Writers (listing pcs of the port stores).** The old word at `0xC01186A8..0xC01186B8`, the new
  one at `0xC0123108..0xC0123118` (also the boot's last writes).

The user chose to port the ARM writers (2.2.21).

### 2.2.21 The ARM writers, ported (ticket 24, 2026-12-09)

Read in the listing (`w2.s`), then held to the ARM's own writes (run):

- **Oscillator word.** New word at `0xC0123088..0xC01230D8`, in the slot builder `0xC0122298`:
  routine = `[[[0xC0420B2C]] + 4 + 4 type] + 8` (+ 4 variant when the type is `0x2D`), the type at
  `+0x98` of the module object, the variant at `+0xA4`; count `[0xC0420B30]` + 1, stored back; word
  = `0x80000000 | (count << 24 & 0x7F000000) | routine & 0xFFFFFF`. The old word,
  `0xC0118600`: the same routine of the object's type under the count as it stands, bit 31 clear.
  The DM address is `0xC01DEEF0[slot]` (`0xC1B0A`, `0xC1B46`, `0xC1B82`, `0xC1BBE`; slots past 11
  go to the other cores). The catalog is built at boot: 66 types, read from an ARM snapshot after
  the boot (`[0xC0420B2C]` = `0xC14C2EC0`); type 2 is `0x12142D`, type 8 `0x1214CF`, type `0x2D`
  has five variants.
- **Filter word.** New word at `0xC010F490..0xC010F4D0`: routine `0xC01DEB70[type]` (seven: `0x124A9E`,
  `0x124D66`, `0x124B86`, `0x124EB2`, `0x125080`, `0x1251D4`, `0x125360`), its own count
  `[0xC041FE38]` + 1; old word `0xC0121048`, the previous type's routine. DM address
  `0xC01DEB8C[slot]`.
- **Boot.** Every slot's two words with type 0 and type 6 and count 0, the oscillators' old words
  (slot 3 first), the filters' new words (type 1), then the oscillators' (type 2): counts 1..4
  from slot 3 to slot 0.

In C++ as `w2::RoutineWords` (`source/synth/w2_routine.h`), against `routine.json`
(`tools/wave2/w2_routine.py`: `w2_boot.py` with a note on and CC 39 / CC 58 moved by hand, and
the three CC sweeps of 2.2.4, about 13 minutes): the boot's 20 writes in order and 29 rebuilds,
each old and new word. The slot and the type of a rebuild are read from the ARM's new word; the
counts, bit 31 and the old word are the port's. ctest `w2_routine`: 4 of 4; the negative control
(no boot) and five spoils (one shared count, the old filter word with the new type, no bit 31,
the old oscillator word one count ahead, the boot's filters in slot order) fail. Not seen: an
oscillator type change (every run keeps type 2), so the old oscillator word with the previous
type is read in the listing only, as are the catalog's types other than 0 and 2. Not ported:
what picks the types (the module objects the program and the panel set); the slot, 2.2.22.

### 2.2.22 The slot of a rebuild: CC 9 (ticket 25, 2026-12-09)

A rebuild lands in the panel's focused slot, and CC 9 sets the focus (run):

- **Found by bisection.** Note on, a group of CCs at 127, then CC 39 = 0, four to six ARM runs at a
  time (`w2_routine.run`): CCs 0..9 move the rebuild to `DM(0xC1BBE)`, 10..38 do not; then 8 / 9
  apart: CC 9 alone.
- **The value.** CC 9 = 1, 2, 3, 4, 31 give slot 0; 32 and 63 slot 1; 64 and 95 slot 2; 96 and
  127 slot 3; 127 then 0 gives slot 0 back. The three sweeps of 2.2.4 (every CC at 0, 64, 127)
  rebuilt slots 0, 2 and 3 for that reason.
- **The code (run + listing).** The CC goes through the generic CC-to-parameter scaling
  `0xC009D76C`: `value * (n + 1) >> 7`, `n` = `[object + 8]` = 3, the parameter's maximum
  (`--show 0xC009D77C`: `r1` = 4, `r2` = `0x180` for CC 9 = `0x60`); `0xC009D4F8` and
  `0xC009D724` are the same scaling with `[object + 0x20]` and a minimum. The value then goes
  through the parameter store `0xC00A50A4` (range check `[+0x10]..[+0x14]`, store, notify), here
  parameter 0 of the panel object `0xC1519840`. `w2_boot.py --show-max N` (new) prints the
  registers past the boot's hits.

In C++ as `RoutineWords::slotFromCc` (`source/synth/w2_routine.h`), and `w2_routine` now takes a
rebuild's slot from the last CC 9 of the case, not from the ARM's address: `routine.json` gains
a `cc9` case (CC 9 = 32, 96, 63, 127, 31 between rebuilds, oscillator and filter); 5 of 5, 34
rebuilds. Spoils: a rounded `value * 3 / 127` fails one case, slot 0 always three. Not ported:
the CC-to-parameter table (which CC reaches which parameter), and what else the focus drives.

### 2.2.23 The types of a rebuild (ticket 26, 2026-12-09)

- **Filter (run + listing).** Probes in the ARM (`w2_routine.run`): CC 65 at 0, 24, 48, 64, 88,
  112 gives filter types 0, 1, 2, 3, 4, 5 (`value * 6 >> 7`, no rebuild where the value maps to
  the same type); CC 58 at 0 gives type 6 (`0x125360`) whatever CC 65, at 64 and 127 CC 65's
  type back (`value * 2 >> 7`); CC 61 rebuilds without changing the type. In the listing, the
  edit-to-module translator reads parameter `0xB5` at `0xC00B88BC`; when it is 1 it reads `0xB6`
  and maps it through `0xC01D3418` (0..5 to 0..5, `0xC00B9540`), otherwise it sends 6; message
  `0x25` to the filter module carries `type << 16`, and the module keeps `(value + 0x8000) >> 16`
  at `+0xD8` (`0xC000AED0`, watched: 6 after CC 58 = 0, 3 after CC 58 = 127 with CC 65 = 64). The
  editor names (`tools/wave2/param_ids.py`, the registration at `0xC0113xxx`): `0xB5`
  `Edt_Syn_kFltEnable`, `0xB6` `Edt_Syn_kFltType`. So type 6 is the filter switched off.
- **Rebuilds.** Any change of a rebuilding parameter's value rebuilds its lane, type changed or
  not: CC 39 / 40 / 44 / 46 / 47 the oscillator, CC 58 / 61 / 65 the filter.
- **Oscillator: not reached.** No CC of the sweeps (every CC at 0, 64, 127) changes the
  oscillator routine; every run keeps type 2 (`0x12142D`). The oscillator category
  (`Edt_Syn_kOscMainCat` and its neighbours) has no CC here.

In C++ as `RoutineWords::filterType`, `fltEnableFromCc`, `fltTypeFromCc` and `kFltTypeTable`
(`source/synth/w2_routine.h`). `w2_routine` now builds every word from the case's MIDI (slot from
CC 9, filter type from CC 58 / 65, oscillator type 2); `routine.json` gains `cc65` (CC 65 in
steps of 8) and `cc58,61,65` (the three crossed): 7 of 7 cases, 55 rebuilds. Spoils: the filter
never switched off fails four cases, `value * 7 >> 7` for the type two. Blind spot: `value > 0`
for kFltEnable passes, because the test checks the words of the rebuilds the ARM makes and CC 58
at 1 or 32 makes none (the listing's scaling is what the port carries); which events rebuild is
not predicted (CC 58 = 64 rebuilds in the sweep at 64 with the enable already 1). Not ported: the
oscillator type, the rebuild trigger, and the other parameters the translator sends.

### 2.2.24 What triggers a rebuild (ticket 27, 2026-12-09)

**A rebuild happens when a rebuilding parameter's stored value in the focused slot changes, and
each slot's values start unset** (run):

- **The scaling per CC.** `--show 0xC009D77C` on each rebuilding CC gives `n + 1` in `r1`: CC 39
  4, CC 40 2, CC 44 3, CC 46 2, CC 47 2, CC 58 2, CC 61 4, CC 65 6 (and CC 9 4). Each then goes
  through the parameter store `0xC00A50A4` of the focused slot's object.
- **Same value, no rebuild.** CC 65 at 0 then 8 (both 0), CC 58 at 0 then 1 and 32, CC 61 at 0
  then 1: one rebuild, at the first.
- **Per slot, from unset.** A slot's first CC of a parameter rebuilds even at the value the boot
  left (CC 58 = 127 in slots 2, 3, 0, 1 in turn: four rebuilds; CC 65 = 24 the same), and the
  next identical one does not. Going to another slot and back does not reset it (CC 58 = 127,
  127, CC 9 = 64, CC 9 = 0, CC 58 = 127: one rebuild). That is the store's `-1` (`0xC00A52D4`
  tests `[r6]` against `-1`). It explains the sweeps, whose eight rebuilds are each slot's
  first touch, CC 58 = 64 included.
- **The filter type is the slot's own.** Slot 0 at CC 65 = 0 (type 0), then CC 9 = 64 and CC 58
  = 127: slot 2 rebuilds at type 1, its own kFltType unset; back in slot 0, CC 58 = 127 rebuilds
  at type 0.

In C++ as `RoutineWords::cc(number, value)` (`source/synth/w2_routine.h`): focus, per-slot values
from `-1`, the eight parameters' maxima and lanes, the rebuild. `w2_routine` now predicts every
write from the case's MIDI, which events rebuild included; `routine.json` gains `first` (the
probes above in one case) and `osc`. Spoils: values starting at 1 instead of unset fail three cases, rebuilding on every CC three, the filter type read from slot 0 four, CC 61 with two values one; each wrong oscillator maximum (CC 39 at 3 values, 40 at 3, 44 at 4, 46 at 3, 47 at 1) fails the `osc` case, which crosses every boundary of 2, 3 and 4 values on CC 39 / 40 / 44 / 46 / 47 (9 of 9 cases, 76 rebuilds). Not ported: the parameter ids
behind the CCs other than 58 / 65, and the oscillator type.

### 2.3 Envelope sustain: DSP-side

- The Stage 4's envelope is the ORG core 2 record chain `0x1274EB..0x127AFF`, whose sustain is the
  decay record's threshold, set by the ARM as the Wave 2's is, to 0 or, at DECAY 127, to 1 (run on the
  copy in PNO core 2, `tools/ns4_decay_oracle.py`; nd-matrix-1's 0.5 is that threshold before the ARM's
  word). The Stage 4
  ORG core 2 window is found in the Stage 4 PNO core 2 with 352 chunk votes at one offset (+5), and
  in **no Wave 2 core** (0 votes in all four; `tools/wave2/sharc_window.py`, run). The Wave 2's
  envelope is other code.
- The ARM sends most synth settings to the DSP unconverted: the knob method `0xC00B76DC` switches
  on a knob index (0..0x67) and posts the raw value as messages `0x01..0x2B` (listing). The
  `AmpEnv` / `FltEnv` id lists `{0xAF, 0xB1, 0xB2, 0xB3}` and `{0xBC, 0xBD, 0xBE, 0xBF, 0xC1}` at
  `0xC01D758C` / `0xC01D75A4` are read by panel display code (`0xC00CF664..0xC00D37F0`, which also
  names the three envelopes "Amp", "Filter", "Mod"), not by voice code (listing).
- So sustain, like the rest of the Wave 2 envelope, is computed on the DSP (inferred from the two
  points above; the knob index that carries `AmpEnvSus` is not identified). Porting it needs the
  oracle of 2.2 driven with notes.

## 3. What nord-vst can port

Ranked by how exact the golden is today.

1. **Exact goldens now, ARM, no new work in the engine model:** the pattern compiler, the record
   player (with the Wave 2's no-window rule as the one difference), the rate table and update, and
   the 28 presets. They are the Stage 4's: porting ticket 14 from the Stage 4 image is porting the
   Wave 2 too. Gate mode (flag `+0x28`) and pan / accent in the event are covered by the same runs.
2. **ARM-side, emulatable:** `kGateSeqDivider` (read only by the pattern copy and paste, 2.2.66)
   and `kArpTarget` (a slot-group rule, 2.2.65): located. Wheel direction and the 4-part slot logic are ARM-side and
   emulatable once their handlers are read.
3. **Needs the Wave 2 SHARC oracle (it boots and runs passes, 2.2; driving notes is next):**
   sample filter, sample vibrato / loop fluctuation (32 raw parameters), dual oscillator,
   wavetable position, and the envelope with its sustain (2.3), likely invert and fast attack too.
4. **No path:** the v0 trigger gate sequencer (`kGateTrig*`, `kGateStereo`): obsolete in v1.24,
   no live code registers it; only a converter reads old programs.

## 4. Open questions

- How the walk's pool is built from the held keys and the range (`+0x63C..+0x644` writers,
  `0xC0133AE8`, `0xC00B3324`) and who advances the step counter `+0x38`.
- Side of envelope sustain, invert, fast attack, mod env mode, wavetable position: their ids are
  read by table-driven code; find the table that maps v7 ids to strip / message words.
- Whether the Wave 2 voice key word carries the pan lane as on the Stage 4.

## 5. Reproduce

```bash
W=<unpacked Wave 2>/bank0_CODE.bin; N=content/firmware/ns4_bank0_CODE.bin
UV="uv run --no-project --python 3.13 --with unicorn --with capstone --with numpy python -I"
$UV tools/wave2/param_ids.py $W --end 0xC0190000 > w2_ids.txt   # three schemas, v7 from 0xC01106B8
$UV tools/wave2/w2_arp.py $N $W presets  --json arp-presets.json
$UV tools/wave2/w2_arp.py $N $W compile  [--selftest] --json arp-compile.json
$UV tools/wave2/w2_arp.py $N $W player   [--selftest] [--resolution 0x18000] --json arp-player.json
$UV tools/wave2/w2_arp.py $N $W rates    --json arp-rates.json
$UV tools/wave2/param_reads.py $W w2_ids_v7.txt                  # who reads each id, DSP posts
py -3.13 -I tools/wave2/jumptable.py $W 0xC00B82F0 0x43 --base 0x81 --names w2_ids_v7.txt
```

### 2.2.25 The oscillator type (ticket 28, 2026-12-09)

- **No MIDI reaches it (run).** The CC sweeps (every CC 0..119 at 0, 64, 127), CC 120..127, and
  program changes 1, 2, 3, 5, 16, 32, 64, 127 (with bank select CC 0 / 32) all leave the
  oscillator routine at type 2 (`0x12142D`). Program changes do rebuild: PC 2 rebuilds both lanes
  of all four slots, PC 16 / 32 / 64 / 127 the four oscillators, PC 1 and 5 nothing (not ported).
  The programs of this flash image all keep oscillator type 2.
- **Where the type comes from (listing).** The edit-to-module translator reads
  `Edt_Syn_kOscBank` (`0xA7`) and `Edt_Syn_kOscWave` (`0xA8`, the names of the table at
  `0xC0111B98`) at `0xC00B87B4`: the wave is clamped to `0xC01CC200[bank]`, the pair stored at
  `[edit + 0xB4]` / `[+0xB8]`, then a jump table on the bank (5 entries, `0xC00B883C`:
  `0xC00B98C0`, `0xC00B98DC`, `0xC00B9898`, `0xC00B9650` twice) builds the module messages.
  Bank 3 and 4 also gate `Edt_Syn_kOscDualMode` (`0xAD`, `0xC00B8850`: messages 6 / 7 from
  `0xC018FD40[mode]`, or 0 and 4 for banks 3 / 4). The getter `0xC008A874` reads a parameter
  from the program object (`[edit + 0x14]`, virtual `+0x28`) unless a modulation record overrides
  it (`[edit + 0x3C]` flag 4).
- **A panel edit, emulated (run).** `w2_boot.py --set-midi PC:ADDR=BYTE/OLD` writes a byte once
  the first MIDI message is in, only over `OLD`. The CC path keeps the parameter id at
  `0x8001F600` when `0xC008D9C0` calls the dispatcher `0xC00A40D4` (the id is written after the
  scaling, so the scaling's return is too early); CC 12 and CC 13 (ids `0x58`, `0x59`) scale to
  128 values, so rewriting their ids to `0xA8` / `0xA7` (and CC 14's `0x5A` to `0xAD`) makes
  CC 13 = kOscBank, CC 12 = kOscWave, CC 14 = kOscDualMode, raw. `w2_routine.py --panel` captures
  three cases this way into `panel.json`: `bank0` (waves 0..62), `banks` (banks 1..5 across
  waves), `dual` (dual mode in banks 3, 4, 0, 1).
- **The rule (run + snapshot + listing).** The translator clamps the wave to `0xC01CC200[bank]`
  (`0x3C`, `0x27F`, `0x1FF`, `0xA27`, `0xA27`), drops the edit when the wave reaches
  `0xC01D3324[bank]` (`0x3D`, `0x280`, `0x200`, `0xA`, `0xA28`: only bank 3 bites, at 10), then
  takes a wave object from the bank's list, built at boot (read from a snapshot after it): bank 0
  `0xC03C7784[wave]` (61 objects), bank 1 `0xC03C798C[wave >> 6]` (10), bank 2
  `0xC03C7B94[wave >> 7]` (4), banks 3 and 4 `0xC03C7D9C[bank]`. An object is a list of module
  messages `{id, value << 16}`: message 0 is the catalog type, message 8 the variant. Bank 0's
  types run 0..18, 23..43, 19, 20, 21, 44, 22, 50..65 (several share a routine: 3..5, 13..17,
  26..28, 6 / 11 / 12 / 36 / 47, 20..22); bank 1 is type `0x2D` with variant `(wave >> 6) % 5`
  (message 9, the other half of the ten, does not reach the routine); bank 2 types 46, 47, 48, 46;
  banks 3 and 4 type 49. kOscBank holds 0..4: bank 5 is refused (no rebuild).
- **Not ported: how panel edits rebuild.** Every bank or wave edit rebuilds the oscillator, even
  when dropped (bank 3 with wave 127 rebuilds at the previous type) or at the same routine, except
  bank 3's wave 127 after wave 1 (no write). Bank 4 writes a second new word (count + 2); in bank
  3 / 4 later edits write the new word alone, no old word; going from bank 4 to bank 0 also
  rebuilds the filter (slot 0, same type); dual mode rebuilds without changing the routine. One
  old word of `bank0` (event 38, wave 35) reads `0x00000000` where `0x28120BF8` is due: not
  understood at the time: a capture fault, fixed in 2.2.26. Bank 2's objects 1..3 need waves of
  128 and up, which the carrier cannot send. Ported in 2.2.26.

In C++ as `RoutineWords::oscType(bank, wave, previous)` with `kLastWave`, `kWaveLimit`,
`kBank0Type`, `kBank2Type` (`source/synth/w2_routine.h`). `w2_routine` checks the routine of every
new oscillator word of the three panel cases against it: 3 of 3. Spoils: no drop fails `banks`,
type = wave in bank 0 `bank0` and `banks`, `wave >> 7` for bank 1 `banks`, type 46 for banks
3 / 4 `banks` and `dual`.

### 2.2.26 How panel edits rebuild (ticket 29, 2026-12-09)

- **The rebuild is the module's commit (run).** Traced with `--show` on the panel cases' edits
  (`--set-midi` carriers of 2.2.25): an edit sends module messages through `0xC0009FD0`; the
  generic message setter `0xC0118600` writes the old word on the edit's first message (its `r2`
  is 0 there and a running count after), and the commit `0xC0122298` writes the new word. The
  commit is reached two ways: `0xC01106B4` once at the end of an edit that sent generic messages,
  and `0xC000C094`, straight from a message, without the setter.
- **What each edit sends (run).** A bank 0 / 1 / 2 wave edit: the wave object's records
  (`0xC00B9664`: message, value, flags `0x11` / `0x31`) through the setter, then the end commit:
  old + new. A bank 3 / 4 wave edit: one record through `0xC000C094` (`r1` = `0x31`, `r2` = the
  wave): new word alone, no end commit. A change to bank 3 / 4: messages 6 and 7 (dual mode,
  `0xC00B9020`) through the setter (old word), the object's record through `0xC000C094` (new
  word), then message 0 through the setter and the end commit (second new word); that is bank
  4's double new word. A change from bank 4 to bank 0 goes through `0xC00B8850` (messages 6 / 7
  from `0xC018FD40`) and also rebuilds the filter.
- **The message layer (listing).** `0xC0009FD0` is the oscillator module's message handler, a
  jump table on the message id (0..`0x58`). Messages 6, 7, 8, 9 store their field (`+0x104`,
  `+0x100`, `+0x108`, `+0x10C`) and, unless `[module + 0x1A4]` is set, go to `0xC01185FC`: with
  no rebuild pending (`[module + 0x11C]` = 0) it writes the old word and starts a timer (`0xC003EB94`,
  10) whose callback (`[+0x124]`) is the commit; with one pending, nothing more. Message 0 stores
  the type at `+0xFC`; when the type is `0x31` (49) and the built type `[+0x128]` is 49 too, it
  commits at once (`0xC000C090` to `0xC0122298`), else it goes the same way. So an edit writes one
  old word at its first deferred message, a new word per immediate commit, and a new word when the
  timer fires after the edit.
- **What each edit sends (run).** A bank edit: messages 6, 7, the wave object's records (message
  0 first), message 5 (via `0xC0139DF8`, the `0xE8` handler at `0xC00B8508`); a wave edit: the
  records, none when the edit is dropped; a dual mode edit (`0xAD`, CC 39's parameter): 6, 7. An
  unchanged value or bank 5 sends nothing. The filter rebuilds (old word after the oscillator's,
  new word after) the first time the bank leaves 4, and never again (cases `leave4a`, `leave4b`:
  4 to 1, 2, 3 and 4 to 3, 0).
- **What the filter receives on leaving bank 4 (run, listing).** Leaving bank 4 runs a deferred
  job (`0xC00AD734`, flag `+0xDF8`) that builds a fixed list of parameter values (`+0xA64`, 12
  bytes each, count `+0xD64`) and sets each through `0xC008D624` (`0xC00AD550`): `0xC3`,
  `0xC8`..`0xE7` and amp envelope `0xAF` / `0xB3` / `0xB4` at 0, `0xB1` at 64, `0xB2` at 127, and
  `0xB5` (filter enable) at 1 only while the filter is on; the same list each time. A set that
  changes the store (`0xC00A2380` returns 1) queues the parameter's dependents (`0xC00A24A0`,
  a bit mask at `+0x8EC`), flushed after (`0xC00A254C`). The enable's store holds nothing until
  this list sets it, so the first departure with the filter on changes it: its dependent, the
  filter type translator (`0xC00B88BC`: enabled, so `0xC01D3418[kFltType]`), sends message
  `0x25` to the module's filter (`0xC000AED0`, type at `+0xD8`), which rebuilds
  (`0xC0121044`: old word, then the commit), same type. Later departures set the same value
  and send nothing. Three cases hold it: `leave4c` (filter type changed by CC 65 after the first
  departure: no rebuild at the second), `leave4d` (changed before: the rebuild carries it),
  `leave4e` (filter off by CC 58 at the first departure: no rebuild; on again, the second
  departure rebuilds).
- **The zero old word was the capture's.** `w2_ports.pairs` took any word with top byte `0x28`
  after a group's filler zero for a new address; the routine word of count `0x28` is one. A
  word stored by the instruction right after the filler (pc + 4) is now the group's value:
  `bank0` event 38 reads `0x28120BF8`, `routine.json` is unchanged at the byte. The boot words that `w2_env.py` and `w2_pitch.py`
  replay (`boot-core1-words.txt`, made by `w2_ports.py`) come out of a fresh boot capture
  identical at the byte too, so their goldens stand. Generalised on 2026-12-13 (ticket 81's
  captures): the value comes after the filler at pc + 8 (loop `0xC0132958`), + 12 (`0xC0116EDC`)
  or before it when the filler is out of line (`0xC0122270`, value `0xC0122160`); every store
  site keeps one role, and every group of three selection captures is `addr, 0, value`. The word
  after `addr` or `addr, 0` is now the value whatever its top byte. The boot capture pairs 39,096
  writes with none dropped (78 before) and gains 41 lines in `boot-core1-words.txt`: the
  interpolation table's `DM(0x96710..0x96715)`, `DM(0x96B0E..0x96B11)`, `DM(0x96F0A..0x96F10)`
  and wave 0's `DM(0xB005E/F)`, `DM(0xB0104/5)`, `DM(0xB0263/4)` with their copies at
  `0xB2391..`, `0xB46C4..`, `0xE005E..`. The goldens that hash the boot words get a new hash and
  the same output.
- **The panel state is per slot (run).** Three cases move the focus with CC 9 between panel
  edits (CC 9 = 64 is slot 2). `slotbank`: bank 3 in slot 0, then bank 3 in slot 2 rebuilds
  slot 2 (its bank was unset), bank 1 back in slot 0 rebuilds from bank 3, and wave 5 rebuilds
  in each slot once. `slotdual`: a dual mode edit in slot 2 rebuilds with slot 2's own type
  (`0x12142D`, the boot's type 2), not the type slot 0's wave edit gave (`0x120B1D`).
  `slot4`: leaving bank 4 rebuilds the filter in slot 2, then again in slot 0, and not at
  slot 0's second departure. So bank, wave, dual mode, the type the module holds and the
  leave-bank-4 rebuild are each the focused slot's own.

In C++ as `RoutineWords::panel(Panel, value)` (`source/synth/w2_routine.h`): stored bank, wave and
dual mode (the CC 39 value), a pending flag per edit, the immediate commit, the first departure
from bank 4 with the filter on. `w2_routine` holds the eleven panel cases write for write: 11 of 11
(the panel test sends other CCs through `cc`). Spoils: no immediate
commit fails `banks` and `dual`, no filter rebuild the same, a filter rebuild at every departure
from 4 `leave4a` and `leave4b`, the first departure spent with the filter off `leave4e`, no
enable condition `leave4e`, an old word per message all three first cases, dropped wave edits
sending `banks`, the panel state shared by all slots `slotbank`, `slotdual` and `slot4`, the
leave-bank-4 flag alone shared `slot4`. Blind spot: message 5 always follows 6 and 7, so dropping it changes no write.
Not ported: the list's other values (no routine word changes with them here); slots 1 and 3
are not run (slots 0 and 2 are).

### 2.2.27 What a panel oscillator type plays (ticket 30, 2026-12-09)

Run: `w2_boot.py` with the panel carriers of 2.2.25, note on, then wave 0 (bank 0 unset, so 0),
then bank 1; `w2_ports.py` on the log lines between the second and third `MIDI in`.

- **The edit's words.** 136 core-1 words; five differ from the boot's last values: the routine
  word `DM(0xC1B0A)` = `0x85120B1D` (ticket 29's prediction), `DM(0xC20AA)` / `DM(0xC20AB)` = 1
  and `DM(0xC20BA)` / `DM(0xC20BB)` = 1. Ticket 14 found the last two written by the boot only;
  a panel edit writes them too.
- **Replayed.** Boot words, the edit's words before pass 0, key on before pass 2500: the frames
  differ from the default from pass 2501 (pass 2600: 0.231 against 0.181 for the default). With
  the routine word alone they differ from both (0.191), so the flags take part in what plays.
- **The routine (listing).** `0x120B1D..0x120BF7` follows the default routine `0x12142D`: two
  increments from `DM(-29, I2)` times the ratios, `FIX ... BY R0`, the gain
  `(clip(c1 - inc, c2) + c2) * c3` (constants `0x3F30F34B`, `0x3E6BEF0F`, `0x400AE2EB`) stored at
  `DM(-22, 0xC22C4)`, four phases per lane, the mix and the output gain. The core is
  `0x12495B`, not the saw `0x12474C`: `x = |FLOAT(p) * 2^-30| + DM(4, I0)`, then Horner steps in
  `x^2` with coefficients `DM(18 / 16 / 14 / 12, I0)`, a polynomial of the folded phase with no
  wrap correction. The entry after the RTS, `0x120BF8`, starts another type: the increment
  through a cubic in `F4` (`0x3EFC9646`, `0xBFBB9043`, `0x3FEC7011`, `0xBF1A171A`).

Not ported. Not read: the table at I0, which flag changes what, and the routines of bank 1
(`0x123B22`), banks 3 / 4 (`0x1243A9`) and bank 0 wave 5 (`0x1216B0`).

### 2.2.28 Bank 0 wave 0's routine, ported (ticket 31, 2026-12-09)

Run: `w2_osc.py` (oracle, Wave 2 image 1 core 1), each case also replayed with the edit's five words
of 2.2.27 before pass 0 (`wave0,*`), R0..R3 / S0..S3 traced at `0x120BF7`; and two cases with one
key-on flag each on the default routine (`reset,lane0/1`). Port: `w2::Oscillator::Routine::Sine`,
`setKeyReset`, `noteOn` (`source/synth/w2_osc.h`), test `w2_osc` (70 cases).

- **The core `0x12495B` (listing).** Per phase `p`: `x = round(|FLOAT(p - 0xC0000000) * 2^-30| +
  DM(0xC2268))`, `DM(0xC2268)` = -1, so `x` is a triangle in [-1, 1] a quarter cycle off the saw's
  phase; `x2 = round(x^2)`; `t = c18 x2 + c16`, `t = t x2 + c14`, `t = t x2 + c12`, each product
  and sum rounded; the sample is `round(t x)`. `c12..c18` = `0x3FC90FAC`, `0xBF25591E`,
  `0x3DA2ACAA`, `0xBB8DEBE6` at `DM(0xC2270 / 72 / 74 / 76)` (the odd words hold the same for
  PEy): `sin(pi x / 2)`. No wrap correction.
- **Gain (listing).** From the pitch increment float `DM(0xC23A5)`:
  `g = round((clip(round(0.6912 - inc), +-0.2304) + 0.2304) * 2.1701)`, stored at `DM(0xC22AE)`,
  then `out = b * round(g * DM(0xC1DBA + l))` with `b` the mix of the default routine. 1 up to
  0.4608, 0 from 0.9216 (the saw's knee doubled: a sine needs no band limit below Nyquist).
- **Key-on reset (run).** `DM(0xC20AA)` alone, on the default routine, zeroes phase word
  `DM(0xC23AB)` (oscillator 1, lane 0) at the key on's pass; `DM(0xC20AB)` alone zeroes
  `DM(0xC23AC)` (lane 1); oscillator 2's phases run on. `DM(0xC20BA/BB)` alone change nothing on
  channel 0. So the reset belongs to the flags, not to the routine; it is why the routine word
  alone played differently in 2.2.27.
- **Results.** 70 of 70 cases, every pass from 2496: samples and the four phase words. The 34
  default-routine cases are the earlier goldens to the byte (same `boot_words_sha256`). Spoils
  seen failing: the saw core on `wave0,default` (pass 2496), the reset ignored on `reset,lane1`
  (pass 2500); by a temporary source edit, no gain, no quarter offset and `c18` dropped each fail
  the 34 `wave0,*` cases.

Not read: lane 1's gain word (`DM(0xC23A6)` assumed equal to `DM(0xC23A5)`; both lanes play the same
in every case), what `DM(0xC20BA/BB)` do, the other types of 2.2.27.

### 2.2.29 Bank 0 wave 1's routine, ported (ticket 32, 2026-12-09)

Run: `w2_boot.py` with the panel carriers of 2.2.25, note on, then wave 1, wave 34, wave 7 (bank
unset, so 0); `w2_ports.py` on each event's log lines, against the boot's last values. Goldens:
`w2_osc.py`, each pitch case replayed with the routine word before pass 0 (`wave1,*`), traced at
`0x121104`. Port: `w2::Oscillator::Routine::Triangle` (`source/synth/w2_osc.h`), test `w2_osc`
(104 cases).

- **The edits' words (run).** Each of the three edits changes one word against the boot: the
  routine word `DM(0xC1B0A)`, `0x85120FB5` (wave 1), `0x86120BF8` (wave 34), `0x87121105` (wave 7).
  The key-on flags of 2.2.28 are wave 0's alone.
- **The routine (listing).** `0x120FB5..0x121104` has the default routine's increments, mix and
  output words. Before the oscillators: the gain `(clip(0.3456 - inc, +-0.1152) + 0.1152) *
  4.3402` from the pitch increment float `DM(-29, I2)`, stored at `DM(-22, 0xC22C4)` (the saw
  core's constants, here outside the core), and `0.5 / inc` by RECIPS and two Newton steps, stored
  at `DM(-10, 0xC22C4)`. Per oscillator, the core `0x124901` runs on the phases `p + inc .. p + 4
  inc`, its four results are stored, then it runs again on the same phases minus `0x80000000`; the
  sample is the stored first minus the second. The new phase is the last of the four.
- **The core `0x124901` (listing).** `c = round(F6 * 0x3FAAAA8F)` (4/3), written back to F6; per
  phase, `u = FLOAT(p xor 0x80000000) * 2^-31`, `x = min(1, |round(FLOAT(p) * 2^-31 * 0.5 /
  inc)|)`, `a = round(1 - x)`, sample `round(round(u^2) - round(round(round(a^2) a) c))`. F6 enters
  as the pitch increment; the routine loads it once per oscillator, so the second call runs on
  `inc (4/3)^2`. `u^2` minus the same half a cycle away is `2|u| - 1`: a triangle, its corners
  rounded by the cubic terms.
- **Results.** 104 of 104 cases, every pass from 2496. Spoils seen failing: the saw core on
  `wave1,default` (pass 2496); by a temporary source edit, `c` reloaded for the second call (32
  cases), the first result not stored (34), no gain (34), `0.5 / inc` not stored (18).

Not read: the routines of waves 34 (`0x120BF8`) and 7 (`0x121105`).

### 2.2.30 Bank 0 waves 2 and 3: the saw again, and the pulse (ticket 33, 2026-12-09)

Run: as 2.2.29, note on, then wave 2, then wave 3. Goldens: `w2_osc.py`, `wave2,default` and the
34 pitch cases with wave 3's words (`wave3,*`), traced at `0x12176A`. Port:
`w2::Oscillator::Routine::Pulse`, `setWidth` (`source/synth/w2_osc.h`), test `w2_osc` (139 cases).

- **Wave 2 (run).** The edit writes `DM(0xC1B0A)` = `0x8512142D`, the boot's routine with another
  top byte, and nothing else. `wave2,default` equals the default golden: the top byte does not
  play.
- **Wave 3's words (run).** `DM(0xC1B0A)` = `0x861216B0`; `DM(0xC1D46)` = `0x40000000` (boot
  `0xFFFFFFFF`); the output gain words of channels 0, 1, 2 (`0xC1DBA/BB`, `0xC1DEC/ED`,
  `0xC1E1E/1F`) = `0x3E333333`, 0.175 (boot 0.25).
- **The routine `0x1216B0` and core `0x1247F6` (listing).** The saw routine's increments, mix and
  output gain, the core called once per oscillator with `R10 = 2 * DM(-12, I1)` and `R6` = 1. The
  core is `0x12474C`'s saw twice: the gain `g` (same knee, not negated), `0.5 / inc` from the
  fixed increment; per phase `p` of `p + inc .. p + 4 inc`, `first = M0 - saw(p) g` with `M0` = 0,
  stored at `DM(0xC22A4 + 2k)`; then `first + saw(p - w) g` with `w = R10`, stored. The new phase is
  the last unshifted one. A pulse of width `w / 2^32`; wave 3's `w = 0x80000000`, a square.
- **The width pointer (listing + run).** The channel dispatch (`0x126C37`) loads
  `I1 = DM(0xC122D)` before calling the channel; a voice routine stores `0xC1D52 + 0x16 * channel`
  there (`IF GT DM(-7, I3) = R15`, `0x120351`), so `DM(-12, I1)` is `DM(0xC1D46)` for channel 0.
  Before the first key on `I1` = 0 (traced at the routine entry): the routine reads
  `DM(0xFFFFFFF4)`, 0 in the oracle, so `w` = 0 and the two saws cancel but for the store of the
  first: the goldens' passes 2496..2499 hold values near `6e-9`. From the key on, the width word
  plays.
- **Results.** 139 of 139 cases. Spoils seen failing: the saw core on `wave3,default` (pass 2496);
  by a temporary source edit, the width used before the first key on, the width word ignored, the
  width not doubled, the first sum not stored (34 cases each).

Not read: waves 4 and 5 (types 4 and 5, the same routine; their words not captured), and the
voice routine that sets `DM(0xC122D)` (when its `IF GT` holds).

### 2.2.31 Bank 0 waves 4 and 5: the pulse's other widths (ticket 34, 2026-12-09)

Run: as 2.2.30, note on, then wave 4, then wave 5. Goldens: `w2_osc.py`, the 34 pitch cases with
each wave's words (`wave4,*`, `wave5,*`).

- **The words (run).** Wave 4: `DM(0xC1B0A)` = `0x851216B0`, `DM(0xC1D46)` = `0x2AAAAAC0`, the
  output gain of channels 0..2 = `0x3E4CCCCD` (0.2). Wave 5: `0x861216B0`, `DM(0xC1D46)` =
  `0x0CCCCCD0`, the gain written back to 0.25. With `w = 2 * DM(0xC1D46)`: wave 3 `0x80000000`
  (a half), wave 4 `0x55555580` (a third), wave 5 `0x199999A0` (a tenth).
- **Results.** 207 of 207 cases with the pulse port of 2.2.30 unchanged.

### 2.2.32 Bank 0 wave 6: a silent oscillator routine (ticket 35, 2026-12-09)

Run: as 2.2.30, note on, then wave 6. Goldens: `w2_osc.py`, the 34 pitch cases with wave 6's word
(`wave6,*`), traced at `0x1249AD`.

- **The word (run).** The edit writes `DM(0xC1B0A)` = `0x851249A2` and nothing else.
- **The routine (listing).** `0x1249A2..0x1249AD`: `R0 = 0`, then `DM(-15 / -13 / -11 / -9, I2) =
  R0` (the four samples, both lanes) and RTS. No increment, no phase, no mix. Types 6, 11, 12, 36
  and 47 of the catalog all hold this routine.
- **Capture.** R1..R3 at the RTS are not samples here, so `w2_osc.py` records `R0 / S0` four times
  for this routine.
- **Results.** 241 of 241 cases: samples 0, phases held from the boot. The saw core on
  `wave6,default` fails at pass 2496.

Not read: what sounds for these types. A silent oscillator routine suggests their source is
another module (sample or wavetable playback).

### 2.2.33 Bank 0 wave 6: the voice is silent in the replay (ticket 36, 2026-12-09)

- **Output (run).** Boot words, `DM(0xC1B0A)` = `0x851249A2` before pass 0, key on at 2500: the
  voice core's frame `DM(0xC0050..0xC0057)` reads 0 at passes 2400, 2499, 2501, 2502, 2510, 2550,
  2600 and 2700. With the boot words alone the same passes play (0.206 at 2510, 0.181 at 2600).
- **Every port (run).** `w2_boot.py` watching `0x62000000..0x6200403F`, `0x62008000` and
  `0x6200C000`, note on, wave 2, then wave 6: only `0x62004018` and `0x6200401C` are written (420
  and 786 writes for the wave 6 edit). Between the wave 2 and wave 6 events the only word that
  differs, on the three voice copies (`0x6200401C` cores 1 and 2, `0x62004018` core 2), is
  `DM(0xC1B0A)`; `0x62004018` core 1 gets the same words both times.
- **Names (listing).** The ARM image holds an oscillator name list at `0xC01A9A94`: Sine,
  Triangle, Square, Pulse 33, Pulse 10, Half Sine, Parabolic, Pulse, Squeeze, Fold, ESaw,
  ESquare, Dual Saw, ... (and "Saw" at `0xC01D9680`). The pointer table found at `0xC0017BC0` is
  not in bank 0's wave order, so wave 6's name is not settled.

Open: whether wave 6 is silent on the hardware or needs what the replay lacks (sample or wavetable
data from the sample flash, a commit past the window, a voice assignment); the boot-built wave
objects `0xC03C7784[wave]` would say what each wave is.

### 2.2.34 Bank 0 wave 6: silent by the catalog (ticket 36, 2026-12-09)

Snapshot `w2_boot.py --snapshot` after the boot (`[0xC0420B2C]` = `0xC14C2EC0`), ARM listing.

- **Wave objects (snapshot).** `0xC03C7784` = 61, then 61 pointers to 0x40-byte objects; each is a
  one-message list: `1`, then a pointer to `0, type << 16, 0, 0x31` (message 0, the type). Wave
  `n` of bank 0 carries `kBank0Type[n]`; wave 6 carries type 6. No name or module field.
- **Catalog (snapshot + listing).** Entry `t` is `t, 1, routine, 0 ...` (type `0x2D`: `0x2D, 5`
  and its five variants). The builder `0xC0134404..0xC0134F90` allocates each entry (`0xC016CD6C`,
  0x2C bytes) and stores a literal routine of its own; types 6, 11, 12, 36 and 47 get `0x1249A2`,
  the routine of the idle voice slots (2.2). Wave 6's silence is the firmware's table.
- **Names (listing, inferred).** The strings at `0xC01A9A94`: Sine, Triangle, Square, Pulse 33,
  Pulse 10, Half Sine, Parabolic, Pulse, Squeeze, Fold, ESaw, ESquare, Dual Saw, ... ("Saw" at
  `0xC01D9680`). Their order matches waves 0..5 as ported (2.2.28..2.2.31); read on, wave 6 is
  Half Sine and types 11, 12 (waves 11, 12) ESaw, ESquare. The literal pool at `0xC0017B54` that
  points at some of them is not a wave-ordered table.

Not read: whether the panel offers waves 6, 11 and 12 or skips them.

### 2.2.35 Bank 0 wave 7: the parabolic routine, ported (ticket 37, 2026-12-09)

Goldens: `w2_osc.py`, the 34 pitch cases with wave 7's word (`wave7,*`) and three with the control
base `DM(0xC1CF0)` at 0.25, at -0.3, and moved to 0.4 at pass 3000; traced at `0x12128F`, with
`DM(0xC23CB..0xC23CE)` recorded at the end of each pass (`shape`). Port:
`w2::Oscillator::Routine::Parabolic`, `setShapeInputs` (`source/synth/w2_osc.h`), test `w2_osc`
(278 cases).

- **The routine (listing).** `0x121105..0x12128F`. Per lane, before the oscillators:
  `inc = FLOAT(DM(-27, I2)) * 2^-31` (oscillator 1's fixed increment), stored at `DM(-6, 0xC22C4)`;
  the saw's gain from the unstored `inc`, stored at `DM(-22, ...)`; `x = clip(DM(9, I2) +
  DM(11, I2), +-1)`; `sh = x * (1 - clip(1.5 inc_stored, +-1))`, stored at `DM(-4, ...)`;
  `d = 1 - sh^2` from the unstored `sh`; `0.5 / inc` and `1 / d` by RECIPS and two Newton steps,
  stored at `DM(-10, ...)` and `DM(0, ...)`; the offset `(FIX(sh_stored - 1 BY 30)) << 1`, stored
  at `DM(-14, ...)`. Each oscillator: the core `0x124901` on its phases with `c` = the stored
  `inc` (oscillator 1's, for both) and the stored `0.5 / inc`, stored; the new phase; the core
  again on the phases minus the offset (on `c * (4/3)^2`, as 2.2.29); the sample is the first
  minus the second. Mix as the saw's; output gain `round(round(out * g) * (1 / d))`.
- **The shape words (run).** The control block `0x125E28..0x125E5E` (2.2.12) stores
  `DM(9, I6)` = `clip(DM(0xC1B12) + DM(0xC2A26), +-0.5) + 0.5` and `DM(11, I6)` (0 in every
  case), `I6` = `0xC23C2` for channel 0, before the oscillator runs in the same pass (the
  previous pass's words fail `wave7,base>0.4`). `DM(0xC1B12)` is the smoothed base
  `DM(0xC1CF0)` (boot -0.5): at rest the shape is ~5e-6 and the routine plays the triangle.
- **Results.** 278 of 278 cases. Shape words 0.75, 0.2 and 0 to 0.8995 (moving) in the three
  base cases. Spoils seen failing: the saw core on `wave7,default` (pass 2496); by a temporary
  edit, the previous pass's shape words (1 case), no shape (37), no `1 / d` (3), the offset from
  the unstored `sh` (6), the `1.5 inc` term dropped (37).

Not ported: the control block's PEx half that makes the shape words; which panel control moves
`DM(0xC1CF0)`.

### 2.2.36 The shape words, ported (ticket 38, 2026-12-09)

Port: `w2::Control::setBase`, `shape()` (`source/synth/w2_control.h`); `w2_osc_test` runs it from
pass 0 and compares its word with the recorded `shape` of 2.2.35 at every pass.

- **The block's PEx half (listing; `I0` = `0xC2A42`, `I2` = `0xC17A4`, `I4` = `0xC1B2A`,
  `I5` = `0xC229C`, `I6` = `0xC23C2` for channel 0, traced at `0x125E2A`).** `F0 = DM(0xC1B12) +
  DM(0xC2A26)`; `F8 = (DM(0xC1B14) + DM(0xC2A28)) * DM(0xC2283) + DM(0xC1B16) * DM(0xC17B2)`.
  Swaps `R9 <-> S8`, `R12 <-> S0`, `R12 <-> S8` and `R1 <-> S5` hand PEy the PEx values: the
  stores `DM(9, I6) = R0` and `DM(11, I6) = R8` write `clip(F0, +-0.5) + 0.5` to `DM(0xC23CB)` and
  `DM(0xC23CC)` alike, and `clip(F8, +-1)` to `DM(0xC23CD)` and `DM(0xC23CE)` alike (the run's
  lanes are equal). `DM(0xC1B12 + k)` is the smoothing of 2.2.16 on `DM(0xC1CF0 + k)`.
- **Modelled.** `y0` smoothed from 0 toward the base `DM(0xC1CF0)`; the shape word
  `clip(y0, +-0.5) + 0.5`, stored. `DM(0xC2A26)` and the second word are 0 in every capture and
  are not modelled.
- **Results.** 279 of 279 cases (one added: the base at 0.8, shape word 1 throughout), the shape
  word equal to the oracle's at every pass from 2496. Spoils seen failing: the shape word left at
  0 (control, pass 2496); by a temporary edit, the base not smoothed (37 cases), the smoothing
  started at -0.5 (37), no clip (1).

Not read: the panel control that writes `DM(0xC1CF0)`; the modulation words `DM(0xC2A26)`,
`DM(0xC2A28)`, `DM(0xC17B2)`.

### 2.2.37 The shape base is CC 38 (ticket 39, 2026-12-09)

- **Run.** `w2_boot.py` (recipe of 2.2.25), note on, then CC 1..119 at 100, one every 1.5 M
  instructions (CC 9, 12, 13, 14, 32 left out); each event's core-1 words through `w2_ports.py`.
  Only CC 38 writes `DM(0xC1CF0)`: `0x3E93264C`, 100 / 127 - 0.5. CCs 39, 40, 44, 46, 47 write
  `DM(0xC1CF2)` and `DM(0xC1CF4)`, CC 45 `DM(0xC1CF4)`, CCs 78, 80, 109 `DM(0xC1CF2)` (all 0
  here); CC 60 writes `DM(0xC1CF1)` (the resonance word of 2.2.16).
- **Listing.** The parameter address tables at `0xC01A9FD4..` and `0xC01AA6C4..` (one row per
  parameter, eight slot words then four core words) hold `0xC1CF0` and `0xC1CF1`. The editor ids
  run `kOscMainCat, kOscBank, kOscWave, kOscPos, kOscCtrl, kOscTuneFine, ...`
  (`0xC01DCCB8..`), and the display strings hold "Osc Ctrl" and "Filter+Osc Ctrl" (a modulation
  destination). CC 38 is read as Osc Ctrl (inferred, the id-to-table link not read).

### 2.2.38 Bank 0 wave 8: two saws, ported (ticket 40, 2026-12-09)

Goldens: `w2_osc.py`, the 34 pitch cases with wave 8's word (`wave8,*`) and four with the control
base at 0.25, -0.3, 0.8 and moved to 0.4 at pass 3000; traced at `0x1215CB`, with
`DM(0xC23BB..0xC23BC)` recorded at the end of each pass (`shape`, two words). Port:
`w2::Oscillator::Routine::SawPair` (`source/synth/w2_osc.h`), test `w2_osc` (317 cases).

- **The edit (run).** Bank 0 wave 8 (CC 12 = 8 after a note on) writes one word of core 1,
  `DM(0xC1B0A)` = `0x851214CF`.
- **The routine (listing, `0x1214CF..0x1215CB`, SIMD over the two lanes).** The increments as the
  saw's, stored at `DM(0xC23A7 + 2o + l)`. `off = (FIX(-DM(0xC23BB + l) BY 30)) * 2`, stored at
  `DM(0xC22B6)`. Per oscillator: `0x12474C` with `R10 = 0` and `R6 = 0.5`, its four samples stored
  at `DM(0xC22A4..)`; `0x12474C` again with `R10 = off`, the new phase stored; the sample is the
  second plus the stored first, in the register. The mix, its stores and the output gain
  `DM(0xC1DBA + l)` are the saw's.
- **The core with its inputs (listing, `0x12474C`).** `R6` scales the gain (`F13 = F6 * gain`,
  negated) and is then replaced by 0.5 for `0.5 / inc`; `R10` is added to the four phases after the
  new phase is taken (`R4 = R3` before `R0..R3 += R5`). The saw routine `0x12142D` passes 1 and 0.
- **The shape word (run).** `DM(0xC23BB)` equals `w2::Control::shape()` (2.2.36) at every pass of
  the 38 cases; at rest it is ~5e-6 and wave 8 plays the saw at full level (two coinciding saws at
  half gain).
- **Results.** 317 of 317 cases. Spoils seen failing: the saw core on `wave8,default` (pass 2496),
  the shape word left at 0 on `wave8,base=0.25` (pass 2496); by a temporary edit, the first saw
  not stored (38 cases), the offset's sign flipped (37: at `c = 1` the offset is half a cycle
  either way), full gain (38), the offset kept in the new phase (38), the difference instead of
  the sum (38).

Not read: the wave's display name.

### 2.2.39 Bank 0 wave 9: a pulse with a moving width, ported (ticket 41, 2026-12-09)

Goldens: `w2_osc.py`, the 34 pitch cases with wave 9's word and four with the control base moved
(as 2.2.38); traced at `0x1216AF`, `DM(0xC23CB..0xC23CE)` recorded each pass. Port:
`w2::Oscillator::Routine::ShapedPulse`, test `w2_osc` (355 cases).

- **The edit (run).** One word of core 1, `DM(0xC1B0A)` = `0x851215CC`.
- **The routine (listing, `0x1215CC..0x1216AF`, SIMD).** Increments as the saw's. Per lane:
  `F2 = FLOAT(DM(0xC23A7 + l)) * 5.5` (`0x40B00000`), clipped to +-1, `L = 1 - F2`;
  `F1 = clip(DM(0xC23CB + l), +-L) + DM(0xC23CD + l)`, clipped to +-1 (`R2` reloaded with 1.0);
  `w = (FIX(F1 BY 30) << 1) - 0x80000000`, stored at `DM(0xC22B6)`. Per oscillator the core
  `0x1247F6` with `R10 = w`, `R6 = 0x3F333333` (0.7, where `0x1216B0` passes 1.0); its stored
  samples reloaded. Mix as the saw's; output gain `-DM(0xC1DBA + l)` (`F4 = -F4`).
- **Results.** 355 of 355. Shape words equal `w2::Control::shape()` and 0 every pass. Spoils seen
  failing: the saw core on `wave9,default`, the shape word left at 0 on `wave9,base=0.25` (pass
  2496); by a temporary edit, no pitch limit (1 case), `L` without 5.5 (1), full gain (38), the
  output not negated (38), no half-cycle bias (38). `m2` ignored passes: 0 in every capture.

Not read: the wave's display name; the second shape word's sources (2.2.36).

### 2.2.40 Bank 0 wave 10: a squeezed sine, ported; the edits of waves 11..40 (ticket 42, 2026-12-10)

Goldens: `w2_osc.py`, wave 10's 34 pitch cases and four moving the control base; traced at
`0x122CDF`, `DM(0xC23BB..0xC23BC)` recorded each pass. Port:
`w2::Oscillator::Routine::SqueezedSine`, test `w2_osc` (393 cases).

- **The edit (run).** One word of core 1, `DM(0xC1B0A)` = `0x85122B5E`.
- **The routine (listing, `0x122B5E..0x122CDF`, SIMD).** Increments as the saw's. Per lane, from
  `F4 = FLOAT(DM(0xC23A7 + l))`: stored at `DM(-6, I4)`; the sine's gain (0.6912, 0.2304, 2.1701)
  stored at `DM(-22, I4)`; `K = DM(0xC23BB + l)^2 * 15 + 1` stored at `DM(-4, I4)`;
  `0.182 / F4` (`R6 = 0x3E3A2E7F`, RECIPS and two Newton steps), `max` with 1, `min` with the
  stored `K`: `k`, stored at `DM(20, I4)`; `1 / k` from the register `k`, stored at `DM(12, I4)`.
  Each oscillator: the four phases, the new one stored; `FLOAT(p) * 2^-31 * k` (stored `k`),
  clipped to +-1, `FIX BY 30`, `ASHIFT 1`; the core `0x12495B` on those words (no quarter-cycle
  offset, as the wave 0 sine has); minus `1 - 1 / k`. Mix as the saw's; output gain
  `-DM(-22, I4) * DM(0xC1DBA + l)`.
- **Results.** 393 of 393; the shape words equal `w2::Control::shape()`. Spoils seen failing: the
  saw core on `wave10,default`, the shape word at 0 on `wave10,base=0.25` (pass 2496); by a
  temporary edit, no `15 c^2` (4 cases), no `0.182 / inc` floor (4), no bias (4), gain not negated
  (38), no clip (4). `k` unstored survives.
- **Edits of waves 11..40 (run).** `w2_boot.py` as 2.2.25, note on, then CC 12 = 11..40 one per 2 M
  instructions; each event's core-1 words that differ from the boot's:

| wave | routine word | other words |
|---|---|---|
| 11, 12 | `0x851249A2`, `0x861249A2` (silent) | none |
| 13..17 | `0x87..8B12176B` | `DM(0xC1D32..34)` (1, 2 / 1.5 / 3, 0.1 / 0.5), ratios `DM(0xC1D8C..8F)`, mix `DM(0xC1D9A..A5)`, out gain `DM(0xC1DBA..)` (0.177 / 0.144), and more |
| 18 | `0x8C121884` | a ratio table `DM(0xC1D8A..0xC1D99)` (0.997 .. 1.045), mix 0.707, ... |
| 19, 20, 21 | `0x8D121E16`, `0x8E121F96`, `0x8F1222EB` | none |
| 22, 23, 24 | `0x90..92122515` | width `DM(0xC1D46)` (`0x40000000`, `0x55555580`, `0x73333300`); out gain 0.175 / 0.2 for 22, 23 |
| 25..31 | `0x123277`, `0x123535`, `0x1238A2`, `0x1227D8`, `0x122998`, `0x122CE0`, `0x122E82` | none |
| 32 | `0x9A1249A2` (silent) | none |
| 33..39 | `0x123036`, `0x120BF8`, `0x120D87`, `0x121290`, `0x121CD0`, `0x121AEF`, `0x121B47` | none |
| 40 | `0xA21219B4` | the ratio table of wave 18 |

  An edit's words land on top of the previous wave's; the table lists only what differs from the
  boot, so a word a previous edit left and this one did not rewrite shows too (13..17 share theirs).

### 2.2.41 Bank 0 wave 19: a windowed sine, ported (ticket 43, 2026-12-10)

Goldens: `w2_osc.py`, wave 19's 34 pitch cases, four moving the control base, the base at -0.8
(shape word exactly 0) and at 0.8 on note 96; traced at `0x121F95`, `DM(0xC23BB..0xC23BC)`
recorded. Port: `w2::Oscillator::Routine::WindowedSine` and `kSqueezeBits`, test `w2_osc` (433
cases).

- **The routine (listing, `0x121E16..0x121F95`, SIMD).** Increments as the saw's. Per lane:
  `R4 = FIX(DM(0xC23BB + l) BY 30)`; index `FEXT R4 BY 23:8` into `M4` (and PEy's into `M5` through
  `M5 = S5`), fraction `FLOAT(FDEP R4 BY 8:23) * 2^-31`; two reads at `0xC086A` and the swap
  `R5 <-> S4` give each lane `T[i]` and `T[i + 1]`; `v = T[i] + (T[i + 1] - T[i]) * frac`, stored at
  `DM(-24, I4)`. The table: `2^(4 i / 128)`, `i = 0..128`, then 16 again. From the register `v`:
  `s` = the sine core's polynomial on `(FIX(v BY 26) << 5) + 0x40000000`; `d = (1 - v^2) v pi * 2`;
  `IF EQ` (on the last add) `s = 1`, `d = 4`; `s / d` by RECIPS and two Newton steps, stored at
  `DM(-12, I4)`. The saw's gain on `FLOAT(inc) * v` (stored `v`), stored at `DM(-22, I4)`. The
  four output words are cleared. A two-pass loop over the oscillators (the increment and phase
  words swapped at each end): `0x12495B` on `FIX(FLOAT(p) * 2^-37 * v BY 31) << 6`, stored;
  `0x12495B` on the phases themselves (the new phase stored); the sample
  `(0.5 - 0.5 s2) * s1 + s / d`; the mix adds into the cleared words (direct first, then the
  cross term), as the saw's otherwise. Output gain `DM(-22, I4) * DM(0xC1DBA + l)`.
- **Results.** 433 of 433; shape words equal `w2::Control::shape()`. Controls: the saw core on
  `wave19,default` and the shape word at 0 on `wave19,base=0.25` fail at pass 2496. By a temporary
  edit:

| Edit | Cases failing |
  |---|---|
  | no interpolation | 37 |
  | no bias | 38 |
  | no window | 40 |
  | phase not squeezed | 39 |
  | gain on `inc` alone (not `inc * v`) | 1 (note 96, `v = 16`) |
  | no zero guard | 1 (base -0.8, `d = 0`) |
  | `v` unstored | 37 |
  | mix not into cleared words | 0: survives, it changes only a `-0` sum, never met here |

### 2.2.42 Bank 0 wave 20: a windowed triangle with a DC blocker, ported (ticket 44, 2026-12-10)

Goldens: `w2_osc.py`, wave 20's 34 pitch cases and six moving the control base (as wave 19's);
traced at `0x12214A`, `DM(0xC23BB..0xC23BC)` and R6..R9 / S6..S9 recorded. Port:
`w2::Oscillator::Routine::WindowedTriangle`, test `w2_osc` (473 cases).

- **The routine (listing, `0x121F96..0x12214A`, SIMD).** `v` per lane as `0x121E16`'s (2.2.41).
  `c = inc * v`, stored; the saw's gain on it; `0.5 / c` by RECIPS and two Newton steps,
  stored. `m = FIX(v BY 25)`. A two-pass loop over the oscillators: `sp = (p * m) SSFR << 6`,
  `hp = sp - 2^31`; the parabola core `0x124901` on `sp`, then on `hp`, `c` scaled in place by the
  first call and reloaded per oscillator only; `tri = first - second`, stored; the sample
  `(0.5 - 0.5 s2) * tri`, `s2` the sine core on the phase. The mix adds into cleared words; output
  `out * g`.
- **The DC blocker.** After the output, per lane over its four samples:
  `y = (x - x') + k y'`, `k = DM(0xC268A) = 0x3F7F9DB2`, each sum rounded to float, the state
  `x'`, `y'` at `DM(0xC2682 + l)`, `DM(0xC2684 + l)` (`DM(-32, I7)`, `DM(-30, I7)`, `I7 = 0xC26A2`).
  The key-on routine `0x1206DA` clears both (watched with stores at key on, pass 30): without
  that clear every case is off by about 0.047 from pass 2501.
- **SSFR rounding.** `(a b 2) >> 32` with the low half rounded to nearest, **ties to even**: three
  cases with `v` exactly 1 or 16 meet an exact tie and fail by 1 ulp with ties up.
- **Results.** 473 of 473. Controls: the saw core on `wave20,default` and the shape word at 0 on
  `wave20,base=0.25` fail. By a temporary edit:

  | Spoil | Cases failed |
  |---|---|
  | no DC blocker | 40 |
  | DC state kept at key on | 40 |
  | SSFR ties rounded up (not to even) | 3 (`v` exactly 1 or 16) |
  | no window | 40 |
  | phase not scaled by `v` | 40 |
  | `c` reloaded for the second parabola core | 34 |

### 2.2.43 Bank 0 wave 21: a hard-synced saw, ported (ticket 45, 2026-12-10)

Goldens: `w2_osc.py`, wave 21's 34 pitch cases and six moving the control base (as wave 19's);
traced at `0x122514`, `DM(0xC23BB..0xC23BC)` recorded. Port: `w2::Oscillator::Routine::SyncSaw`,
test `w2_osc` (513 cases).

- **The routine (listing, `0x1222EB..0x122514`, SIMD).** Increments as the saw's. `v` per lane as
  `0x121E16`'s (2.2.41), stored at `DM(-24, I4)`. The saw's gain on the pitch increment `DM(-29, I2)`
  times `v`, stored at `DM(-12, I4)`. `n = TRUNC v`; `fr = v - n` at `DM(0, I4)`; `n << 25` at `DM(-16, I4)`;
  `m = FIX(v BY 25)` at `DM(-18, I4)`. Two RECIPS with two Newton steps each: `1 / v` and
  `0.5 / inc`, the latter stored at `DM(12, I4)`, their product at `DM(14, I4)`;
  `FIX(-1 / v BY 31)` at `DM(-14, I4)`. The four output words cleared.
- **Per oscillator, four samples.** Phases `p` as the saw's. The slave's wrap: `(p + off) UUF m`,
  `CLIP` at `n 2^25`, `<< 7`, `BTGL 31`, `FLOAT BY -31`, times `DM(14, I4)`; `k = (1 - CLIP 1 BY
  that)^2`. The slave: `u = FLOAT((p UUF m) << 7, BTGL 31)`; `s1 = u - (k COPYSIGN u)`, stored at
  `DM(-32..-26, I4)`. The master: `x = FLOAT p`, `(1 - CLIP 1 BY x DM(12, I4))^2 COPYSIGN x`,
  times `-fr`; the sample that minus `s1`. UUF without `(R)`: truncating. The mix adds into the
  cleared words; output `b (-g out)`.
- **Results.** 513 of 513 on the first run. Controls: the saw core on `wave21,default` and the
  shape word at 0 on `wave21,base=0.25` fail at pass 2496. By a temporary edit:

| Spoil | Cases failed |
  |---|---|
  | no slave wrap correction | 40 |
  | no clip at `n 2^25` | 2 |
  | no master term | 37 |
  | UUF rounded (not truncated) | 40 |
  | fraction not taken (`fr = v`) | 40 |
  | output not negated | 40 |

### 2.2.44 Bank 0 waves 22..24: a soft synced pulse, ported (ticket 46, 2026-12-10)

Goldens: `w2_osc.py`, wave 22's 34 pitch cases and six moving the control base, waves 23 and 24
four each (default, base 0.8, -0.8, 0.8 on note 96); traced at `0x1227D7`, R6..R9 / S6..S9 (the DC
blocker's outputs) and `DM(0xC23BB..0xC23BC)` recorded. Port: `w2::Oscillator::Routine::SyncPulse`,
test `w2_osc` (561 cases).

- **The edits.** Routine word `0x90122515`, `0x91122515`, `0x92122515`; width `DM(0xC1D46)` =
  `0x40000000`, `0x55555580`, `0x73333300` (`w` = 0, 1/3, 0.8); 22 and 23 also write the output gains
  `DM(0xC1DBA..)` (0.175, 0.2) for channels 0..2.
- **Setup (listing, `0x122515..0x1227D7`, SIMD).** Increments as the saw's. `v` as `0x121E16`'s,
  stored at `DM(-24, I4)`. `fi = FLOAT inc` stored at `DM(-6, I4)`; `c = fi * v` from the registers,
  stored at `DM(4, I4)`. `lim1 = 1 - CLIP(4 c, 1)` (register `c`). `w = 2 (FLOAT DM(-12, I1) - 0.5)`;
  `wc = CLIP w BY lim1`, stored at `DM(-4, I4)`; `a1 = 0.5 wc + 0.5` at `DM(2, I4)`. RECIPS pairs:
  `k1 = MAX(0.5 / c, 2)` at `DM(14, I4)` and `(1 - |w|) / (1 - |wc|)` at `DM(16, I4)`. The saw's gain
  on `c` at `DM(-10, I4)`. `lim2 = 1 - CLIP(4 fi, 1)`; `a2 = 0.5 CLIP(-1 BY lim2) + 0.5` at
  `DM(-2, I4)`; `k2 = MAX(0.5 / fi, 2)` at `DM(12, I4)`; the saw's gain on `fi` at `DM(-12, I4)`.
- **The soft pulse.** On a phase word `q` with edge `a` and slope `k`: `d = |FLOAT q| - a`,
  `e = 1 - (CLIP 1 BY d k)`, `soft = (1 COPYSIGN d) - (e^2 COPYSIGN d)`: +-1 away from the edge, a
  squared ramp through 0 within `1 / k` of it.
- **Per oscillator, four samples.** Slave `q = ((p UUF FIX(v BY 25)) << 7) + DM(-12, I1)`;
  `t0 = soft(q, a1, k1)` stored at `DM(-32..-26, I4)`; master `t1 = soft(p, a2, k2)`;
  the sample `(0.5 t1 + 0.5) (t0 - 1) + 1 + wc`. The mix adds into cleared words; output
  `b (g(fi) out) g(c) (1 - |w|) / (1 - |wc|)`. Then the DC blocker of 2.2.42 through
  `I7 = DM(-9, I3)` (`0xC26A2`, the same state and `k`).
- **`I1` (trace).** At `0x122567` `I1` is 0 on passes 100 and 2499 and `0xC1D52` from 2501: the
  width read is `DM(-12)`, 0 in the oracle, until the first key on (`DM(0xC122D)`, 2.2.30). The
  oscillator's `bound_` (already the pulse's, ticket 33) gates it. Both lanes read the same word.
- **Registers, not stores.** The first port took `c` from the stored `fi` and `v` and failed 22
  cases by 1 to 2 ulp after pitch moves. A trace of `q`, `d`, `k1` and the soft pulse at the first
  failing pass, replayed in Python, matched the 40-bit model; the difference was `c` (the listing
  multiplies `F2 * F4`, the FLOAT and the interpolation, before either store).
- **Results.** 561 of 561. Controls: the saw core on `wave22,default` and the shape word at 0 on
  `wave22,base=0.25` fail at pass 2496. By a temporary edit:

| Spoil | Cases failed |
  |---|---|
  | width read before the first key on | 48 |
  | `c` from the stored `fi` and `v` | 22 |
  | no DC blocker | 48 |
  | no master fade | 45 |
  | no width offset (`+ wc`) | 6 (waves 23, 24; wave 22's `wc` is 0) |
  | width not added to the slave phase | 45 |
  | no `(1 - |w|) / (1 - |wc|)` gain | 48 |
  | width not clipped | 48 |

### 2.2.45 Bank 0 wave 25: a synced pulse times the saw, ported (ticket 47, 2026-12-10)

Goldens: `w2_osc.py`, wave 25's 34 pitch cases and six moving the control base (as wave 22's);
traced at `0x123534`, `DM(0xC23BB..0xC23BC)` recorded. Port:
`w2::Oscillator::Routine::SyncPulseSaw`, test `w2_osc` (601 cases).

- **Setup (listing, `0x123277..0x123534`, SIMD).** As `0x122515`'s (2.2.44) without the width:
  `v` at `DM(-24, I4)`, `fi` at `DM(-6, I4)`, `c = fi v` from the registers at `DM(4, I4)`;
  `k1 = MAX(0.5 / c, 2)` at `DM(14, I4)`, the saw's gain on `c` at `DM(-10, I4)`;
  `lim2 = 1 - CLIP(4 fi, 1)` stored at `DM(0, I4)` and reloaded; `a2 = 0.5 CLIP(-1 BY lim2) + 0.5`
  at `DM(-2, I4)`; a RECIPS pair: `k2 = MAX(0.5 / fi, 2)` at `DM(12, I4)` and `a2 / (1 - a2)` from
  the register `a2` at `DM(-20, I4)`; the saw's gain on `fi` at `DM(-12, I4)`.
- **Per oscillator, four samples.** `u = soft(q, 0.5, k1) g(c) + 1`, `q = (p UUF FIX(v BY 25)) << 7`,
  stored at `DM(-32..-26, I4)`; `y = u (0.5 soft(p, a2, k2) + 0.5)`, stored; the master's saw
  `s = FLOAT(p BTGL 31) g(fi) - 1` on the new phases; the sample `y s + 1 - 0.5 DM(-20, I4)`. The mix
  adds into cleared words; output `b (-0.5 g(fi)) out`. No DC blocker.
- **Results.** 601 of 601 on the first run (the register-versus-store lesson of 2.2.44 applied).
  Controls: the saw core on `wave25,default` and the shape word at 0 on `wave25,base=0.25` fail at
  pass 2496. By a temporary edit:

| Spoil | Cases failed |
  |---|---|
  | `c` from the stored `fi` and `v` | 21 |
  | the stored `a2` in `a2 / (1 - a2)` | 0: survives, `a2` loses no bits in its store here |
  | no master fade | 40 |
  | no constant `1 - 0.5 a2 / (1 - a2)` | 40 |
  | no master saw | 40 |
  | slave pulse not scaled by `g(c)` | 40 |
  | output not negated | 40 |

### 2.2.46 Bank 0 wave 26: two synced pulses times the saw, ported (ticket 48, 2026-12-10)

Goldens: `w2_osc.py`, wave 26's 34 pitch cases and six moving the control base; traced at
`0x1238A1`, `DM(0xC23BB..0xC23BC)` recorded. Port: `w2::Oscillator::Routine::SyncPulsePairSaw`,
test `w2_osc` (641 cases).

- **Constants.** The routine reads `DM(-26, I0)`, `DM(-2, I0)`, `DM(-12, I0)`, `DM(-8, I0)`,
  `DM(-16, I0)`; `I0 = 0xC2264` (traced), a pool of lane pairs at `0xC2248..0xC2263`: 0.375, 0.5,
  0.75, 0.99, 0, `0x7EB851EB`, `0xC0000000`, `0x80000000`, 25, 31, -31, -15, -35, 1 (offsets -28
  to -2).
- **Setup (listing, `0x123535..0x1238A1`, SIMD).** `v` as `0x121E16`'s, doubled in the register
  (`F4 + F4`) and stored at `DM(-24, I4)`; a quarter of it at `DM(-22, I4)`. `fi` at `DM(-6, I4)`;
  `c = fi * 2v` from the registers at `DM(4, I4)`, a quarter of it at `DM(6, I4)`. From each stored
  rate: `MAX(0.5 / rate, 2)` (`DM(14, I4)`, `DM(-8, I4)`) and the saw's gain (`DM(-10, I4)`,
  `DM(16, I4)`). `lim2`, `a2`, `k2` and the saw's gain on `fi` as wave 25's; the RECIPS pair gives
  `a2 / (2 (1 - a2))` (`F5 + F5`), and `1 - ` that is stored at `DM(-20, I4)`.
- **Per oscillator, four samples.** `u = soft(q, 0.5, k1) g(c) + 1`, `q` the phase times `2v`,
  stored; `uq = soft(qq, 0.5, kq) g(c / 4) + 1`, `qq = ((p UUF FIX(v / 2 BY 25)) << 7) - 0xC0000000`;
  `y1 = uq u`, stored; `y2 = (0.25 soft(p, a2, k2) + 0.25) y1`, stored; the master's saw
  `s = FLOAT(p BTGL 31) g(fi) - 1` on the new phases; the sample `s y2 + DM(-20, I4)`. Mix into
  cleared words; output `b (-0.5 g(fi)) out`, as wave 25's.
- **Results.** 641 of 641 on the first run. Controls: the saw core on `wave26,default` and the
  shape word at 0 on `wave26,base=0.25` fail at pass 2496. By a temporary edit:

| Spoil | Cases failed |
  |---|---|
  | no second pulse | 40 |
  | second pulse not a quarter on | 40 |
  | second pulse at `2v`, not `v / 2` | 40 |
  | master fade `0.5 soft + 0.5` (wave 25's) | 40 |
  | `v` not doubled | 39 |
  | the constant as wave 25's (`1 - 0.5 a2 / (1 - a2)`) | 0: survives, doubling the divisor is exact |

### 2.2.47 Bank 0 wave 27: a synced pulse gated by the master, ported (ticket 49, 2026-12-10)

Goldens: `w2_osc.py`, wave 27's 34 pitch cases and six moving the control base; traced at
`0x123B21`, `DM(0xC23BB..0xC23BC)` recorded. Port: `w2::Oscillator::Routine::SyncPulseFade`, test
`w2_osc` (681 cases).

- **Setup (listing, `0x1238A2..0x123B21`, SIMD).** The shape word times 0.75 before the table
  read (`F4 = F4 * 0.75`, then `FIX BY 30`), the result doubled (`F4 + F4`) and stored at
  `DM(-24, I4)`: `v = 2^(3c + 1)`. `fi`, `c = fi v` (registers), `k1`, the saw's gain on `c`,
  `lim2` as wave 25's; `a2 = 0.5 CLIP(0 BY lim2) + 0.5 = 0.5`; `k2` and `a2 / (1 - a2)` at
  `DM(-20, I4)`; the saw's gain on `fi` at `DM(-12, I4)`.
- **Per oscillator, four samples.** `u = soft(q, 0.5, k1) g(c) + 1` as wave 25's, stored; on the
  new phases, `p - (0xC0000000 + 2 inc)`; `y = u (0.5 soft(that, a2, k2) + 0.5)`; the sample
  `y - (1 - 0.5 DM(-20, I4))`. Mix into cleared words; output `b g(fi) out`.
- **Results.** 681 of 681 on the first run. Controls: the saw core on `wave27,default` and the
  shape word at 0 on `wave27,base=0.25` fail at pass 2496. By a temporary edit:

| Spoil | Cases failed |
  |---|---|
  | `v` read at `c`, not `0.75 c` | 36 |
  | master phase not shifted | 40 |
  | shifted a quarter only (no `- 2 inc`) | 40 |
  | no constant | 40 |
  | output as wave 25's (`-0.5 g(fi)`) | 40 |
  | `a2` as wave 25's (`CLIP -1`) | 40 |

### 2.2.48 Bank 0 wave 28: a sine through one pole, ported (ticket 50, 2026-12-10)

Goldens: `w2_osc.py`, wave 28's 34 pitch cases and six moving the control base; traced at
`0x122997`, `DM(0xC23BB..0xC23BC)` recorded. Port: `w2::Oscillator::Routine::PoleSine`, test
`w2_osc` (721 cases).

- **Setup (listing, `0x1227D8..0x122997`, SIMD; scratch `I4 = 0xC22C4`).** Increments as the
  saw's. The sine's gain (`0x3F30F34B`, `0x3E6BEF0F`, `0x400AE2EB`) on `FLOAT inc` at
  `DM(-22, I4)`. `a = 0.987 (0x3F7CAC08) - 4 FLOAT inc`; `IF LT R4 = M0` (`M0 = 0`, set at
  init); `b = a DM(-7, I2)` (the shape word) at `DM(14, I4)`; `1 - 0.85 b` (register `b`) at
  `DM(16, I4)`; from the stored `b`: `b^2 + 1` at `DM(18, I4)`, `2 b` at `DM(0, I4)`.
- **Per oscillator (written out twice, not a loop).** The sine core `0x12495B` on the phases plus
  `0x40000000`, stored at `DM(-32..-26, I4)`; the phases advanced; the core on them; each sample
  `DM(-32 + 2k, I4) / (DM(18, I4) + DM(0, I4) sin)` by RECIPS and two Newton steps. Oscillator 0's
  samples are written to the output words (lane terms swapped by `R8 = S8`), oscillator 1's added:
  the common mix, uncleared. Output `b (g DM(16, I4)) out`.
- **Results.** 721 of 721 on the first run. Controls: the saw core on `wave28,default` and the
  shape word at 0 on `wave28,base=0.25` fail at pass 2496. By a temporary edit:

| Spoil | Cases failed |
  |---|---|
  | `a` not floored at 0 | 1 (note 96) |
  | `b^2` from the register, not the store | 1 |
  | no pole (denominator 1) | 40 |
  | numerator not a quarter on | 40 |
  | no `1 - 0.85 b` gain | 39 |
  | that gain on the stored `b` | 3 |

### 2.2.49 Bank 0 wave 29: the pole sine on twice the phase, ported (ticket 51, 2026-12-10)

Goldens: `w2_osc.py`, wave 29's 34 pitch cases and six moving the control base; traced at
`0x122B5D`, `DM(0xC23BB..0xC23BC)` recorded. Port: `w2::Oscillator::Routine::PoleSineDouble`,
test `w2_osc` (761 cases).

- **The listing against `0x1227D8`'s (2.2.48), `0x122998..0x122B5D`.** Four differences: the
  slope `8.0` (`0x41000000`) for `4.0`; `0.98` (`0x3F7AE148`) for `0.987`; `0.7` (`0x3F333333`) for
  `0.85`; no reload of `DM(14, I4)` before `b^2 + 1` and `2 b` (the register `b`); and
  `R0 = R0 + R0` .. `R3 = R3 + R3` before each oscillator's second call of the sine core (the
  phases doubled). The rest is line for line the same.
- **Results.** 761 of 761 on the first run. Controls: the saw core on `wave29,default` and the
  shape word at 0 on `wave29,base=0.25` fail at pass 2496. By a temporary edit:

| Spoil | Cases failed |
  |---|---|
  | sine on the phase, not twice it | 39 |
  | `b^2` and `2 b` from the store | 2 |
  | 0.987, wave 28's | 39 |
  | slope 4, wave 28's | 39 |
  | gain `1 - 0.85 b`, wave 28's | 39 |

### 2.2.50 Bank 0 wave 30: a sine on a bent phase, ported (ticket 52, 2026-12-10)

Goldens: `w2_osc.py`, wave 30's 34 pitch cases and six moving the control base; traced at
`0x122E81`, `DM(0xC23BB..0xC23BC)` recorded. Port: `w2::Oscillator::Routine::WarpedSine`, test
`w2_osc` (801 cases).

- **Setup (listing, `0x122CE0..0x122E81`, SIMD; scratch `I4 = 0xC22C4`).** `FLOAT inc` stored at
  `DM(-6, I4)`; the sine's gain on the register at `DM(-22, I4)`. `e = 1 - (1 - c)^2`, `c` the shape
  word `DM(-7, I2)`; `lim = 1 - CLIP(5.5 DM(-6, I4), 1)`; `w = e lim` (stored at `DM(-4, I4)`, the
  register used); a RECIPS pair: `1 / (1 - w)` at `DM(20, I4)`, `1 / (1 + w)` at `DM(22, I4)`.
- **Per oscillator (written out twice).** The phases advanced and stored first; `x = FLOAT p BY
  -31`; `hi = (x - 1) DM(22, I4)`, `lo = (x + 1) DM(20, I4)`; `COMP(lo, 1)`, `IF GE` take `hi`;
  `FIX BY 30`, `ASHIFT 1`: the phase word for the sine core `0x12495B`. The common mix as wave
  28's; output `b g out`.
- **Results.** 801 of 801 on the first run. Controls: the saw core on `wave30,default` and the
  shape word at 0 on `wave30,base=0.25` fail at pass 2496. By a temporary edit:

| Spoil | Cases failed |
  |---|---|
  | no bend (`y = x`) | 40 |
  | shape not squared (`e = c`) | 37 |
  | no pitch limit | 39 |
  | `FIX` truncating | 38 |
  | switch on `> 1`, not `>= 1` | 0: survives, `lo` never lands on exactly 1 here |

### 2.2.51 Bank 0 wave 31: the bent sine by halves, ported (ticket 53, 2026-12-10)

Goldens: `w2_osc.py`, wave 31's 34 pitch cases and six moving the control base; traced at
`0x123035`, `DM(0xC23BB..0xC23BC)` recorded. Port: `w2::Oscillator::Routine::HalfWarpedSine`, test
`w2_osc` (841 cases).

- **The listing against `0x122CE0`'s (2.2.50), `0x122E82..0x123035`.** One RECIPS (`1 / (1 - w)`
  at `DM(20, I4)`), not a pair. Per sample: `LSHIFT p BY -31` kept, `BCLR p BY 31`, `FLOAT BY -31`
  (0..1), times `DM(20, I4)`, `CLIP BY 1`, `FIX BY 30`, `LSHIFT 1`; `IF NE` on the kept bit,
  `- 0x80000000`; the sine core. The rest as wave 30's.
- **Results.** 841 of 841 on the first run. Controls: the saw core on `wave31,default` and the
  shape word at 0 on `wave31,base=0.25` fail at pass 2496. By a temporary edit:

| Spoil | Cases failed |
  |---|---|
  | second half not shifted | 40 |
  | no hold at 1 (no `CLIP`) | 5 (the cases where `w` is large) |
  | top bit kept | 40 |

### 2.2.52 Bank 0 wave 33: the bent sine with two bumps, ported (ticket 54, 2026-12-10)

Goldens: `w2_osc.py`, wave 33's 34 pitch cases and six moving the control base; traced at
`0x123276`, `DM(0xC23BB..0xC23BC)` recorded. Port: `w2::Oscillator::Routine::BumpedWarpedSine`,
test `w2_osc` (881 cases).

- **Setup (listing, `0x123036..0x123276`, SIMD; scratch `I4 = 0xC22C4`).** The saw's gain on the
  pitch increment `DM(-29, I2)` at `DM(-22, I4)`. `w` as wave 30's with the pitch increment in
  `CLIP 5.5`; stored at `DM(-4, I4)`; `(2 / pi) w` (`0x3F22F983`, register `w`) at `DM(-12, I4)`; the
  RECIPS pair `1 / (1 - w)`, `1 / (1 + w)` at `DM(20, I4)`, `DM(22, I4)`, and `pi` (`0x40490FDB`) times
  their difference (registers) at `DM(0, I4)`; `0.5 / inc` at `DM(-10, I4)`. Output words cleared.
- **Per oscillator, four samples (loop).** Wave 30's bend, interleaved over the four phases
  (dual add / subtract, `COMP`, `IF GE`), `FIX BY 30`, `ASHIFT 1`, plus `0x40000000`; the sine
  core; plus `DM(-12, I4)`: `u`, stored. The bump on `p - 0x80000000`: `b = 1 - CLIP(1 BY x DM(-10, I4))`,
  `b^3 DM(0, I4) (2 / 3) inc` (`0x3F2AAA3B`), plus `u`, stored. The phases advanced and stored; the
  bump again on `p + FIX(DM(-4, I4) BY 31)`, plus the stored sum: the sample. Mix into cleared
  words; output `b g out`.
- **Results.** 881 of 881 on the first run. Controls: the saw core on `wave33,default` and the
  shape word at 0 on `wave33,base=0.25` fail at pass 2496. By a temporary edit:

| Spoil | Cases failed |
  |---|---|
  | no bump at the half | 35 |
  | no bump at `w` | 39 |
  | no `(2 / pi) w` offset | 39 |
  | bent sine not a quarter on | 40 |
  | bump squared, not cubed | 39 |

### 2.2.53 Bank 0 wave 34: the folded sine, ported (ticket 55, 2026-12-10)

Goldens: `w2_osc.py`, wave 34's 34 pitch cases and six moving the control base; traced at
`0x120D86`, `DM(0xC23BB..0xC23BC)` and the DC blocker's state `R6..R9 / S6..S9` recorded. Port:
`w2::Oscillator::Routine::FoldedSine`, test `w2_osc` (921 cases).

- **Setup (listing, `0x120BF8..0x120D86`, SIMD; scratch `I4 = 0xC22C4`).** The saw's gain on
  `FLOAT inc` at `DM(-22, I4)`. Horner on the shape word `c`: `P(c) = (((0x3EFC9646 c + 0xBFBB9043) c
  + 0x3FEC7011) c + 0xBF1A171A) c + 1`, at `DM(-12, I4)`. `0x3E22F981 / DM(-29, I2)` (`1 / (2 pi
  inc)`) by RECIPS at `DM(-10, I4)`; `0x40490FD0` (pi) at `DM(0, I4)`. Output words cleared.
- **Per oscillator, four samples (loop).** The phases advanced and stored; the sine core;
  `a = ABS(sine (c + 1) + (1 - c))`, stored; the bump `b = 1 - CLIP(1 BY a DM(-10, I4))`,
  `b^3 DM(0, I4) 0x3F2AAA3B DM(-29, I2)`, plus `a`, minus `P(c)`. The common mix; output `b g out`;
  then the DC blocker of 0x121F96 (2.2.42) on the stored samples.
- **Results.** 921 of 921 on the first run. Controls: the saw core on `wave34,default` and the
  shape word at 0 on `wave34,base=0.25` fail at pass 2496. By a temporary edit:

| Spoil | Cases failed |
  |---|---|
  | no fold (no `ABS`) | 39 |
  | no bump | 40 |
  | no `P(c)` offset | 40 |
  | no DC blocker | 40 |
  | bump squared, not cubed | 40 |

### 2.2.54 Bank 0 wave 35: the sine of a clipped ramp, ported (ticket 56, 2026-12-10)

Goldens: `w2_osc.py`, wave 35's 34 pitch cases and six moving the control base; traced at
`0x120FB4`, `DM(0xC23BB..0xC23BC)` recorded. Port: `w2::Oscillator::Routine::ClippedSine`, test
`w2_osc` (961 cases).

- **Setup (listing, `0x120D87..0x120FB4`, SIMD; scratch `I4 = 0xC22C4`).** The saw's gain on the
  pitch increment `DM(-29, I2)` at `DM(-22, I4)`. `v = 14 c^2 + 2` (`0x41600000`) at `DM(-4, I4)`;
  `0x3E3A2E7F / FLOAT inc` by RECIPS, `MAX` 2, `MIN` the stored `v`: `m`, at `DM(20, I4)`; `1 / m`
  (register `m`) at `DM(12, I4)`; `(2 / pi) / m` (`0x3F22F983`) at `DM(-12, I4)`; the stored `m`
  times `-pi / 4` (`0xBF490FDB`) at `DM(0, I4)`; `0.5 / inc` at `DM(-10, I4)`. Output words cleared.
- **Per oscillator, four samples (loop).** `FLOAT p BY -31` times `DM(20, I4)`, `CLIP BY 1`, `FIX
  BY 30` (no shift: a quarter cycle each way); the sine core; plus `DM(-12, I4)`, stored. Wave 33's
  bump (`DM(0, I4) 0x3F2AAA3B DM(-29, I2)`) on `p + FIX(DM(12, I4) BY 31)`, plus the stored, stored;
  the phases stored; the bump on `p - FIX(DM(12, I4) BY 31)`, plus the stored: the sample. Mix
  into cleared words; output `b g out (-2)` (`0xC0000000`).
- **Results.** 961 of 961 on the first run. Controls: the saw core on `wave35,default` and the
  shape word at 0 on `wave35,base=0.25` fail at pass 2496. By a temporary edit:

| Spoil | Cases failed |
  |---|---|
  | no clip at 1 | 38 |
  | no cap `2 + 14 c^2` | 40 |
  | no floor 2 | 8 (the high notes, where `0.182 / inc` falls under 2) |
  | no bumps | 38 |
  | gain without `-2` | 40 |

### 2.2.55 Bank 0 wave 36: two parabolas summed, ported (ticket 57, 2026-12-10)

Goldens: `w2_osc.py`, wave 36's 34 pitch cases and six moving the control base; traced at
`0x12142C`, `DM(0xC23BB..0xC23BC)` recorded. Port: `w2::Oscillator::Routine::ParabolaSum`, test
`w2_osc` (1001 cases).

- **The listing against `0x121105`'s (2.2.35), `0x121290..0x12142C`.** `c` is the shape word
  `DM(-7, I2)`, not the clipped modulation sum, and is stored as is at `DM(-4, I4)`. The gain's
  divisor `d = 1 + (1 - c)^2 - 2 (c / 2)^2`, and RECIPS of `d` scaled by 2, not 1. The offset
  `FIX(c BY 30)`, `ASHIFT 1`, without the `- 1`. A DC term `(2 / 3) FLOAT(inc)^2 - 2 / 3`
  (`0x3F2AAAAA`, the stored `FLOAT inc`) at `DM(-12, I4)`. `R6`, `R7` reloaded before each of the
  four core calls, so each call scales the stored `FLOAT inc` by 4/3 once. The two cores added,
  `F4 + F0`, not subtracted; plus `DM(-12, I4)`. Mix and output gain as `0x121105`'s.
- **Results.** 1001 of 1001 on the first run. Controls: the saw core on `wave36,default` and the
  shape word at 0 on `wave36,base=0.25` fail at pass 2496. By a temporary edit:

| Spoil | Cases failed |
  |---|---|
  | difference, wave 7's | 40 |
  | `c` not reloaded for the second core, wave 7's | 40 |
  | no `(2 / 3)(inc^2 - 1)` | 40 |
  | no offset (`c 2^31`) | 39 |
  | gain numerator 1, not 2 | 40 |

### 2.2.56 Bank 0 wave 37: a sine gated by a sine, ported (ticket 58, 2026-12-10)

Goldens: `w2_osc.py`, wave 37's 34 pitch cases and six moving the control base; traced at
`0x121E15`, `DM(0xC23BB..0xC23BC)` recorded. The trace reads `R0..R3 / S0..S3`: the routine ends
on its own mix, after the DC blocker. Port: `w2::Oscillator::Routine::GatedSine`, test `w2_osc`
(1041 cases).

- **Setup (listing, `0x121CD0..0x121E15`, SIMD; scratch `I4 = 0xC22C4`).** Only oscillator 1's
  increment, `FIX(DM(-29, I2) DM(-32, rec) BY 31)` at `DM(-27, I2)`; the saw's gain on it at
  `DM(-22, I4)`. `v` from the shape word as `0x121E16`'s (2.2.41, the table `DM(0xC086A)`);
  `r = 0.5 v`; the saw's gain on `FLOAT inc r` at `DM(-20, I4)` (`g2`).
- **Oscillator 2.** Increment `FIX(CLIP(FLOAT inc r BY 0.5) BY 31)`, phases `DM(-21, I2)`
  advanced and stored; the sine core; `y = 0.5 s + 0.5`; `y^3` times the stored `g2`, plus
  `0.25 - 0.25 g2`: the window, stored to the output words `DM(-15..-9, I2)`.
- **Oscillator 1.** Phases `DM(-23, I2)` advanced and stored; the sine core; times the window,
  times `1.5 DM(-22, I4)` (`0x3FC00000`), stored to the output words. The DC blocker of `0x121F96`
  (2.2.42) on them. Then the mix, in place of the common one: per lane `l`, `x_m DM(-14 + m, rec) +
  x_l DM(-16 + l, rec)` (`R0 = S0` and the swaps bring the other lane's samples), times
  `DM(16 + l, rec)`, not stored in between.
- **Results.** 1041 of 1041 on the first run. Controls: the saw core on `wave37,default` and the
  shape word at 0 on `wave37,base=0.25` fail at pass 2496. A first capture traced `R6..R9`, as for
  the DC blocker routines; the routine's last write is the mix's `R0..R3`, and the capture was
  redone before the run. By a temporary edit:

| Spoil | Cases failed |
  |---|---|
  | no window | 40 |
  | window `y^2`, not `y^3` | 40 |
  | gain `1 g`, not `1.5 g` | 40 |
  | no DC blocker | 40 |
  | no clip at 0.5 | 0: survives, `inc r` stays under 0.5 in these cases |
  | the mix's sum stored before `out`, as the common mix | 0: survives, the sum keeps within 24 bits here |

### 2.2.57 Bank 0 wave 38: white noise, ported (ticket 59, 2026-12-10)

Goldens: `w2_osc.py`, wave 38's 34 pitch cases (no shape word to move); traced at `0x121B46`.
Port: `w2::Oscillator::Routine::WhiteNoise`, test `w2_osc` (1075 cases).

- **The routine (listing, `0x121AEF..0x121B46`, SIMD).** Four times: `R1 = DM(0xC2BC2)`, `R2 = R1`,
  `R2 <-> S1`, which leaves both lanes with the multiplier `0x0BB38435` (`DM(0xC2BC2)`) and the
  increment `0x3619636B` (`DM(0xC2BC3)`); `R0 = DM(0xC3A6A) * R1 (SSI) + R2`, stored back;
  `FLOAT R0 BY -31` to the output word `DM(I3, M2)`, `I3 = I2 - 15`. Then `0x121CD0`'s mix
  (2.2.56). Nothing of the channel is read but the record's mix and out words.
- **One state for the sixteen channels (run).** `DM(0xC3A6A..0xC3A6B)` read at the end of each
  pass: 1 and 2 until the routine first runs, then 64 LCG steps a pass (16 channels x 4), 60 on
  pass 2500, the key on's. `w2_osc.py` records the state channel 0's call finds: the end of the
  pass before, advanced 4 steps per other channel's call traced before channel 0's in the pass
  (none here: channel 0 runs first). The test seeds it each pass from the case; the control
  without the seed fails at pass 2496.
- **Results.** 1075 of 1075 on the first run. Controls: the saw core and the unseeded state on
  `wave38,default` fail at pass 2496. By a temporary edit:

| Spoil | Cases failed |
  |---|---|
  | Numerical Recipes' LCG (1664525, 1013904223) | 34 |
  | `FLOAT` unsigned | 34 |
  | lane 1 drawn on lane 0's state | 0: survives, the boot's mix words weigh lane 1's samples 0 (both output lanes carry lane 0's) |
  | the common mix in place of `0x121CD0`'s | 0: survives for the same reason; the listing, not the goldens, picks the mix |

### 2.2.58 Bank 0 wave 39: pink noise, ported (ticket 60, 2026-12-10)

Goldens: `w2_osc.py`, wave 39's 34 pitch cases; traced at `0x121C67`. Port:
`w2::Oscillator::Routine::PinkNoise`, test `w2_osc` (1109 cases).

- **The routine (listing, `0x121B47..0x121C67`, SIMD).** `I7 = DM(-21, I3) - 32` (`I3 = 0xC1234`
  for channel 0, `DM(0xC121F) = 0xC2902`: rows at `0xC28E2`). Four times: the counter `DM(5, I2)`
  plus 1, stored; a draw of wave 38's LCG; masks `0x3FF`, `0x1FF`, .., `1`: the first with
  `counter AND mask = 0` stores the draw (`FLOAT BY -31`) to row `DM(2 r, I7)` and sets `R4` to the
  mask, so no later test matches; the ten rows summed from 0 in order; a second draw added; times
  `0x3E4CCCCD` (0.2) to the output word. Eight draws a call. Then the DC blocker of `0x121F96`
  (2.2.42) and `0x121CD0`'s mix (2.2.56).
- **State (run).** The counter is cleared by the key on's routine (`0x1206DA`, `DM(5, I2) = 0`
  next to the DC blocker's state), the rows are not. Read at the end of passes 2495..2501: counter
  `0x26BC` before the key on, 0 at it, 4 after one call; row 9 refreshed at 2, row 8 at 4. The
  case records rows, counter and the DC blocker's `DM(0xC2682..0xC2685)` at the end of pass 2495;
  the test sets them before pass 2496, and seeds the LCG each pass as for wave 38 (8 steps per
  call before channel 0's).
- **Results.** 1109 of 1109 once the DC blocker's state was recorded too (without it, the 34
  cases failed at pass 2496: the blocker's state carries the unseeded passes). Controls: the saw
  core and the unseeded state on `wave39,default` fail at pass 2496. By a temporary edit:

| Spoil | Cases failed |
  |---|---|
  | rows never updated | 34 |
  | every matching row updated, no break | 34 |
  | no second draw | 34 |
  | scale 0.25, not 0.2 | 34 |
  | counter kept at key on | 34 |
  | no DC blocker | 34 |

### 2.2.59 Bank 0 waves 13..17: three saws, ported (ticket 61, 2026-12-11)

Goldens: `w2_osc.py`, wave 13's 34 pitch cases and six moving the control base, four cases for each
of waves 14..17; traced at `0x121883`, `DM(0xC26E2..0xC26F1)` recorded at the end of passes 2495
and 4499. Port: `w2::Oscillator::Routine::SawTrio`, test `w2_osc` (1167 cases, two added at review).

- **The edits (run).** From the edit run of 2.2.40, the core-1 words each edit writes that differ
  from the boot's: the routine word, `DM(0xC1D32..0xC1D34)` = 1 and (2, 0.1), (2, 0.5), (1.5, 0.1),
  (3, 0.1), (3, 0.5) for waves 13..17; ratios `DM(0xC1D8C..0xC1D8F)` = 1.0087, 0.99137 (twice);
  mix weights `DM(0xC1D9A..0xC1DA5)` (oscillator 1 at 1 or 0.9, 2 at 0.85, 3 at 0 or, for waves 14
  and 17, 1 on lane 1); out gain 0.17678 or 0.14434; the same for channels 1 and 2's records
  (`+0x32`, `+0x64`).
- **The routine (listing, `0x12176B..0x121883`, SIMD).** `I5 = DM(-32, I2)` = `0xC1DAA` (the
  record). Per lane: `f = pitch increment * DM(0xC1D8A + l)`; increments
  `m0 f`, `((DM(0xC1D8C + l) c) + 1 - c) m1 f`, `((DM(0xC1D8E + l) c) + 1 - c) m2 f`, `c` the shape
  word `DM(-7, I2)`, `m` `DM(-32..-30, I1)` (broadcast: both lanes read the same word), stored at
  `DM(-32, -28, -24, I4)`, `I4 = 0xC235C`. Three times: the saw's gain on the stored increment,
  stored; `0.5 / inc` by RECIPS and two Newton steps; the phases from `DM(DM(-22, I3) - 32 + 2o + l)`
  (`0xC26E2` for channel 0, not `0xC23AB`); each sample `copysign((1 - min(1, |p h|))^2, u) - u` (the
  saw core's correction, rising); weights `g DM(0xC1D9A + 4o + l)` and `g DM(0xC1D9C + 4o + l)`
  (the other lane's sample, this lane's `g`); added to the cleared output words, stored. Then
  times `DM(0xC1DBA + l)`.
- **Before the key on (run).** `I1 = DM(0xC122D)` is 0 until the first key on, so the multiples
  read 0: all increments 0, `RECIPS 0` infinite, `0.5 / inc` a NaN, and every output word
  `0xFFFFFFFF` (the processor's NaN, kept by `CLIP`); the phases hold.
- **The stack phases (run).** Their image values are `0x10000000, 0x42000000, 0x13000000, ...`,
  sixteen words for eight oscillators (`0x121884` and `0x1219B4` use them too); the key on does not
  touch them.
- **Results.** 1167 of 1167 (`wave16,note=108` and `wave13,ratio1` added at review, for the three spoils the first 1165 did not catch). Controls: the saw core on `wave13,default`, the shape word at 0 on
  `wave13,base=0.25` fail at pass 2496. By a temporary edit:

| Spoil | Cases failed |
  |---|---|
  | multiples read before the first key on | 56 |
  | no shape blend (`r m` for oscillators 2, 3) | 46 |
  | one 0.5 / inc (oscillator 1's) for all three | 53 |
  | stack phases from 0, not the image's | 56 |
  | falling saw (the saw core's sign) | 56 |
  | a NaN clipped to 1 | 56 |
  | a NaN stored as the host's, not all ones | 56 |
  | two saws, not three | 56 |
  | oscillator 1 without its ratio | 1 (`wave13,ratio1`; waves 13..17 leave `DM(0xC1D8A..0xC1D8B)` at 1, so it survived the first 1165 cases) |
  | the saw's gain on the pitch increment, not the oscillator's | 1 (`wave16,note=108`, oscillator 3 at 3 times the pitch past the knee 0.2304; it survived the first 1165 cases) |
  | the cross weight with the other lane's gain | 1 (`wave16,note=108`, the same reason) |

### 2.2.60 Bank 0 wave 18: eight detuned saws, ported (ticket 62, 2026-12-11)

Goldens: `w2_osc.py`, wave 18's 34 pitch cases and six moving the control base and one with uneven mix weights; traced at
`0x1219B3`, `DM(0xC26E2..0xC26F1)` recorded at the end of passes 2495 and 4499. Port:
`w2::Oscillator::Routine::SawEnsemble`, test `w2_osc` (1208 cases).

- **The edit (run).** Against the boot: the routine word; the ratios `DM(0xC1D8A..0xC1D99)` =
  `0x3F7F42FF, 0x3F805EC6, 0x3F811D26, 0x3F7DCAA0, ..., 0x3F85AAC3, 0x3F75257D` (0.9576 .. 1.0443,
  each oscillator's two lanes on either side of 1); every mix weight
  `DM(0xC1D9A..0xC1DB9)` = 0.70711; out gain `DM(0xC1DBA..0xC1DBB)` = 0.088388; channels 1 and 2 the
  same.
- **The routine (listing, `0x121884..0x1219B3`, SIMD).** `I4 = 0xC2368`, `I5 = DM(-32, I2) - 32`
  (the ratios). From the pitch increment `DM(-29, I2)`: the saw's gain, stored at `DM(-30, I4)`;
  `0.5 / inc` by RECIPS and two Newton steps, stored at `DM(-32, I4)`. Per lane, `c` the shape word
  `DM(-7, I2)`: `c' = c + 0x3D75C28F` (0.06), `q = (c'^2)^2`, `s = ((c' + q) + q) * 0x3EB33333`
  (0.35), `b = 1 - s`; eight increments `(r_i s + b) * inc`, stored at `DM(-28 + 2i, I4)` (the
  multiplies interleaved two by two, each rounded as written). Output words cleared. Eight times:
  `FIX` of the stored increment, the phases `DM(DM(-22, I3) - 32 + 2i + l)`, the rising saw of
  2.2.59 with the stored `0.5 / inc`; this lane's sample times `DM(0xC1D9A + 4i + l)` plus the other
  lane's times `DM(0xC1D9C + 4i + other)`, added to the word, stored. Then `out * g`
  (`DM(16, I5)` times the stored gain) times the sums: the sums still in `R0..R3` from the last
  iteration, not reloaded (`0x12176B` reloads them).
- **Results.** 1208 of 1208. A first port reading the stored last sum was one unit low in the last
  place in all 40 cases at pass 2496. Controls: the saw core and the shape word at 0 on
  `wave18,default` / `wave18,base=0.25` fail at pass 2495 (the stack phases). By a temporary edit:

| spoil | cases failing |
  |---|---|
  | no 0.06 offset on the shape word | 40 |
  | spread `c' + c'^4`, not `c' + 2 c'^4` | 40 |
  | `0.5 / inc` unstored | 40 |
  | no output gain | 40 |
  | seven saws, not eight | 40 |
  | the record's mix times the gain (0x12176B's) | 40 |
  | last sums stored and reloaded | 41 |
  | direct and cross weights swapped | 1 (`wave18,mix`) |

### 2.2.61 Bank 0 wave 40: seven detuned soft squares, ported (ticket 63, 2026-12-11)

Goldens: `w2_osc.py`, wave 40's 34 pitch cases, six moving the control base and one with uneven mix
weights (oscillator 7, the last the loop runs); traced at `0x121AEE`, the stack phases recorded as
in 2.2.60. Port: `w2::Oscillator::Routine::SquareEnsemble`, test `w2_osc` (1249 cases).

- **The edit (run).** Against the boot: the routine word `0xA21219B4`; the ratios, mix weights and
  output gain of wave 18 (2.2.60), channels 0..2.
- **The routine (listing, `0x1219B4..0x121AEE`, SIMD).** `0x121884` instruction for instruction up
  to the loop: gain stored at `DM(-30, I4)`, `0.5 / inc` at `DM(-32, I4)`, the spread
  `0.35 (c' + 2 c'^4)` and eight increments stored at `DM(-28 + 2i, I4)`, output words cleared.
  `LCNTR = 7`. Per oscillator: `FIX` of the stored increment, the phases stepped as `0x121884`'s
  (`p + inc`, `p + 2 inc`, then each `+ 2 inc`), the last stored; per step `d = |FLOAT p| - 0.5`,
  `e = 1 - CLIP 1 BY d * DM(-32, I4)`, sample `sign(d) - COPYSIGN(e^2, sign(d))` (`0x122515`'s
  soft pulse; the processor's CLIP keeps a NaN, the port's drops it, which no golden sees). Mix: this lane's sample times
  `DM(0xC1D9A + 4i + l)` plus the other lane's times `DM(0xC1D9C + 4i + other)`, added to the word,
  stored. Then `DM(16, I5) * DM(-30, I4)` times the sums still in `R0..R3`.
- **Results.** 1249 of 1249 at the first run. Control: the saw core on `wave40,default` fails at
  pass 2495 (the stack phases). By a temporary edit:

| spoil | cases failing |
  |---|---|
  | eight squares, not seven | 41 |
  | pulse at 0.25, not 0.5 | 41 |
  | no edge softening (width 1 in place of `0.5 / inc`) | 41 |
  | wave 18's rising saw in place of the soft square | 41 |
  | the CLIP dropping a NaN (the port's `softPulse`) | 0: before the first key on the output is all ones either way, so the port keeps `softPulse` |

### 2.2.62 The fast attack (TRANSIENT): its CC and a gain boost, ported (ticket 64, 2026-12-11)

- **The ARM path (run).** A note on, then CC 81 at 127, 0, 64, 63, 1, 0 (`w2_boot.py --midi`,
  2 M instructions apart, the seventh-pass recipe): `DM(0xC1B31)` written 1, 0, 1, 0 through
  message `0x17`, nothing for the last two. So CC 81 >= 64 writes 1, below 0, on a crossing only:
  `AmpEnvAtkFast 0xB0` (CC `0x51` in the default program's table). The 2.2.10 sweep had seen the
  word at CC 81 = 0 and, at 64 and 127, on another part's block (`0xC1BA9`, `0xC1BE5`: + `0x3C`
  per part).
- **The key on (listing `0x120620..0x120652`, run).** Besides the attack table (`0xC09AC` when
  the word is above 0, 2.2.9), the key on computes `a = float(attack word) + mod + 0.5` (CC / 128
  with mod 0), `x = (1 - clip(5 a, 0, 1))^2`, set to 0 when `DM(0xC1B31) <= 0`, and under the flag
  that guards the other key-on stores (R8 > 0) writes a count `5 x + 1` to `DM(0xC17BC)`, the boost
  `1.5 x + 1` to `DM(0xC17BE)` and a cap, the same value, to `DM(0xC17C2)`; with the fast attack
  it also writes the count's step, -0.015 (`0xBC75C28F`), to `DM(0xC17C0)`. Every value is exact
  in float32.
- **The gain (listing `0x12675E..0x126764`, run).** The gain `DM(0xC1794)` is the level clipped to
  1 times the boost `DM(0xC17BE)` times `DM(0xC16E0)` (1 in every golden); 2.2.6 had read the two
  factors as 1. Then, in the same pass (`0x12677C..0x1267BC`), the count steps by its step,
  floored at 1 (`MAX` with F0 = 1), and the boost becomes min(count, cap). So the gain at a pass
  uses the boost the previous pass left (a trace at `0x126761`: R9 = 2.5 at pass 2501).
- **What it does.** Attack CC 0: the gain is 2.5 times the level for 234 passes, then the boost
  ramps to 1 over 100 passes (the count from 6 down to 2.5, then under the cap). CC 16: 1.21 for
  33 passes. CC 26 and up: `5 a >= 1`, no boost. The attack itself: in the fast table CC 0..25
  all take CC 0's step (0.0922 a pass, 1 in 11 passes), and above it is faster than the normal
  table. Without the fast
  attack the boost is 1 (count 1, cap 1) and the gain is the level clipped, as before.
- **Goldens (run).** `w2_env.py` pokes `DM(0xC1B31)` = 1: `fast=1` for each envelope, and
  `fast=1,attack=` 0, 16, ..., 127 for the amp. `env-amp.json` 55 cases, `env-2.json` 58,
  `env-3.json` 72; the old cases recaptured unchanged. The second and third envelopes' level and
  output with the fast attack equal their `default` case.
- **Port.** `w2::AdsrEnv` (`source/synth/w2_env.h`): `noteOn` arms the count, cap and boost from
  `AdsrSettings::fastAttack` and the attack, `step` multiplies the gain by the boost and then
  steps it. ctest `w2_env`: 55 / 58 / 72 of 55 / 58 / 72. Before the boost, 3 amp cases failed
  (`fast=1`, attack 0 and 16). Seven spoils fail 3 to 38 amp cases each (ticket 64).
- **Open.** No plugin control: `analog_voice.h` never sets `fastAttack`. `SmpFastAtk 0xE8` (SKIP
  ATK) is a different word, through message 5 (2.2.26): the key-on start flags, 2.2.64.

### 2.2.63 Wheel directions, targets, gate divider: the ARM ids (ticket 65, 2026-12-11)

- **Method (run).** Each id carried by CC 12 (`--set-midi 0xc008d9c0:0x8001f600=ID/0x58`, as
  2.2.25), after a note on, with and without the mod amounts set (CC 38, 80, 78, 109, 59, 63, 36
  at 100); the core-1 words each event writes. Control: `0xAD` carried the same way writes its
  132-word rebuild at each edit.
- **`OscWhlDir 0xAE`, `FltWhlDir 0xC2`, `LFOWhlDir 0x9F` (run).** At 0 the mod wheel writes
  nothing. At 1 the wheel moves one knob's word, and setting 0 again rewrites the knob's own:
  the oscillator shape word `DM(0xC1CF0)` (CC 38) becomes `k + (w / 128) (0.5 - k)` (k the knob's
  word, w the wheel; knob 100 and 0, wheel 0, 16, ..., 127: 20 values within 1e-6); the cutoff
  base `DM(0xC1CEB)` (CC 59) rises with the wheel, `0x30000000` to `0x50A43300` at knob 100,
  `0xCC000000` to `0x50503300` at knob 0; CC 78's LFO amount, in `DM(0xC1CED)` at CC 109 = 100,
  goes from `0x3264C980` to `0x3FE4C980` at wheel 127.
- **One law for all three (run, listing).** A direction at 1 moves its knob's value from k toward
  127 by the wheel: `x = (k << 16) + w ((127 - k) << 16) / 128` (16.16; watched at the filter's
  input `[obj + 0x84]`: `0xFE000` at k = 0, w = 16, `0x7E0200` at w = 127), then the knob's own
  encoding of x:
  - osc shape `DM(0xC1CF0)`: `x * float32(1 / 127) - 0.5` in float32, bit for bit (27 words of
    `wheel.json`, ticket 66);
  - cutoff base `DM(0xC1CEB)` (listing `0xC01188D8`): the table `0xC01D3024` (`(i - 52) << 24`
    up to index 117, then 1.7 a step to `0x52000000` at 127) at `x >> 16`, plus `(T[i+1] - T[i]) *
    ((x >> 8) & 0xFF) >> 8` in a 32-bit multiply that wraps (so k = 0, w = 16 gives `0xDAE00000`,
    1/8 under the knob's index 15, not 7/8 over it), then through float32 and back twice (`+ 0`
    modulation terms `[obj + 0x100]`, `[obj + 0x104]` times `[obj + 0x8C]`, 0 here): 30 of 30
    words at knob 0, 40, 100, 127. Without the wrap 9 of the 18 traced at knob 0 and 100 differ,
    with `x = k + w` 16 of 18;
  - CC 78's LFO amount (`0x1E` / `0x20` / `0x21`): `x * float32(1 / 127)` in float32, then
    `* 2^30` into `DM(0xC1CED)` at CC 109 = 100 and 127, or `* 0.5` as a float into `DM(0xC1CF2)`
    at CC 109 = 50; CC 109 = 0 leaves both 0. 17 + 8 of 17 + 8 (`x * f32(2^30 / 127)` fits as
    well; `x / 127` in one rounding misses 1). CC 109 reads as the LFO's destination, from four
    values only.
- **How they combine (listing `0xC00B88EC..0xC00B8DF0`).** The case reads `0x54`, `0x6B`, `0x69`,
  `0xC2`, `0xAE`, `0x9F` through `0xC008A874`. Mask: filter 1, osc 2, LFO 4. Mode =
  `0xC01D3430[mask]` = {0, 1, 2, 4, 3, 1, 3, 4}; mode 0 clears three flags (bytes `+0x10` of
  `[obj + 0xA0]`, `[+0xA4]`, `[+0xA8]`), modes 1..4 set them from `0xC01D3834` / `0xC01D3830` and
  `(mode & 1) ^ 1`: filter alone, osc alone, LFO alone, osc and filter. LFO with filter keeps the
  filter, LFO with osc the LFO.
- **Targets (listing, run).** `LFOTarget 0x69` (4) and `FltTarget 0x6B` (1) form a second mask;
  when it meets the directions and the part is in `SlotGroup 0x54` (`SlotGroup & (1 << [obj +
  0x58])`), the directions are cut to the targets plus osc. A slot-group rule (parts: out of
  scope). With one part none of `0x69`..`0x6C` writes a DSP word.
- **`WheelDirect 0x83` (0..4), `GateSeqDivider 0x96` (0..8) (run).** No DSP word at any value,
  mod amounts set or not. The divider needs the gate sequencer running (arpeggiator on); not run.

### 2.2.64 SKIP ATK (SmpFastAtk 0xE8) and the key-on start flags, ported (ticket 67, 2026-12-11)

- **The edit (listing).** `0xC00B8508`, the `0xE8` handler, reads kOscBank (`0xA7`) and SKIP ATK
  through the getter `0xC008A874` and sends module message 5 (`0xC0139DF8`) with `0x10000` when
  the bank is 4 and SKIP ATK is 1, else 0. Message 5 (`0xC000BDEC`) stores the rounded value at
  `[module + 0x118]` and `value == 1` at `[module + 0x10]`, then goes to the deferred setter
  `0xC01185FC`. A bank edit sends message 5 as well (2.2.26); a wave edit does not.
- **Carried edit (run).** `w2_boot.py --set-midi 0xc008d9c0:0x8001f600=0xe8/0x5a`: CC 14 = SKIP
  ATK, raw, with CC 13 = kOscBank and CC 12 = kOscWave (2.2.25). In bank 4, SKIP ATK 1, 0, 1
  write 121 core-1 words each; against each other they differ in the routine word's count and in
  `DM(0xC20BA)` / `DM(0xC20BB)`: 0 with SKIP ATK, 1 without. Those are the key-on start flags of
  2.2.9 (the boot writes them 0, 2.2.10; a panel edit writes them, 2.2.27).
- **The flags at a commit (listing `0xC012250C..0xC0122598`, run).** The oscillator commit writes
  both flags from the module's built type `[fp + 0x98]`: type 0 gives 1 (`0xC0123724`); type `0x31`
  (49, banks 3 / 4) gives `[fp + 0xB4] == 0`, the SKIP ATK field; type `0x2D` takes its own path
  (`0xC0123780`); every other type gives 0. `w2_skip.py` holds it in three cases, 37 events
  (`skip.json`): SKIP ATK toggled in bank 4, then a wave edit (the field stays), bank 0 at wave 5
  (type 5: 0), back to 4 (0), bank 3 (message 5 with 0: 1), 4 again (0); SKIP ATK set in bank 0
  (type 0: 1), banks 1, 2 (0), 3 (1), 4 (0); bank 1 at waves 0, 64, 127 (variants 0 and 1: 0) and
  bank 0 at waves 127 (clamped to 60), 5, 0, 1, 2, 38, 60, 0 (1 for wave 0 only). An unchanged value writes nothing.
- **What the flags do (oracle, run).** `w2_env.py` with `DM(0xC20BA)` (amp) or `DM(0xC20BB)`
  (second envelope) = 1 before pass 0: at attack CC 0 the key on sets the amp level to 0.9
  (`0x3F666666`) and the second envelope's to 1, the step of the next pass going on from there;
  at attack 16 and 64 the levels equal the flag-0 cases word for word.
- **Port.** `RoutineWords::keyOnStartFlag(type, field)` and `RoutineWords::skipField(bank, skip)`
  (`source/synth/w2_routine.h`); `AdsrSettings::startFlag`, applied in `AdsrEnv::noteOn` after the
  step of the key on's pass (`source/synth/w2_env.h`). ctest `w2_skip`: 37 of 37 events against a
  model of the stored bank, wave and SKIP ATK; negative controls fail (the flag as SKIP ATK in bank
  4 alone: 15 events; the field as SKIP ATK alone: 2). ctest `w2_env` holds the start flag cases.
- **Open.** The plugin never sets the flag (bank 0 wave 0 sets it on the Wave 2: a sine with attack
  0 starts at 0.9 there, at 0 in the plugin); type `0x2D` variants 2..4; the listing's start 0
  over a live level (a steal).

### 2.2.65 WheelDirect, GateSeqDivider, ArpTarget, AmpEnvTarget: no voice effect (ticket 69, 2026-12-11)

- **No edit case (listing).** The synth Glue dispatcher `0xC00B8298` has none for `0x83`, `0x96`
  (jump table `0xC00B82F0` default `0xC00B8498`), `0x6A` or `0x6C` (under `0x81` only `0x53`, `0x55`).
- **Getter reads (listing, run).** The only immediate getter call among the four is `0x6A` at
  `0xC00B8A70` (ArpClkEnable case). Every getter call traced (`w2_boot.py --show 0xC008A874`; boot,
  note on, wheel, the id carried by CC 12 at several values): 2072 to 2081 calls a run; `0x83`,
  `0x96`, `0x6C` never read; `0x6A` at `0xC00B8A70` only, once more per edit of it.
- **`ArpTarget 0x6A`.** With `ArpTarget == 1` and the part in `SlotGroup 0x54`, sets bit
  `1 << part` of the arpeggiator mask `[[0xC0413964] + 0x5C]`; its readers `0xC014C8B8..0xC014CADC`
  test bits 1..3 to give parts 1..3 the clock list of a lower part; part 0 tests none. One part:
  no effect.
- **`AmpEnvTarget 0x6C`.** Only passed to `0xC00A2B14`, which appends (object, id) to a list (panel
  page lists, with `0x65..0x6E` and with `0xB1..0xB5`).
- **Reads that bypass the getter:** none of `0x83`, `0x96`, `0x6C` (2.2.66, 2.2.67).

### 2.2.66 GateSeqDivider with the arpeggiator running: no arp effect (ticket 70, 2026-12-11)

- **Run.** `w2_boot.py`, arpeggiator on (CC `0x4A` = 127, CC `0x49` = 127, CC `0x4D` = 127), a note
  on, then CC 12 carrying `0x96` = 0 or 8; 950 M instructions. Traced the getter, the record
  player `0xC014BE68`, the arp listener `0xC00BDA24`, the voice note-on `0xC0131CD4`, the compiler
  `0xC014CB84`, the rate update `0xC00B61E8`. Both runs: 190 player calls, 199 listener events,
  120 arp note-ons, 17 compiles; histograms of (routine, r1, lr) identical; `0x96` never read
  through the getter. Positive control, CC 12 carrying `0x92` = 0: 95 note-ons.
- **Listing.** `0x96` is written through the value setter `0xC009BF64` beside `0x95`, `0x97..0x99`
  (`0xC00CB0A0`, `0xC00CC850`) and read inline at `0xC00C45F8`, `0xC00C8D24`, `0xC00C926C` from a
  table of `0x1C`-byte slots per id (`[[obj - 0x44]] + 0x1000 + 0x68`), in the "Arp/Gate Pattern"
  copy and paste routines. The divider travels with a copied pattern; the arpeggiator does not
  read it.
- **Open.** None for the divider; the inline path for `0x83` and `0x6C`: 2.2.67.

### 2.2.67 WheelDirect and AmpEnvTarget: no read outside the getter either (ticket 71, 2026-12-11)

- **Table.** The getter's virtual read `0xC0088754` loads `[[obj - 0x14]] + id * 0x1C`; run:
  object `0xC1834364`, table `[[0xC1834350]]` = `0xC1836AF0`. The inline reads of 2.2.66 use the
  same stride.
- **Listing.** Every inline read of the form `ldr X, [Y, #-0x44]; ldr X, [X]; (add X, #imm)*; ldr
  [X, #off]`: 23 ids, `0x95..0x99` among them, neither `0x83` nor `0x6C`; 16 register-indexed
  sites unresolved.
- **Run.** A read watch on the slots, arpeggiator on, note, wheel, CC 12 carrying `0x83` (1, 2, 4,
  0) or `0x6C` (1, 0, 1), 700 M instructions: controls `0x58`, `0x8C`, `0x92` read 10, 11, 13
  times; `0x83`, `0x6C`, `0x96` read 0 times. Known bad: the table one load short read no slot,
  controls included.
- **Open.** Reads before the table pointer is set (boot); copies of the value outside the table.

### 2.2.68 The key-on start flag in the plugin (ticket 72, 2026-12-11)

- **Mapping (the user's choice).** The plugin plays no Wave 2 oscillator. SAMPLES stands for the
  sample banks: the flag is `keyOnStartFlag(oscType(4, 0), skipField(4, SKIP ATK))`, set unless
  the per-layer host toggle `synth.<l>.skipatk`; ANALOG never sets it (the firmware's type 0, bank
  0 wave 0, has no plugin counterpart).
- **Effect.** On the Wave 2's ADSR only (SUSTAIN set): at attack 0 the amp starts at 0.9, the
  filter envelope at 1 (`AdsrSettings::startFlag`, 2.2.64). Defaults and imports unchanged.
- **Tests.** `analog_section`: 0 of 1200 levels off against `w2::AdsrEnv`; `panel_audio`: SKIP
  ATK moves a SAMPLES render, the head louder without it, ANALOG unchanged sample for sample.

### 2.2.69 The sample filter: words, key-on cutoff, routine, input door (ticket 73, 2026-12-11)

- **ARM words (run, `smpflt73.py`, `smpflt73b.py`: each id on CC 14, parameter `0x5A`
  rewritten; enable on CC 12, `0x58` rewritten).** Channel 0:
  - `SmpFltEnable 0xC3` / `SmpFltType 0xC4` write `DM(0xC1B35)`: -1 while Enable is 0, else the
    type (0, 1; 2 clamps to 1). Bank 0 writes it too.
  - `SmpFltFreq 0xC5` writes `DM(0xC1B37)` = `(v - 64) << 24`.
  - `SmpFltKbdTrk 0xC6` writes `DM(0xC1B36)` = `-k / 3` for k = 0..3 (`0`, `0xD5555555`,
    `0xAAAAAAAA`, `0x80000000`); 4 and 5 write nothing.
  - `SmpFltVelAmt 0xC7` writes `DM(0xC1C27)` = `v << 24`.
- **Message `0x51` (listing).** The type edit (`0xC00B8578`) posts 0 when Enable is 0, else
  `0x10000` or `0x20000` (type 0, else 1). Case `0xC000A7C8` maps value >> 16 through
  `0xC01A9F68` = {-1, 0, 1} and writes `DM(0xC1B35 + 0x3C * slot)` on cores 0 and 1. The
  slot is `obj + 0x220` (0..3), through `0xC01A9F74` = `0xC1B35`, `0xC1B71`, `0xC1BAD`, `0xC1BE9`.
  How the Enable edit reaches it is not read: the jump table sends `0xC3` to its default.
- **Key-on cutoff (listing `0x1204B9..0x1204D8`, trace).** With `I4` = `0xC1B2A + 0x3C ch` and
  `I5` = `0xC1C1A + 0x3C ch` (set at `0x120332..0x12035D`), the key on computes
  `c = clip(Freq + vel * VelAmt - KbdTrk * (0x18000000 + (note - 60) << 24), ±0x40000000)`, where:
  - vel is key word bits 8..14 shifted to the top (`R10`);
  - `(note - 60) << 24` is `R4`, from key word byte 2;
  - products are 1.31 and round toward minus infinity (`0xD5555555 * 0x18000000` =
    `0xF7FFFFFF`).
  The tracking pivot is MIDI 36. `c` goes to `DM(-30, I7)` and the type `DM(11, I4)` to
  `DM(-32, I7)`, `I7` = `DM(-18, I3)`, the voice block. Swaps keep both SIMD lanes equal to the
  R lane. Traced:
  - Freq `0x20000000`, KbdTrk 1, VelAmt 64, note 60, vel `0x70`: `0x60000001`, clipped to
    `0x40000000`;
  - Freq 0, KbdTrk 3, VelAmt 127, note 72, vel `0x1B`: `0xFECA0000`.
  Both equal the model to the bit.
- **Routine (listing `0x1245E4..0x1246FF`, read watch).** The tail of the sample voice routine
  `0x1243A9` (16 calls per pass in bank 4, with the main filter `0x124D66` after it).
  - `--rwatch 0xE2DA2:4` with the ARM's bank-4 words replayed sees the cutoff read at `0x1245E9`
    and the type at `0x124615`. In bank 0 (the boot's program) neither is read.
  - The cutoff's top byte (signed) indexes `0xC1092` and `0xC1113` and its low 24 bits
    interpolate them, into `DM(-26, I4)` and `DM(-24, I4)` with 1.0 at `DM(-28, I4)`.
  - Per sample, on both lanes, two cascaded state-variable stages:
    - band' = band + f high, low' = low + f band, high = in - low - q band;
    - each takes its input averaged with the previous one and outputs its averaged low;
    - band is clipped by `DM(-28, I5)`;
    - type >= 0 writes stage 1's output over the voice's sample words, type > 0 stage 2's.
  - The type semantics are listing only.
- **Input door (run).** The routine starts from 4 float words per voice per pass at
  `DM(0xC0100 + 4 v)` (pointer `DM(0xC0205)`; it writes a word per voice at `DM(0xC0000 + 4 v)`,
  pointer `DM(0xC0204)`). Nothing on the DSP writes them. Fed before each pass by message lines
  (`feed73.py`), a 0.5 step reaches `0x1243E0` (`0x3F000000` in both lanes, 351 voice-passes)
  and the filter's input `0x124619` through the voice's interpolator (`DO` at `0x1243FB`, PM
  `0x96005`): `0x3F13784D`, `0x3F00BC06`, ..., `0x3EFFFFED`. Without the feed the input is 0 at
  every pass. The blank sample flash therefore does not block goldens for this filter.
- **Open.** The port and its goldens (type semantics, the tables), the interpolator, the rate word
  at `DM(0xC0000 + 4 v)`.

### 2.2.70 The sample filter, ported (ticket 74, 2026-12-12)

`w2::SampleFilter` (`source/synth/w2_sample_filter.h`), held by `tests/w2_sample_filter_test.cpp`
to two goldens:

- **`smpflt-words.json` (run, `tools/wave2/w2_smpflt_words.py`).** 61 MIDI events over the five
  ids, as in 2.2.69. New: KbdTrk 4 and 5 write nothing and leave the value (2 then 5 writes
  nothing), and an edit that leaves the value unchanged writes no word (3, 4, 5, 3 writes once). Type 2 is kept as 2 by the edit and clamped to 1 only
  in the word.
- **`smpflt.json` (run, `tools/wave2/w2_smpflt.py`).** The oracle with the ARM's bank-4 words
  (`bank4-core1-words.txt`, from `w2_smpflt_words.py --bank-words`), the four filter words at
  pass 200, voice 0's buffer `DM(0xC0100..3)` fed from pass 250 (noise, loud noise, a step) and
  the key on at 300. Voice 0 (`I2` = `0xC23C2`) filters `DM(0xC23B3..0xC23BA)` in place; a trace
  at `0x1245E4` and one at `0x12471B` give its input and output every pass (the gain and lane mix
  at `0x12471B..0x12474B` and the channel filter `0x124D66` rewrite the words later in the pass).
  - The voice routine skips voice 0 on the key on's pass; before the key on it runs with the
    boot's type -1: the samples pass unchanged and the states run.
  - The key on zeroes the six states (`0x1204AB..0x1204B7`), as the end-of-pass block shows.
  - Key on, beyond 2.2.69's model: the velocity word is `0x7FFFFFFF` for 127 (`0x120315`:
    `IF EQ R10 = 0x7FFFFFFF`), and the two additions saturate (Freq 127, VelAmt 127, velocity 127
    clips to `+0x40000000`).
  - The tables: one block `DM(0xC1052..+0x103)`, c1 at index -64..65 around `0xC1092` and c2
    around `0xC1113`, sharing one word; its first 128 words are the end of the channel filter's
    damping table. The clip word `DM(0xC2BC8)` is 1.0 in both lanes.
  - The per-sample stage is the channel filter's (2.2.15), with c1 and c2 from the tables, the
    input times 1.0 (`DM(-28, I4)`), no reciprocal square root.
- **Result.** 18 of 18 cases equal word for word (28656 sample words, the voice block after the
  key on's pass and the next, 259 table words). Negative controls fail: lanes swapped, states
  kept at the key on, note an octave up, type without Enable.
- **Oracle note.** sharc-org prints a pass's `--trace` lines after its `pass N:` line.
- **Open.** The interpolator and gain before the filter, the gain and lane mix after it, an edit
  during a held note (listing: the cutoff is computed at the key on only). The plugin plays it
  on its SAMPLES voice since ticket 75.

### 2.2.71 Sample vibrato and loop fluctuation: gate, words, source (ticket 76, 2026-12-12)

The 32 ids `0xC8..0xE7` (all 0..127, default 0, no CC, no panel control).

- **Gate (listing `0xC00B86D0..0xC00B86E8`).** The ARM's block runs only when `kOscBank` (`0xA7`)
  is 3 or 4 and `SmpVibState` (`0xC9`) is non-zero; otherwise it posts message `0x32` = 0.
- **Posts (listing `0xC00B90B8..0xC00B9514`).** `0x32` = `0x10000`, `0x44` = `0x7F0000`, then
  each id's value `<< 16`: `0xCA..0xCD` to `0x3C..0x3F`, `0xCE` to `0x36`, `0xCF..0xD2` to
  `0x38..0x3B`, `0xD3..0xD6` to `0x40..0x43`, `0xD8` to `0x37`, `0xD9` to `0x45`, `0xDA..0xDF`
  to `0x46..0x4B`, `0xE1..0xE5` to `0x4C..0x50`. Not posted there: `0xC8`, `0xD7`, `0xE0`,
  `0xE6`, `0xE7`.
- **Rate (listing `0xC00B8738..0xC00B87AC`, `0xC00B9588..0xC00B95B8`).** Message `0x33` carries
  `kVibratoRate` (`0x88`), or, in bank 3 or 4 with `SmpVibState` and `SmpVibRate` (`0xD7`) both
  non-zero, `20 + 40 (rate - 1) / 126` (the constant `0x82082083` is the division by 126).
- **Words (run, `tools/wave2/w2_smpvib_words.py`; `data/wave2/smpvib-off.json`,
  `data/wave2/smpvib.json`).** Bank 4, each id on CC 14 at 0, 1, 64, 127, 0.
  - Without `SmpVibState`: ids `0xC9..0xDF` write `DM(0xC1B32)` = `0x02000000`, `DM(0xC1B33)`,
    `DM(0xC20BC)`, `DM(0xC20C0)` = 0 on every event; `0xC8`, `0xE0..0xE7` write nothing;
    `SmpVibState` = 1 writes `0x0002000A` to `DM(0xE2F02..0xE2F82)`.
  - With `SmpVibState` = 1 on CC 12 first: `0xCA..0xD6` rewrite the 129-word table
    `DM(0xC3864..0xC38E4)`, zero but for `FltModEnable` = 1 (`0xFFDF0000` at index 0,
    `0xBD830000` at 112, `0x7B820000` at 128); `0xD8` writes `DM(0xC20C0)` = `v << 23`; `0xD9`
    writes `DM(0xC20C1..C4)` one-hot 1.0 (1: the second word, the closing 0: the third, 64 and
    127: none); `0xDA..0xDF` and `0xE0..0xE7` write nothing.
- **Source (corpus, `tools/wave2/nsmp_sty.py`).** The ARM lists the sections it accepts with
  their versions at `0xC0009AF8..0xC0009BD8` (copy at `0xC00115B0`): `NSMP`, `hdr`, `map`
  9..15, `stk` 8..11, `par`, `sty` 5..11, `cat`, `meta`. All 816 sample files of
  `content/samples` carry `sty`: the 233 `.nsmp3` version 7, 24 bytes (86 distinct), the 583
  `.nsmp4` version 17, 92 or 108 bytes (405 distinct), the latter with byte triplets of equal
  distributions (14..16, 18..20, 22..24, 79..81, 82..84, 85..87), as three key points per amount
  would be. INFERRED: the sample carries these settings and the ARM loads them into the ids.
  **Refuted for `.nsmp3` by 2.2.72**: `sty` 7 holds no triplet, and the Wave 2 reads no `sty` 17.
- **Display.** A four-entry list "Normal", "Skip Attack", "Raw", "Raw + Skip Atk"
  (`0xC00FF024..0xC00FF050`): a "Raw" state beside SKIP ATK, its parameter not read.
- **Open.** What feeds the ids, the DSP routine behind the table and messages `0x32..0x50`, the
  silent resonator and loop fluctuation ids.

### 2.2.72 The `sty` parser (ticket 77, 2026-12-12)

- **Parser (listing `0xC012EFC0..0xC012F520`).** Inside the sample file reader `0xC012CED0`,
  `0xC012A90C(stream, 0x00737479, 7, 11)` finds `sty` 7..11. 24 bytes are then read in turn
  (0..22 `ldrb`, 23 `ldrsb` then `& 0xFF`) into the words `0xC042BA18 + 0xF8 + 4 i`. Other
  versions skip to the next section.
- **Record (listing `0xC012D07C..0xC012D088`).** `0xC017BF44(record + 0xF8, 0xC042BB10, 0x60)`
  copies the 24 words into the sample record under construction, between the `hdr` / `map` words
  and the `+0x158` word.
- **Contents (corpus, `tools/wave2/nsmp_sty.py`).** In the 233 `.nsmp3` (`sty` 7) the bytes follow
  the instrument family: byte 0 = 3 on brass and wind, bytes 1, 2 = 0x53, 0 on basses and a few
  keyboards, byte 19 = 0x40 everywhere, 12 bytes always 0. No three adjacent bytes vary together.
  They read as per-sample default settings. So 2.2.71's inference fails for the format the Wave 2
  reads; its triplets are `.nsmp4` (`sty` 17) only.
- **Open.** The consumer of the record's `+0xF8..+0x154` (no id table, no run of loads found; a run
  needs a sample in the emulated flash), and what feeds `0xC8..0xE7`.

### 2.2.73 The sample stream door (ticket 78, 2026-12-12)

Run with `tools/wave2/w2_stream.py` (`data/wave2/stream.json`), listing of `0x1243A9..0x124446`
and `0x1254F4..0x125511`.

- **Exchange blocks.** The mailbox handler points `DM(0xC0204)` / `DM(0xC0205)` at `0xC0000` /
  `0xC0100`, or `0xB7000` / `0xB7100` when `DM(0xC3A69)` is not `0x28300400`. In the oracle the
  first pair is used.
- **Request.** Per voice per pass, `DM(DM(0xC0204) + v)` = `2 (s + s m)`, s = `FIX(DM(-29, I2) *
  DM(-32, I4)) BY 31` (kept at `DM(-27, I2)`), m = `DM(-26, I6)` (0 here). It is the note's
  frequency over F in 0.32: notes 36..84 give `0x0062C2EE`, `0x00C585DC`, `0x018B0B8C`,
  `0x03161740`, `0x062C2E58`, i.e. F = 43402.29 .. 43402.37 Hz. `request >> 18` is added to the
  voice's `DM(-18, I7)`.
- **Input.** `DM(DM(0xC0205) + 4 v + 0..3)` (clipped to +-3.0 at `0x1243E5` and `0x1243E8`): lane x at two consecutive
  stream frames (words 0, 1), lane y the same (words 2, 3). Each is stored twice, then a fixed
  three-stage loop (PM coefficients from `0x96005`, the wave table routine's five words: 2.2.78) upsamples x2
  into the voice's 4 frames per pass; ported as `w2::Interpolator` (ticket 91). Its impulse
  response, the same at notes 36, 60, 84, starts 0.0251, 0.1759, 0.5147, 0.7889, 0.6123, 0.1061,
  -0.1848, -0.1000, and each phase sums to 1.0.
- **So** the sample stream gives 2 frames per pass, the voice 4. CORRECTED by 2.2.79: the stream
  runs at F and the voice at 2F (this section first read F / 2 and F, assuming a request per output
  frame).
  No feed, no input: every filter-entry word stays 0 (seen).
- **Open.** The modulation word, the second block, the out block's words from `+0x50`.

### 2.2.74 The key word (ticket 79, 2026-12-13)

Runs with `tools/wave2/w2_keyword.py` (`data/wave2/keyword.json`); listing of the writer
`0xC0121B38` (called from `0xC0125894`, `0xC0125C18`, `0xC0125D38`), which stores the word at
`0xC0121C78` (slots 32 and up) or `0xC0121CD4` (`DM(0xC222C + slot)`, port `0x6200401C`).

- **Layout (listing).** From the note record r: bits 16..23 = `(r[+8] >> 16) + 4`; bits 8..14 =
  `r[+0x38] & 0x7F`; bit 15 = `r[+0x34] != 1`; bits 24..25 = 2 when `r[+0x4C] < 2`, plus 1 when
  `r[+0x4C]` is 0 or 2; bit 27 = `r[+0x50] == 0`; bits 28..29 = `r[+0] & 3`; ORed in, the
  caller's third argument, replaced by `0x60` when it is 1. A word equal to the slot's previous one has bit 8 flipped
  (`0xC0121C40`). Note on in these runs: `0x0B` in byte 3, bits 28..29 and bit 15 at 0.
- **Note (run).** Byte 2 is the played note from 60, signed, for notes 21..108 (`0xD9` .. `0x30`).
  A note off writes `0x08` in byte 3 and keeps byte 2 and the note on's velocity bits.
- **OCTAVE SHIFT and transposes are in the word (run).** Each carried on CC 12 / CC 14 with its v7
  id rewritten, then note 60:
  - `Syn_kOctaveShift` (`0x80`): raw 0, 1, 2 give byte 2 = 0, 12, 24; raw 3, 64 and 124 .. 127
    give 24.
  - `Com_kOctShiftGlobal` (`0x4F`, Enable `0x50` at 1): the same. With Enable then at 0 the next
    note still has 24 (not explained).
  - `Com_kTransposeValue` (`0x61`, Enable `0x60` at 1): raw 0, 1, 6 give 0, 1, 6; raw 7, 12, 64,
    116, 121, 122, 127 give 6. Enable at 0: the next note has 0.
  - `Sys_kTransposeGlobal` (`0x36`): the same values, the same bytes.
  The negative side is not reached: a CC carries raw 0..127 and the ids clamp it from 0 up.
- **Velocity is a curve (run).** Note 60 at velocities 1..127: bits 8..14 run 0, 0, 0, 0, 1 ..
  58 at 64, 112 at 100, 127 from 117. It is not the Stage 4 key byte (`adr.h keyByteOf`: 32 at
  64, 98 at 100). No run of these 127 values is in the CODE or SRAM image as bytes, halfwords
  or words; where the ARM computes them is not traced. Transcribed as `w2::keyWordVelocity`
  (`source/synth/w2_sample_filter.h`).
- **Plugin.** The sample filter now takes the key with OCTAVE SHIFT's octaves and the curve of the
  velocity (`analog_section.h` startStroke); `tests/samples_section_test.cpp` holds it at OCTAVE
  0 and +1 and shows the played key and the MIDI velocity in its reference both differing. On
  the user's choice (2026-12-13) SAMPLES also takes the curve as its envelopes' key byte, in
  place of the Stage 4's `keyByteOf`; ANALOG keeps the Stage 4's.
- **Open.** Who fills `r[+0x38]` from the MIDI velocity; the global octave Enable at 0 keeping its
  shift; the negative octaves and transposes; whether bits 28..29 are the pan lane (section 4).

### 2.2.75 The sample vibrato routine (ticket 82, 2026-12-13)

ARM words from `tools/wave2/w2_smpvib_words.py --vib-words` (`data/wave2/smpvib-core1-words.txt`),
oracle runs with `tools/wave2/w2_smpvib.py` (`data/wave2/smpvib-oracle.json`), listing of
`0x12444C..0x1245E2` (`sharc-disasm`, byte offset = 2 x address).

- **Where the words sit (listing + SRAM).** The channel record `0xC1D52 + 0x16 ch` (`DM(-7, I3)`,
  `I1` of 2.2.30) holds at -15, -14, -13 the pointers `0xE2376`, `0xC38A4`, `0xE2F42` for
  channel 0 (`0xC3925`, `0xE2FC3` for channel 1, +0x81 per channel). So ticket 76's 129-word table
  `DM(0xC3864..0xC38E4)` is channel 0's per-note table around its centre `0xC38A4`, and the 129
  words `0x0002000A` at `DM(0xE2F02..0xE2F82)` are a second per-note table of channel 0. The
  record `0xC20CA + 0x20 ch` (`DM(2, I3)`) holds `DM(0xC20BC)` at -14 and `DM(0xC20BD)` at -13.
- **The reading routine (listing).** A block of the sample voice routine `0x1243A9`, after the
  interpolator and before the sample filter (2.2.69), runs on every pass for every sample voice;
  no branch skips it:
  - `0x124463..0x124473`: `I4` = the per-note table; a linear congruential noise in
    `DM(0xC3A6A)` (multiplier and increment from `DM(0xC2BC2)`).
  - `0x124476..0x1244B1`: after a hold count (`DM(-18)` up to `DM(-30)` of `DM(-19, I3)`), the
    noise through a two-state recursive filter, clipped to +-1, scaled twice into the voice block `DM(4)`,
    `DM(6)` of `DM(-20, I3)`: a random drift (the loop fluctuation, INFERRED from the ids).
  - `0x1244B3..0x12450D`: the vibrato LFO. Depth `F11 = DM(0xC20BC)` times a fade-in ramp
    (`DM(-24) + DM(-22)`, clipped, +0.5); phase `DM(-28) += DM(-30) * DM(0xC20BD)` (SSF), turned
    into a sine by `|x|` and an odd polynomial (coefficients `DM(-16..-7, I0)`).
  - `0x12450E..0x124535`: **the pitch output.** `M3` = the signed top byte of `DM(-31, I2)` (the
    note from 60: 0 for note 60, trace), `R2 = DM(I4 + M3)`, the table word of the note. Its low
    byte, signed, deposited at bit 21, times `FIX(LFO BY 30)`, plus `FIX(drift BY 30)`, is stored
    at `DM(-26)` of `DM(-20, I3)`: the modulation word `m` of the next pass's request
    `2 (s + s m)` (2.2.73). Trace, pass 2900, note 60: `R2` = `0x78`, `FIX` = `0x01D06D5B`, `m` =
    `0x00366CD0` = `0x0F000000 * 0x01D06D5B` (SSF), the drift 0.
  - `0x124537..0x124569`: the table word's byte 1 / 256 scales the LFO into a gain on the four
    sample words (`+ 1 + DM(5)`, floored at 0), and its top half / 65536 into a one-pole smoothing
    of them (`DM(-32)` of `DM(-20, I3)`): the amp and filter vibratos, INFERRED from the layout
    (not traced; the run below sets the pitch byte only).
  - `0x12456B..0x1245E2`: a 16-bit packed delay line (`B5 / L5 / I5` from the voice block,
    `FUNPACK` / `FPACK`) with two gains `DM(1..3)`, mixed into the samples while a count
    `DM(-2)` is negative: the resonator, INFERRED from the ids.
- **The ids through the ARM's words (run).** Bank 4, `kVibratoMode` (`0x87`, CC 51) at 32, then
  `SmpVibState` = 1 on CC 15 (its parameter `0x5B` rewritten to `0xC9`), `SmpVibPitchModEnable`
  = 1 on CC 12, `SmpVibPitchModC4` = 127 on CC 14:
  - CC 51 = 32 writes `DM(0xC1B32)` = `0xFD0000AD`, `DM(0xC1B33)` = `0x3C66`, `DM(0xC20BE)` =
    -0.75, `DM(0xC20BF)` = `0x38F198A3` (CC 51 = 0: `0x02000000`, 0, -1.0, `0x39F198A3`);
  - `SmpVibState` = 1 writes `DM(0xC20BC)` = `0x3F7DFBF8` (0.992), **the LFO depth**, and only
    with the panel's mode on: CC 51 = 0 afterwards writes it back to 0, CC 51 = 32 to 0.992;
  - the C4 amount fills the table's low byte as a tent over the note index `n + 4`: 0 at index 40
    (note 36, C2), `0x78` at 64 (note 60, C4), 0 at 100 (note 96, C7), linear between (`0x28`
    at 48, `0x5D` at 72, `0x0D` at 96). 127 gives `0x78`.
  - CC 15 carries `0x5B` (seen: the state's 129 words follow it). No other free carrier was
    found (CC 16..24, 102, 103 do not carry `0x5C..0x5F`), so one run sets three ids at most.
- **Oracle output (run, golden candidate `smpvib-oracle.json`).** Boot and bank-4 words, the
  mode's words at pass 150, the sample vibrato's at 200 (case `on`) or not (case `off`); a noise
  fed to voice 0 from pass 250, key on at 300 (velocity 100), 8000 passes, notes 48, 60, 72:
  - `off`: the request word stays `0x00C585DC`, `0x018B0B8C`, `0x03161740` on every pass.
  - `on`: unchanged up to pass 2470, i.e. 2170 passes (0.10 s at F / 2 passes a second, 2.2.79) after the
    key on; then a vibrato whose depth still grows at pass 8000: note 60 swings +44.1 / -58.8
    cents, peaks at passes 2907 and 6380 (the period is 3988 passes, 5.44 Hz, by its crossings: 2.2.79). Note 48 swings +22.2 / -29.1 and note 72 +29.6 / -39.0, the ratios of their table bytes `0x3C` and `0x50` to `0x78`.
  - The voice's filter-entry samples are identical in all six cases (one digest): the pitch
    vibrato acts only through the request word, i.e. on the stream hardware's read rate.
  - `--check` reruns the six cases and compares; a golden with one request word flipped fails.
- **Can a factory sound turn it on? (inferred).** `SmpVibState` is a program field (`0xC9`, 7
  bits, default 0, no CC, research 01); no panel control and no `sty` byte (2.2.72) sets it, and
  the vibrato needs the panel's `kVibratoMode` too. So only a stored program could, and no Wave 2
  program is at hand (the update carries none, `content/programs` holds Stage 4 and Electro
  banks). Not decidable here.
- **Open.** The amp, filter, resonator and fluctuation paths on a run; the second per-note table
  `DM(0xE2F02..)`; the rate `0xD7` override (`DM(0xC20BD)`); C2 and C7 together with C4 (needs a
  fourth carrier); the delay's length per mode.

### 2.2.76 The wave tables and OscPos (ticket 81, 2026-12-13)

Runs with `w2_boot.py` (carriers of 2.2.25: CC 12, 13, 14 with their ids rewritten) and
`tools/wave2/w2_wavetable.py` (`data/wave2/wavetable.json`).

- **The categories (listing `0xC00FF7EC..0xC00FF818`, `0xC0100B34..0xC0100CCC`).** The panel's
  category list is "Analog", "Wave Tables", "FM", "Samples". Browse groups follow: Analog has
  Basic, Shape, Shape Sine, Multi, Super, Sync, Bell, Noise, Misc, Develop; FM has A..E
  Harmonic and A..E Inharm; Wave Tables has Bells/Tines, Acoustic, Digital, Electric, Formant,
  Misc, Organ, Keys, All, Develop. FM's ten groups match bank 1's ten wave objects (inferred).
- **OscPos is the selection, packed (listing `0xC00AD818..0xC00AD9AC`, run).** Registered with a
  range of `0x3FFF` (`0xC0111C90`). A deferred job (flag `+0xDE4`) takes the stored value v: bank
  = `0xC01CC234[v >> 12]` = {0: bank 0, 1: bank 2, 2: bank 1, 3: bank 4}, the category order
  above; wave = `v & 0xFFF`, clamped to `0xC01CC200[bank]`. It looks the flat id (wave, plus
  `0x3D` in bank 1, `0x2BD` in bank 2, ...) up in a list of `0xA28` entries at `+0x7B4` and,
  found, sets `0xA7` (bank) then `0xA8` (wave) through `0xC008D624`. Run: OscPos = 3 on CC 14
  after bank 1 on CC 13: the setter gets `0xA7` = 0, `0xA8` = 3, and the translator then reads
  bank 0, wave 3. OscPos 0, 1, 2, 9, 10 rebuild the oscillator with bank 0 waves 0, 1, 2, 9, 10's
  routines whatever the bank was (banks 0..4, waves 0 and 5 before); 11, 60, 61, 63, 64, 127
  write nothing. So **there is no wavetable position**: OscPos reaches the voice only as a bank
  and wave edit, the rebuild of 2.2.26. A 7-bit CC reaches category 0 only. Why 11 and up are
  dropped in bank 0 (61 waves) is not traced.
- **OscMainCat writes nothing (run).** `0xA6` on CC 12 at 0..5, alone or before OscPos, writes no
  core-1 word and does not change what OscPos selects.
- **Where the tables live: the ARM image (listing, run).** 55 records of 7 words at
  `0xC01E12E4..0xC01E18E8`, {name, header (8 words), 8, directory (`0x200` words), `0x200`,
  data, halfwords}, read by the table manager `0xC0132370` (count `0x37`; four slot addresses
  `0x160000`, `0x164666`, `0x168CCC`, `0x1C0000`, short-word addresses: one slot per part,
  inferred). Data `0xC01EA6F4..0xC032455E`, about 1.28 MB of 16-bit samples. Names: Second,
  Third, JimmySmith, Blues, Gospel, Church, Squabble, FullOrgan, FullOrganPlus, Principal,
  Flute1, Flute2, Clarinet1, Clarinet2, AltoSax, TenorSax, 2nd..8th-spectra, SawRandom,
  SawBright, SqrBright, SawNoFund, EPiano1..3, DX1, DX2, FullTines, AcPiano, Ice1, Ice2,
  Clav1..3, Triplets, Bell, Bar1, Bar2, Tines, Marimba, TubBells, AAA, EEE, III, OOO, UUU, YYY,
  AO, AE, OE. Sizes 1767 to 18019 halfwords (`w2_wavetable.py --list`).
- **The format (listing of the records).** The directory has one entry per key, 128 x {start in
  halfwords, length 4 .. `0x556`, 1732 / 1795 / 1858 / 1921, 1 / 2 / 4 / 8}: the low keys read the
  longest stretch at offset 0, the top keys 4 samples. The third and fourth words are not read.
- **The upload (run).** Selecting bank 2 wave W writes record W's directory to
  `DM(0x97310..0x9750F)`, the first word of each entry plus `0x160000` (the short-word address
  of `DM(0xB0000)`), and its data to `DM(0xB0000..)`, two samples per word, `(halfwords + 1) / 2`
  words. Waves 1, 5, 6 match records 1, 5, 6 at every word, and the boot loads wave 0 (record 0,
  Second). Wave 127 uploads nothing (55 records) and keeps the routine `0x12406F`.
- **A capture defect.** `w2_ports.pairs` loses a data word whose top byte is `0x28` after a
  filler zero: it reads it as an address, stores 0 at the word before and drops the word.
  Wave 5 loses 11 of 884 data words this way, wave 6 six, wave 1 one. The committed
  `boot-core1-words.txt` carries three such (`DM(0xB005E/F)`, `DM(0xB0104/5)`,
  `DM(0xB0263/4)`), in wave 0's data, which no golden so far plays. `w2_wavetable.py` checks
  every other word against the record and puts the record's words back. Fixed since (the word
  after `addr` or `addr, 0` is the value, see the ticket 29 note): the captures now lose 0 words,
  the boot words carry the three, and `wavetable.json` keeps its outputs with a new
  `words_sha256`.
- **The routine (listing `0x12406F..0x1241F4`).** The pitch word clipped at 0.5; a key entry
  picked through `DM(-17, I1)` (two PM words); an 8-tap interpolation of the 16-bit samples with
  a 512-phase coefficient table at `0x96310` (stride `0x200`, written by the ARM at boot); three
  filter sections (coefficients at `0x96000`). Two lanes. No read of the shape words
  `DM(0xC23CB..)`: Osc Ctrl moves nothing here that the listing shows.
- **Bank 1 (FM) is not a table (listing, run).** Its routines `0x123B22` / `0x123DF8` read three
  rows of 129 words the ARM writes per wave at `DM(0xE2336..0xE24B8)`, indexed by the top 7 bits
  of the pitch word `DM(0xC23A3)` (written by `0x1257FC` with the pitch increment): per-key
  coefficients, not samples.
- **Golden candidate (run).** Wave 5 (Church), note 60 velocity 100, voice 0's eight sample
  words at `0x1241F4` per pass from 296 to 999. Period 83 passes, 261.5 Hz, the key's
  (corrected by 2.2.79: first read at F as 130.7 Hz, an octave below). Spoils: wave 6's record in
  place of wave 5's changes the output from pass 301; the capture without the restored words gives the same output (note 60
  reads none of the 11 lost words); `--check` against a copy with one pass added: DIFFERS.
- **Open.** The third and fourth directory words; the 0.5 pitch clip at the top keys; the
  coefficient tables' ARM source; what Osc Ctrl does in bank 2; why
  OscPos 11 and up are dropped. Port path: ticket 83.

### 2.2.77 The dual oscillator mode (ticket 80, 2026-12-13)

Run: `w2_boot.py` with the panel carriers of 2.2.25 (CC 13 = bank, CC 14 = `kOscDualMode`), note
on, then each bank with dual modes 0..3; every core-1 word per event (`w2_ports.pairs`). Oracle:
`w2_osc.py`, cases `dual1,default`, `dual2,default`, `dual3,default`, `dual1,note=96`,
`dual3,note=96` (`osc.json`).

- **The ARM side (listing).** `0xC00B8850` reads `kOscDualMode` (`0xAD`, CC 39, 4 values) and
  `kOscBank`. In banks 0..2 it posts messages 6 and 7 both as `0xC018FD40[mode] << 16`; the table
  starts 0, 1, 2, 3, so the message is the mode. In banks 3 and 4 (`0xC00B9020`) it posts 6 = 0 and
  7 = `0x40000` whatever the mode. Message `0x25`, listed beside 6 and 7 in the function table, is
  the filter's (2.2.26), not the dual mode's.
- **The words (run).** Banks 3 and 4: a dual edit rebuilds (the routine word's count moves) and
  changes no other word. Banks 1 and 2 write bank 0's words for each mode run (bank 1 modes 1..3,
  bank 2 modes 1 and 3; the others not run): per channel
  record (channel 0 `DM(0xC1D8A..)`, channels 1 and 2 at `+0x32` and `+0x64`) the ratios of
  oscillators 1 and 2, the mix and the output gain. Mode 0 is the boot's record. Ratios in cents,
  oscillator 1 lane 0 / lane 1, then oscillator 2:

  | mode | ratios (cents) | mix direct / cross | oscillator 2 mix | out |
  |---|---|---|---|---|
  | 0 | 0 / 0, 0 / 0 | 1, 0 / 1, 0 | 0 | 0.25 |
  | 1 | +2 / -2, 0 / 0 | cos, cos / sin, sin (pi / 8) | 0 | 0.25 |
  | 2 | +4 / -4, -1.32 / +1.33 | cos, cos / sin, sin | as oscillator 1 | sqrt 2 / 8 |
  | 3 | +6 / -6, -2 / +2 | cos, cos / sin, sin | as oscillator 1 | sqrt 2 / 8 |

  Mode 0 is one oscillator; mode 1 two copies at +-2 cents, spread over the two lanes at
  cos / sin (pi / 8); modes 2 and 3 four copies (two per oscillator), wider in mode 3, the output
  scaled by 1 / sqrt 2. (The cents and the pan reading are inferred from the words.)
- **The routine (run).** The channel routines already ported read exactly these words
  (`w2::OscRecord`: ratio, direct, cross, out; 2.2.14), and no other word changes. `w2_osc` holds
  the five dual cases on the boot's saw with the ported routine, 1254 of 1254. Spoil: the boot's
  record in place of the dual mode's fails `dual1,default` and `dual3,default` at the first pass.

So the dual mode needs no new DSP: it is a record. Not ported: the ARM's table from mode to record
words (the plugin's voice has no Wave 2 oscillator yet). Not run: routines other than the saw
with a dual record (`wave18,mix` and `wave40,mix` already vary the mix words).

### 2.2.78 The wave table routine, ported (ticket 83, 2026-12-13)

Runs with `tools/wave2/w2_wavetable.py` (`data/wave2/wavetable.json`: waves 5 Church, 24
SawBright, 46 AAA at notes 36, 60, 96); listing of `0x12406F..0x1241F4` (the oracle's register
trace of every step at pass 302); port `w2::Oscillator::Routine::WaveTable`
(`source/synth/w2_osc.h`), tables read by `w2::WaveTableImage` (`source/synth/w2_wavetable.h`)
from the user's image, held by ctest `w2_wavetable` (9 of 9 cases, 703 passes each, every
half-rate table sample of both oscillators and lanes, increment, phase, sample and filter state
word).

- **The interpolation table is the ARM's (listing, run).** The boot scales the image's 4096
  words at `0xC03AE9DC` in place (`0xC01328EC..0xC0132920`: two 16-bit halves times `0x33`,
  `0x101`, ...) and uploads each shifted left by 8 (`0xC0132940..0xC0132988`). 4079 of the 4096
  words of `boot-core1-words.txt` equal it; the other 17 (`DM(0x96710..0x96715)`,
  `DM(0x96B0E..0x96B11)`, `DM(0x96F0A..0x96F10)`) are lost by `w2_ports.pairs`: values with top
  byte `0x28`, stored eight bytes after the filler where `pairs` expects four. The golden of
  ticket 81 was made with those 17 at 0; `w2_wavetable.py` now replays the image's words and its
  golden replaces that one.
- **The filter coefficients are the voice image's (run).** `DM(0x96000..0x96004)` = b0
  `0x3E95F619`, b1 `0x3F15F619`, b2 `0x3E95F612`, a1 0, a2 `0x3E2FB0D5` in the voice core's SRAM
  before any message (a copy at `0x96005`): a half-band low-pass, transcribed in the port.
- **The routine (listing, run).** SIMD, PEx lane 0 and PEy lane 1; `I1` and `I9` broadcast loads.
  - The pitch increment clipped at 0.5 and stored; each oscillator's increment
    `FIX(p * ratio BY 31)`; the saw's gain on the clipped p.
  - The key: `x = FIX(CLIP 2p BY 0x3F7FF972 BY 31)` shifted by `DM(-16, I1)` (0), `e = EXP x`,
    f the three bits under x's leading one; key = `max(0, 8 * -max(e, -15) - f)`. The entry
    `DM(-17, I1) + 4 key` (`0x97310` for voice 0; voices 1..3 `0x97510`, `0x97710`, `0x97910`):
    its words 0 (start) and 1 (cycle length n). **Words 2 and 3 are not read** (run).
  - Per oscillator and lane, phases p + inc and p + 3 inc (p + 4 inc kept): `phase * n` (UUF), the
    high word the sample index, the top 9 bits of the low word the phase f; 8 taps
    `sum 2 s[start + i + k] c[f + 512 k]` (SSF, the high word), the samples read as
    16-bit words, **unsigned in the oracle only** (corrected in 2.2.80: the hardware sign-extends
    them), `FLOAT BY -14`, stored.
    PEy runs the same loop on the next sample and coefficient and its result is dropped
    (`R1 <-> S0`).
  - The saw's mix of the two half-rate samples, times out and the gain, each stored twice
    (k = 0, 1 and 2, 3): a sample-and-hold to the voice rate.
  - Three sections of the one biquad in place (transposed direct form II), the state at
    `DM(0xC23BD..0xC23C8)`.
- **Answers to 2.2.76's open points.** The octave of the Church golden: the routine plays one
  table cycle per phase cycle on the pitch increment every oscillator routine reads
  (`DM(0xC23A5)`, written by the pitch path); the period of 332 frames is the increment's, so the
  octave is the pitch path's or the frame rate's, not the table's (inferred; 2.2.79: there is none,
  the frames run at 2F). The third and
  fourth directory words: not read (run). Osc Ctrl: the routine reads no shape word (listing).
- **Spoils (run, ctest).** The next wave's record: 9 of 9 cases differ; the key entry below
  (directory shifted one key): 6 of 9; the boot capture's interpolation table: 9 of 9; oscillator
  2 of lane 1 started behind (mixed at 0, seen only in the half-rate words): see the ctest output.
- **Assumed in the port.** `DM(-16, I1)` = 0 (every run); before the first key on (`I1` = 0) the
  samples read 0 (the oracle's output is 0 there); no read past a record's last sample (the test
  checks every entry of the 55 records); `ABS x` for p < 0 and `EXP 0` = -31 for p = 0 (no case
  reaches either). Held at ratio 1 and the default mix (lane 1 copies lane 0's oscillator 1);
  ratios and mix weights are not swept. Not wired to the panel or the Stage import yet.

### 2.2.79 The voice core's frame rate, and note 60 (ticket 88, 2026-12-15)

Listing and goldens, `tools/wave2/w2_rate.py`. Corrects 2.2.73, 2.2.75 and 2.2.76: **the voice
writes 4 frames per pass at 2F (86804.69 Hz), F / 2 passes a second.** 2.2.73 had read F from the
request word by assuming one request per output frame.

- **The vibrato rate (listing, run): the proof.** `0xC0133C70..0xC0133CE8` fills 61 words from
  `0xC03BECF8`: x from 2.0 Hz, up by 6 / 61 (the display's 2..8), word `int(x * 2^24 * s) << 8`
  with s the double `0x3F0828D093BE58C6` = 1 / 21701.17. That x is in Hz and s in seconds is read
  from the form (`x * s` of a 32-bit cycle) and from the 2.0 and 8.0 of the display's "Vibrato
  Rate" entry (`0xC00F96E8..`); no string says it.
  - The booted ARM writes `DM(0xC20BD)` = twice the law's word (`lsl #1` at `0xC010E978`):
    `0x000C1400`, `0x00120400`, `0x0020DE00`, `0x002FB800` at knobs 0, 10, 35, 60 (`kVibratoRate`
    carried on CC 12). The DSP multiplies it by `DM(-30, I1)` = 0.5 (`0x1244CD`); traced over 119
    passes at knob 35 (the boot's, 5.443 Hz), the 32-bit phase moves by `0x106F00` every pass.
  - In `smpvib-oracle.json` (`on`, note 60) the request word crosses the note's own every 3988
    passes a cycle: 5.443 Hz x 3987.9 = 21705 passes a second, F / 2. No oscillator pitch enters, and
    no threshold.
- **Other host figures.** The Master Clock's word is per update at F / 2 (`0xC01567F0`; that its
  update is a pass is inferred). The amp attack's display (`0xC01DB2AC`: 7.3 and 54 ms at knobs 16
  and 32) against the golden's attack stage (159 and 1179 passes) gives 21781 and 21833 passes a
  second; this one alone would not settle it, an "attack time" to half the ramp would read F / 4.
  The delay line lengths of `0xC010F748` and `0xC010FC2C` are in frames of 2F, but come as whole and
  half periods, doubled when stored, so they prove nothing here.
- **The saw (run, `osc.json`; `default` and `note=48` rerun equal).** Periods in frames, by linear
  zero crossings (a synthetic saw of 331.615 reads 331.615): notes 36, 48, 60, 72, 84 give
  1326.458, 663.229, 331.615, 165.807, 82.904, i.e. 65.441, 130.882, **261.763**, 523.527,
  1047.054 Hz, 0.9 cent over equal temperament.
- **The sample voice.** Its request word times F is 261.625 Hz on note 60 (2.2.73), the same note.
  ASSUMED: the stream hardware takes one step of it per stream frame, 2 a pass, so at F; that
  hardware is not in the oracle, and its pitch is not measured.
- **The other answer was reachable.** At F the same frames read 130.882 Hz for note 60, and the
  meter does read 130.882 Hz at 2F for note 48.
- **The port.** OSC TYPE W2 steps one pass per Stage 4 call, 4 frames at 2F: unchanged. ctest
  `analog_section` now holds the section's output at 130.88, 261.76 and 523.53 Hz on notes 48, 60
  and 72.
- **The sample filter, corrected by ticket 91.** `w2::SampleFilter` ran a pass per 4 frames at F in the
  plugin, on 2.2.73's reading. The Wave 2 runs it on 4 frames at 2F, so the plugin's cutoff sounded an octave
  low. Measured 2026-12-16 (an impulse stroke through `AnalogSection`, filter on over filter off,
  against the port, which the oracle's goldens hold, stepped at 2F; note 60, KBD TRK and VEL AMT 0): the
  -3 dB point is 0.99 to 1.00 octave low from FREQ 48 to 127 on both types (TYPE 0 at FREQ 64, 96, 127:
  178, 1134, 7621 Hz for 357, 2268, 15243; TYPE 1: 121, 768, 5429 Hz for 240, 1537, 10859).
  The plugin now runs the interpolator of 2.2.73 and the filter at 2F. The key on clears the
  interpolator's states (run: `smpflt.json`'s recorded filter input follows from its feed only so).

### 2.2.80 The wave table samples are signed (ticket 90, 2026-12-16)

Corrects 2.2.78, which took the oracle's zero-extended loads for the hardware's.

- **The mode bit (listing).** The voice core's boot, called from the entry `0x12546F`
  (`0x125473 CALL 0x125367`), runs `0x125377 BIT SET MODE1 0x1C04000`: the two broadcast bits, the
  circular buffers and bit 14, SSE, which makes 16-bit loads sign-extend. The other `MODE1` writes
  of `0x120000..0x12A000` name bits 3..7, 10..13, 21..24 and 27..29; none clears bit 14.
- **The oracle (its source).** `sharc-org` models `MODE1`'s SIMD, rounding, saturation, broadcast,
  circular-buffer and register-bank bits, not bit 14: its short-word window is always
  zero-extended. nd-matrix-1 leaves the same question open for the Stage 4's SUPER 2..4 and WAVE
  tables (`docs/research/synth-stage-models-12.md`), which its port and this project sign-extend.
- **The data (measured).** At key 60's cycle, all 55 tables step over 60000 of 65536 between two
  neighbouring samples read unsigned, and none over 40000 read signed (ctest `w2_wavetable`).
- **Through the plugin (measured, ctest `analog_section`; the unsigned figures on a build before the
  fix, kept by no test).** Note 60 peaks 0.66 to 1.31 unsigned and 0.08 to 0.39 signed (SAW: 0.26);
  table 25 reads 261.76 Hz signed and gave no crossing to measure unsigned.

`wavetable.json` stays the oracle's: every other step of the routine is held by it, and the test sets
`setSignExtend(false)`. The sign-extended routine has no golden. That the bit is SSE is the ADSP-214xx
manual's meaning of it, not run.

### 2.2.81 Bank 0 waves 41 to 44: the table ensemble and the smoothed noise, ported (ticket 94, 2026-12-19)

Runs: `tools/wave2/w2_ensemble.py` (ARM selection of bank 0 waves 41, 42, 44 and the oracle,
`data/wave2/ensemble.json`), `w2_osc.py` (`wave43,*` in `osc.json`); listings of `0x1241F5..0x1243A8`
and `0x121C68..0x121CCF`. Port: `w2::Oscillator::Routine::TableEnsemble`, `SmoothNoise`
(`source/synth/w2_osc.h`), ctests `w2_ensemble`, `w2_osc`.

- **The edits (run).** Waves 41, 42, 44 write `DM(0xC1B0A)` = `0x861241F5`, wave 18's ratio pairs,
  every mix weight `0x3F3504F3`, out `0x3E000000` (channels 0..2), and upload a table record into the
  directory and data as bank 2 does: records 8 (FullOrganPlus), 24 (SawBright), 25 (SqrBright), every
  word as the image's. Wave 43 writes `0x86121C68` only.
- **`0x1241F5` (listing).** The pitch word clipped at 0.5 and stored; the saw's gain on it; per lane
  `c' = DM(0xC23BB + l) + 0.06`, `s = 0.75 (c' + c'^4 + c'^4)`, the increments
  `(r_o s + (1 - s)) 2p` of four oscillators stored at `DM(0xC238A + 6o)`; the key entry of 2.2.78
  on `2p` (no `DM(-16, I1)` shift), start and length at `DM(0xC2382)`, `DM(0xC2384)`; per oscillator
  its stack phase (`DM(DM(-22, I3) - 32 + 2o + l)`, `0xC26E2..` for channel 0) plus `FIX(inc BY 31)`,
  a table sample (2.2.78's 8 taps), plus the increment again, a second sample; the mix of 2.2.78 over
  four oscillators, out times gain, each half held twice; the three half-band sections.
- **`0x121C68` (listing, run).** Per lane and sample white noise's draw `x`, `y = y + (x - y) * 0.0005`
  stored at `DM(-5 + l, I2)`, the sample `64 y`; 0x121CD0's mix. The key on's routine zeroes
  `DM(-5..7, I2)` (`0x1206CC..0x1206D8`, the watch's store pc `0x1206CC`): without it the cases fail
  at the pass after the key on.
- **Results.** `ensemble.json` 12 of 12 (703 passes, every word), `osc.json` 1259 of 1259. Spoils
  seen failing: the next record, the shape word at 0, the boot's record, a phase off (12 of 12 each),
  spread 0.35 (12 of 12); the saw core and the unseeded noise on `wave43,default`.

Open: the waves' names; the half-band state the key on clears (`w2::Oscillator::noteOn` does not; no
golden reaches it).

### 2.2.82 The control block's modulation term, ported (ticket 95, 2026-12-19)

Runs: `w2_osc.py` (`wave7..9,env=*`, `*,lfo`, `wave7,env=127,hold`, `wave8,base=0.25,env=96,lfo` in
`osc.json`); `--watch 0xC2282:2`; listings of `0x125E28..0x125E5E` and `0x126640..0x1266BE`.

- **The PEx half to the end (listing).** F0 = `DM(0xC1B12)` + `DM(0xC2A26)`; F8 = (`DM(0xC1B14)` +
  `DM(0xC2A28)`) * `DM(0xC2282)` + `DM(0xC1B16)` * `DM(0xC17B2)`. The swaps hand PEy the PEx sums,
  so both lanes store: `DM(0xC23BB)` = clip(F0 + F8, +-0.5) + 0.5, `DM(0xC23CB)` = clip(F0, +-0.5) +
  0.5, `DM(0xC23CD)` = clip(F8, +-1). `0x121105` and `0x1215CC` read `DM(0xC23CB)` and `DM(0xC23CD)`,
  the other shape routines `DM(0xC23BB)` (2.2.12's "PEx result" is this sum).
- **Depths (run).** `DM(0xC1B14)`, `DM(0xC1B16)`: elements 2 and 4 of the smoothing loop of
  `DM(0xC1CF2)` (the LFO's depth, CC 78 at CC 109 = 50) and `DM(0xC1CF4)` (1 at CC 44 = 64), from 0.
- **The LFO's value comes from outside (run + listing).** `DM(0xC2282)` is stored once a pass at
  `0x1266B8` from `DM(DM(0xC0205) + 0x40)`, the exchange block (`0xC0140` in the oracle;
  `DM(0xC2284)` = its FIX BY 30, the pitch's LFO input). No core-1 code writes it: the Wave 2's LFO
  does not run in the voice core. Its load follows the control block, so the block reads the pass
  before's (fed by message lines, a change at pass 3000 reaches the oscillator at 3001).
- **Envelope (run).** `DM(0xC17B2)`, the third amount stage (2.2.11), of the pass before: at CC 45 =
  127, `DM(0xC23BB)` goes to 0.99999 two passes after the key on and follows the decay; at 32 the
  inverted amount swings |amount| (1 - level).

Port: `w2::Control::setDepths`, `step(lfo, env)`, `control()` / `shape()` / `second()`;
`w2::Oscillator::setControl`. ctest `w2_osc` 1270 of 1270; seen failing: the LFO of the same pass
(4), the envelope depth not smoothed (8); controls: no modulation, `DM(0xC23CB)` for a routine that
reads `DM(0xC23BB)`, no second word. Open: the LFO generator; `DM(0xC2A26..0xC2A29)`; the PEy
half's F8 (filter position).

### 2.2.83 Bank 1: the FM routines 0x123B22 and 0x123DF8 (ticket 96)

- **The words (ARM run, `tools/wave2/w2_fm_words.py`).** A CC carries 7 bits and bank 1 has 640
  waves, so the capture sets the wave where the edit-to-module translator reads it (`0xC00B87D0`:
  r0, the `kOscWave` getter's result, when r5, the bank, is 1; `w2_boot.py --set-reg-midi`).
  Wave 63 through the translator equals wave 63 through the CC (535 words, `--check-raw`). An edit
  writes the routine word `DM(0xC1B0A)` (`0x123B22` for variants 0 and 4, `0x123DF8` for 1..3),
  twelve words `DM(0xC1D35..0xC1D40)`, the key-on flags `DM(0xC20AA + 4j + l)`, 64 offsets
  `DM(0xC212A..0xC2169)`, three rows of 129 words `DM(0xE2336..0xE24B8)` and `DM(0xC1B42/43)` = +0
  (the boot's -0).
- **`DM(0xC1B42)` and the pitch (run).** With it at +0 the pitch sum `DM(0xC23A3)` loses channel
  0's offset `0x00024DFE` at once, key held or not (note 60: 0 against `0x00024DFE`; bisected
  against every other word group of the edit). How the word enters is not read.
- **Key on (listing `0x120681..0x1206BE`, run).** For phase word j = 0..3 of the channel
  (`DM(0xC23AB + 2j + l)`): zeroed when its flag is set, plus `DM(DM(0xC1237) + j)`
  (`0xC212A + 0x40 voice + 4 DM(0xC1214)`; `DM(0xC1214)` = 0 over four key ons), then copied to
  the FM routines' phase j, `DM(DM(0xC1212) - 16 + 2j + l)` = `DM(0xC26F2 + 2j + l)`. Oscillator
  2's FM phases run on.
- **The routines (listing, SIMD; I1 loads broadcast).** Words: rA, rC, rB, rD (`0xC1D35..38`),
  offsets (`39`, `3A`, chain `3B`), slopes (`3C`, `3D`, chain `3E`), out levels (`3F` for B in
  0x123B22, `40` for D). Rows at key k = `DM(0xC23A3) >> 25` from `DM(0xC1D43)` = `0xE2376`, the
  fraction `(sum & 0x1FFFFFF) << 6` as FLOAT BY -31, each lane its own (PEy reads `[k + 1]`
  first: 0x123B22 drops its row 2, 0x123DF8 keeps it for lane 1). Gains
  `g(f) = (clip(0.6912 - f, +-0.2304) + 0.2304) * 2.1701`; in 0x123B22 A and B take lane 0's
  increment, C and D lane 1's. Indices `clip((slope c^2 + offset) * store(A * g), row)`, c the
  control word. Per oscillator o (increment FLOAT BY -31): each operator steps four phases by
  FIX31(min(r * inc, 0.99899)), the modulator's sample times its index FIX BY 26, ASHIFT 5, added
  to the carrier's phases; the sine core is 0x12495B's on the raw phase. 0x123B22: out =
  sD * outD + stored(sB * outB); 0x123DF8: out = sD * outD. The mix: (own * direct + acc) +
  other * cross, stored; then `* DM(0xC1DBA + l)`.

Port: `w2::Oscillator` `Routine::Fm` / `FmChain`, `setFmWords`, `setFmRows`, `setKeyOffset`,
`setPitchSum`, `fmPhase`; `w2::Pitch::setKeyOffset`, `voiceSum`. ctest `w2_osc` 1304 of 1304 (34
FM cases: waves 0, 63, 300, 70 at five keys, the control word, a pitch sweep, DUAL 1); seen
failing: the saw routine, the pair routine for the chain, the offsets dropped, the key offset kept,
the rows at key 0, the control word at 0. Open: FIX BY 26 past its range (oracle: all ones);
`DM(0xC1214)` past one channel.

### 2.2.84 Bank 1's 640 waves: ten objects of the Stage 4's FM waves (ticket 96, 2026-12-20)

Run: `tools/wave2/w2_fm_words.py` on every wave 0..639 (the translator hook of 2.2.83), 4.5 h at
12 jobs; `--check-raw` on waves 1 and 101: the translator's 535 words equal the CC's.

- **Every edit writes the same 535 core-1 words** (146 of them alike on every wave).
- **Ten objects of 64 (`wave >> 6`), each holding a Stage 4 FM type's waves.** Objects 0..4 have
  25 distinct word sets, positions 25..63 repeating position 24's, every word; objects 5..9 have
  61, positions 61..63 repeating 60's. The ratio word `DM(0xC1D35)` is FM-H's partial (0.5, 1 .. 24)
  on objects 0..4 and `0.5 x 2^(w / 12)` (FM-I's semitones -12..+48) on 5..9, to float precision
  on every wave. So the image's browse groups A..E Harmonic and A..E Inharm (2.2.76) are objects
  0..4 and 5..9 by group (the letters by object, inferred), and the panel lists 25 and 61 waves.
- **The interim capture of wave 1 (2.2.83) was wrong**: taken with the abandoned dispatcher hack,
  218 words differ from the translator's run. No golden used it.

Plugin: `content/wave2/fm_words.bin` (never committed; `w2_fm_words.py --content`), read by
`w2::FmBank` (`source/synth/w2_bank1.h`). OSC TYPE W2's CAT 2..11 are the ten objects, laid as the
FM type's (CAT 12 positions, WAVE still 61). The import maps bank 1 wave W to its object at
`min(W % 64, last)`: the 97 played FM layers of the corpus sound, none is left silent. ctest `w2_osc`
1324 of 1324 (one wave of each object, two cases each), the file held to the goldens' 14 waves and to
both ratio laws; `analog_section` plays waves 0, 69 and 527 through the voice word for word.

### 2.2.85 The panel's sound list: groups and names (2026-12-22)

Snapshot `w2_boot.py --snapshot` after the boot, read by `tools/wave2/w2_browse.py`.

- **The list (snapshot).** 2600 records of five words at `0xC03D0964`, past the image's end:
  {category, flat id, group, name, icon}. The list object of 2.2.76 (`+0x7B4`) held pointers to the
  41 Analog records. Category 0 Analog (41 records), 1 Wave Tables (46), 2 FM (430), 4 Samples
  (2083); the flat id is 2.2.76's. Groups index the names at `0xC0418734`, 25 bytes each.
- **FM: the objects' letters.** Object k of bank 1 is group 11 + k: A, B, C, D, E Harmonic, then A, B,
  C, D, E Inharm. 25 waves are listed in each Harmonic ("Partial 0.5", "Partial 1" .. "Partial 24")
  and 61 in each Inharm ("Pitch -12" .. "Pitch 48"): 2.2.84's distinct waves. Settles its
  "inferred".
- **Analog: the waves offered and their names.** 0..5, 7..10, 13..31, 33..44: waves 6, 11, 12 and 32
  (2.2.34's question) and 45..60 are not offered, which is the plugin's W2 ANALOG list. Names by
  group: Basic Sine 0, Triangle 1, Saw 2, Square 3, Pulse 33 4, Pulse 10 5; Shape Triangle 7, Saw 8,
  Square 9, Half Sine 35, Parabolic 36; Shape Sine Saw 30, Square 31, Pulse 10, Squeeze 33, Fold 34,
  ESaw 28, ESquare 29; Multi Dual Saw 13, Dual Saw 5th 15, Dual Saw 5th+ 16, Triple Saw 14, Triple Saw
  5th+ 17; Super Saw 18, Square 40, Organ 41, Bright Saw 42, Bright Square 44; Sync Sine 19, Triangle
  20, Saw 21, Square 22, Pulse 33 23, Pulse 10 24, Chop Saw 25, Chop Saw 2 26, Chop Square 27; Misc
  White Noise 38, Pink Noise 39, Red Noise 43, Bell 37. This replaces the order guessed in 2.2.34.
  The plugin shows them, the group first except Basic and Misc (`kW2AnalogNames`); the list is
  kept in `data/wave2/browse.txt` (Samples left out) and ctest `w2_osc` holds the names and the FM
  letters to it.
- **Wave Tables.** The first 46 of the image's 55 records are offered.
