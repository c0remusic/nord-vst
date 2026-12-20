# 86: The Wave 2 oscillator on a channel other than 0

Type: research
Status: resolved
Blocked by: 84

## Question

Every Wave 2 port holds channel 0 only. Ticket 84 runs one ported stage instance per plugin
voice, which assumes every channel plays the same routine on the same record words. Run `w2_osc`
oracle cases (the saw with a dual mode, and one wave table case) on a channel other than 0, and
compare them to the ported `w2::Oscillator` fed that channel's words. Equal to the byte: the
assumption holds. Different: name the words or addresses that differ per channel.

## Answer

The assumption holds for the oscillator: on channels 1 and 7 the ported `w2::Oscillator`, fed that
channel's increment and start phases, equals the oracle to the word on every case run (saw with
the four dual records, a wave table). What differs per channel is outside the routine: its state
block, its start phase, and a per-channel pitch offset that the pitch path adds before the
oscillator sees the increment. Scripts and outputs are in the session scratchpad (`r86/`); nothing
in the repo was changed but this ticket.

- [x] **Key slot N plays channel N (run).** A key word in `DM(0xC222C + N)` puts the note on
  channel N (slots 0, 1 and 7 run). The 16 channels run `0x12142D` every pass with
  `I2 = 0xC23C2 + 0x2E N` (`0xC23C2`, `0xC23F0`, ... `0xC2674`). The channel that takes the key
  skips the routine on the key on's pass, as channel 0 does.
- [x] **One record for all 16 channels (listing, run).** The saw routine reads only through `I2`
  and one pointer, `I6 = DM(-32, I2)` (listing `0x12142D`, byte `0x24285A`). It reads ratios
  `DM(-32, I6)` and `DM(-30, I6)`, mix `DM(I6 - 16 ..)`, out `DM(16, I6)`, and the FIX scale
  `DM(-10, I0)` with `I0 = 0xC2264`, which is shared. `DM(-32, I2)` = `0xC1DAA` on all 16 channels
  (run, the boot words, key on slot 1). So every channel reads channel 0's record
  `DM(0xC1D8A..0xC1DBB)`, and the dual words of ticket 80 reach every voice. The records at
  `+0x32` and `+0x64` are not pointed at by any channel in this state. ASSUMED: they belong to
  other layers or parts.
- [x] **Per-channel state (run).** The increment `DM(I2 - 0x1D)`, phases `DM(I2 - 0x17 ..+4)`,
  samples `DM(I2 - 0xF ..)`, and the wave table filter state `DM(I2 - 5 ..)` all move with `I2`.
  The wave table routine's half-rate words `DM(0xC2370..0xC2377)` are absolute
  (`I4 = 0xC237C`, listing `0x12408B`). They are scratch that each call writes before it reads,
  so they are not per-channel state. Channel N first runs at pass 17 + N (one channel installed
  per pass). Channel 0's phases start at 0. The other channels start at non-zero words already in
  place at pass 0, which are not in the boot words: ch 1 `0x1884B500 0x3E4E7A00 0xE77B4B00
  0xC1B18600`, ch 7 `0xABA0F300 ...`. The firmware never resets them except through the key-on
  flags. A plugin voice only needs its own phases, which a per-voice instance already has.
- [x] **Saw and dual on channels 1 and 7: equal to the word (run).** `r86/cap_saw.py` captures
  w2_osc.py's cases `default`, `note=36`, `dual1..3,default`, `dual1,note=96`, `dual3,note=96`,
  `reset,lane0` and `reset,lane1` on channels 0, 1 and 7. For each case it records the
  channel's increment and phases at the end of every pass, and its samples at `0x1214CE`.
  Channel 0 reproduces the committed `osc.json` on all of them, as a harness check. `saw_cmp.cpp`
  replays `w2::Oscillator` (Routine::Saw) from the channel's first run, on its increments and
  start phases with the case's record words. Result: 27 of 27 equal, phases and the eight samples
  on every pass to 4499 (4482 passes on channel 1). The key-on reset flags `DM(0xC20AA/B)` act on
  channels 1 and 7 too. Spoils: zero start phases, channel 0's increments, and the boot's record
  in a dual case each differ at the channel's first pass (51 of 60 spoiled runs differ). The 9
  that do not are zero phases on channel 0, where zero is the truth.
- [x] **Wave table on channels 1 and 7: equal to the word (run).** `r86/wt_ch.py` runs
  w2_wavetable.py's play for wave 5 (Church), note 60, with the key on slots 0, 1 and 7. It
  rebuilds the 89 golden words per channel. Channel 0 equals the committed `wavetable.json` case.
  A scratch copy of `w2_wavetable_test.cpp` gives 3 of 3 equal over 703 passes: half-rate
  samples, increments, phases, samples, filter state. Channels 1 and 7 differ from channel 0 on
  704 of 705 passes, so the comparison sees their own words. Spoils: the next record, the
  capture's interpolation table, and oscillator 2 lane 1 behind each give 3 of 3 differ. The key
  entry below gives 0 of 3: at note 60 the neighbouring key's entry reads the same, as in 6 of 9
  for the committed set. Same directory: the routine reads the key entry at `DM(-17, I1)`. Channel 1's
  `I1` is `0xC1D52` once its key is on (run, its saw trace), the same as channel 0's, so it reads
  the entry at `0x97310` that the selection writes. For channel 7 this is inferred from the
  equal result.
  ASSUMED: the other directories `0x97510..0x97910` serve other layers, as the records do.
- [x] **What differs per channel: the pitch offset (run, listing).** The pitch block is unrolled
  per channel (channel 0 from `0x125797`, channel 1 from `0x1257FF`). Each block has its own
  pointers (channel 1: `I0 = DM(0xC124E)`, `I2 = DM(0xC124C)`, stride `0x26`). Its key term
  `DM(-32, I0)` is `DM(0xC2A22 + 0x1A N)`. That term is `(note - 60) << 24` plus a per-channel
  offset, which the ARM writes at boot to `DM(0xC16B4 + 2N)` and `+1` (both lanes, the same
  value). Run: the boot words hold them, and channel 1's key term at note 60 is `0xFFFE9F99`,
  channel 7's is `0xFFFD88E5`, equal to their boot words. So the increment of a channel at a
  given note differs from channel 0's. The idle increment is `0x3BC5A073` on ch 0, `0x3BC5764A`
  on ch 1 and `0x3BC56A0C` on ch 7. The 16 offsets, in cents if `0x01000000` is a semitone
  (inferred, 2.2.12): +0.90, -0.54, +0.21, -0.03, +0.78, +0.52, -0.09, -0.96, +0.64, -0.11,
  +0.23, +0.59, +0.84, +0.48, -0.65, -0.19. `w2::Pitch` hard-codes channel 0's (`kKeyOffset =
  0x00024DFE`, 2.2.13's "offset the default program holds"). That offset is now identified as a
  per-voice detune. ASSUMED: whether the ARM draws these at each boot or reads them from a table
  is not traced. In the oracle's wave table replay, the increment is `0x3BC585C6` on all three
  channels: the image's word, which no pitch block rewrites there. That is a separate question,
  not traced.
- [x] **For ticket 84.** One `w2::Oscillator` per plugin voice holds as ported: same routine,
  same record words, and only per-voice state. The plugin's own pitch feeds the stage (ticket
  84), so the firmware's per-channel detune is a pitch-path choice. To be faithful, give voice N
  the offset `DM(0xC16B4 + 2N)`. Otherwise all voices play channel 0's +0.90 cent, as
  `w2::Pitch` does today.
