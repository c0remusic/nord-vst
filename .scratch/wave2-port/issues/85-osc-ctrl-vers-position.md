# 85: OSC CTRL to wave table position: the ARM's scaling

Type: research
Status: resolved
Blocked by: 84

## Question

Ticket 84 puts the wave table position (the OscPos word, bank 2) on the Stage 4 OSC CTRL knob
under OSC TYPE `W2` WAVE TABLE. Which word does the Wave 2 ARM write for a given OSC CTRL value
(0..127 or the knob's 14-bit range), through which routine, and does the oscillator envelope or
the LFO reach the same word on the ARM side or in the DSP? Read it in the firmware and confirm by
a run in the oracle: at least three knob values, each giving the expected word and the expected
`w2::Oscillator::Routine::WaveTable` output. If no exact scaling can be read, say so; the position
then stays unwired (ticket 84).

## Answer (2026-12-13, run + listing)

There is no scaling to read: on the Wave 2, OSC CTRL does not reach the wave table at all. It
writes the same shape word in bank 2 as in bank 0. The wave table routine reads neither that word
nor the control words computed from it, and OscPos is the wave selection, not a position
(ticket 81). Per ticket 84, the position stays unwired. Scripts and outputs are in the session
scratchpad (`r85/`). The committed goldens were not touched.

- [x] **The word and its routine (run, listing).** CC 38 (Osc Ctrl, `kOscCtrl`) is message 3 of
  the oscillator module's handler `0xC0009FD0`: jump table at `0xC0009FE8`, entry `0xC0009FF4` =
  `0xC000BE50` (listing). The case converts the stored value to float (`0xC01877AC`), multiplies
  it by `0x34010204` = 1 / (127 x 65536) (`0xC0187858`) and subtracts 0.5 (`0xC0187610`). It
  takes the core address from the row at `0xC01A9E28 + 4 slot + 0x1DC` and writes it twice
  through `0xC0005B18` (calls at `0xC000BE98` and `0xC000BEA4`, run): `0x283073C0` =
  `DM(0xC1CF0)` of core 1, then `0x28B073C0`, the same address on the other core. The word is
  `f32(f32(v << 16) * 0x34010204) - 0.5` = v / 127 - 0.5. This formula gives 5 of 5 run words:
  v = 0 `0xBF000000` (the boot's), 32 `0xBE7DFBF8`, 64 `0x3B810200`, 100 `0x3E93264C`, 127
  `0x3F000000`. That the stored value is `v << 16` is inferred from this match. The ARM was run
  with bank 2 wave 5 (Church) selected (CC 12 / CC 13 carriers, as `w2_wavetable.py`). Each CC 38
  event writes exactly this one core-1 word: no directory, no data, no `0xA7` / `0xA8` selection
  and no rebuild. In bank 0 the same values give the same words (run). So OSC CTRL never
  writes OscPos, and its scaling does not depend on the bank. A CC 38 of 0 over the boot's 0
  writes nothing (unchanged value).
- [x] **Where the word goes in the DSP (run).** `DM(0xC1CF0)` is loaded at `0x125639` only, and
  its smoothed copy `DM(0xC1B12)` at `0x125638` and the control blocks
  `0x125E2A..0x126262`. Voice 0's control words move with it (2.2.12, 2.2.36): `DM(0xC23BB)` at
  pass 999 is `0x3B5A3280` with no edit, then `0x3E814B7F` / `0x3F007149` / `0x3F483630` /
  `0x3F7E0A02` for CC 38 = 32 / 64 / 100 / 127. `DM(0xC23CB..0xC23CC)` move the same way, and
  `DM(0xC23CD..0xC23CE)` move with the envelope below.
  `--rwatch` on `DM(0xC23BB..0xC23BC)`, `DM(0xC23CB..0xC23CE)`, `DM(0xC1CF0)`, `DM(0xC1B12)`,
  `DM(0xC2A26..0xC2A29)` and `DM(0xC1CED)`, passes 100..399, bank 2 wave 5, note 60: **no load
  from `0x12406F..0x1241F4`**. Nothing in the voice core loads the control words
  `DM(0xC23BB..0xC23BC)` and `DM(0xC23CB..0xC23CE)` in this bank. This agrees with the read set
  of the routine (one `--rwatch` over `DM(0xC1700..0xC2CFF)`): pitch `0xC23A5`, key and shift
  `0xC1D41..0xC1D43`, ratios `0xC1D8A..0xC1D8D`, mix `0xC1D9A..0xC1DA1`, out `0xC1DBA`, its
  own increments, phases, samples and filter state, and none of the control words.
- [x] **Oscillator envelope and LFO (run).** The third envelope on the control target
  (CC 44 = 64: a rebuild that keeps routine `0x12406F`, `DM(0xC1B0A)` = `0x8712406F`;
  `DM(0xC1CF4)` = 1; CC 45 = 127: amount `DM(0xC1CF8)` = 1) reaches `DM(0xC23BB)`: 1.0 at
  pass 999. With the LFO words also set (CC 78 = 127, CC 109 = 100, CC 80 = 127:
  `DM(0xC1CED)` = `0x40000000`), none of the words the routine writes moves. No ARM word follows
  either modulator: the envelopes run in the DSP (2.2.5), and the CC 44..80 events write no
  directory, data or selection word. These two modulators therefore reach the Osc Ctrl control
  words and stop there. With these words the pitch increment `DM(0xC23A5)` did not move either.
  LFO destinations other than this one were not swept. The mod wheel was not run in bank 2. It
  writes the knob's word `DM(0xC1CF0)` itself (2.2.63), so it should stop at the same place
  (inferred).
- [x] **Oracle and C++ (run).** In the oracle, with bank 2 wave 5, note 60 and the ARM's words
  replayed at pass 100: CC 38 = 32, 64, 100 and 127, and the modulators case, each differ from
  the committed golden (`wavetable.json`, no OSC CTRL edit) only in `DM(0xC23BB..0xC23BC)`,
  which the routine neither reads nor writes. All 89 x 705 other words are equal. A scratch
  `wavetable.json` played the 9 golden cases with OSC CTRL words: notes 36 with CC 38 = 32,
  notes 60 with CC 38 = 127, notes 96 with CC 38 = 64 plus the envelope and LFO words, on
  waves 5, 24 and 46. `tests/w2_wavetable_test.cpp`, compiled against that file in the
  scratchpad, gave 9 of 9 equal, 703 passes each. So the expected
  `w2::Oscillator::Routine::WaveTable` output for every OSC CTRL value is the one it already
  gives: the port takes only the pitch increment. Its four spoils still fail on that file
  (9, 6, 9 and 9 of 9 differ).
- [x] **Consequence for ticket 84.** There is no exact scaling from OSC CTRL to a table
  position, because the Wave 2 has no position. A table is one cycle per key
  (2.2.76), chosen by OscPos as the wave. Under `W2` WAVE TABLE, OSC CTRL stays **unwired**,
  and its modulations (oscillator envelope, LFO, wheel) do nothing there, as on the Wave 2.
  Making OSC CTRL a wave browser (55 positions) would be the plugin's own choice, not the
  firmware's. It is not proposed here.
