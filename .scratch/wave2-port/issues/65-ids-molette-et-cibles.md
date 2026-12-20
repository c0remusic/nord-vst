# 65 Wheel direction, the targets and the gate divider (ARM ids)

Type: research
Status: resolved (four ids left open, below)
Blocked by: 64

## Question

Inventory 24 step 4 (`.scratch/analog-port/issues/24-wave-2-panel-inventory.md`): what do
`WheelDirect 0x83`, `LFOWhlDir 0x9F`, `FltWhlDir 0xC2`, `OscWhlDir 0xAE`, `GateSeqDivider 0x96`
and the targets `LFOTarget 0x69`, `ArpTarget 0x6A`, `FltTarget 0x6B`, `AmpEnvTarget 0x6C` do, read
on the booted Wave 2 ARM?

## Answer

Detail: `docs/research/wave2-firmware.md` 2.2.63 (2026-12-11, run + listing).

- **Method (run).** Each id carried by CC 12 (`w2_boot.py --set-midi`, parameter `0x58` rewritten,
  as ticket 28), after a note on; the voice-core words each event makes the ARM write. Control:
  `0xAD` (dual mode) carried the same way writes its known 132-word rebuild at each edit.
- **The three wheel directions are wheel-to-amount switches (run).** At 0 (the default) the mod
  wheel writes nothing. At 1 the wheel moves one knob's word:
  - `OscWhlDir 0xAE`: the oscillator shape word `DM(0xC1CF0)` (CC 38's, message 3) becomes
    `k + (w / 128) (0.5 - k)`, k the knob's word (`v / 127 - 0.5`), w the wheel: from the knob's
    value up to the top as the wheel rises. Twenty values read, knob at 100 and at 0, all within 1e-6 (not
    checked to the bit).
  - `FltWhlDir 0xC2`: the cutoff base word `DM(0xC1CEB)` (CC 59's, messages `0x26` / `0x29`)
    rises with the wheel (knob 100: `0x30000000` at wheel 0 to `0x50A43300` at 127).
  - `LFOWhlDir 0x9F`: the LFO amount (CC 78's, messages `0x1E` / `0x20` / `0x21`) in the word
    CC 109 picks (`DM(0xC1CED)` or `DM(0xC1CF2)`): at CC 78 = 100, `0x3264C980` without the
    wheel, `0x3FE4C980` at wheel 127.
  Setting a direction back to 0 rewrites the knob's own word.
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
- **How the three combine (listing `0xC00B88EC..0xC00B8DF0`).** The FltWhlDir case reads
  `0x54` (SlotGroup), `0x6B`, `0x69`, `0xC2`, `0xAE`, `0x9F`. Directions make a mask (filter 1,
  osc 2, LFO 4); the table `0xC01D3430` = {0, 1, 2, 4, 3, 1, 3, 4} turns it into a mode, and the mode
  sets three flags (`[obj + 0xA0/0xA4/0xA8] + 0x10`: filter, LFO, osc: the pairing inferred from the mask bits) from `0xC01D3830` /
  `0xC01D3834`: filter alone, osc alone, LFO alone, or osc and filter. So LFO with filter keeps
  the filter only, LFO with osc the LFO only, all three osc and filter.
- **The targets (listing).** `LFOTarget 0x69` and `FltTarget 0x6B` enter that mask only when a
  target bit meets a set direction and the part is in the slot group (`SlotGroup & (1 << part)`):
  then the directions are cut to the targets plus osc. A multi-part rule; parts are out of scope
  (map). No DSP word with one part (run). `ArpTarget 0x6A`, `AmpEnvTarget 0x6C`: no DSP word
  (run); not read further.
- **`WheelDirect 0x83` (0..4) and `GateSeqDivider 0x96` (0..8):** no DSP word at any value (run),
  with or without mod amounts set. The divider belongs to the gate sequencer, which needs the
  arpeggiator running (ticket 18); not run that way.

## Not done

- A plugin control or port: the plugin's analog section has no Wave 2 mod wheel routing; whether
  to add one (a host parameter per direction) is the user's call. Nothing is ported here.
- `0x83`, `0x96`, `0x6A`, `0x6C`: what they do, if anything, with one part and the arpeggiator off.
  Done by ticket 69: nothing (no edit case, never read but `0x6A`, a slot-group arpeggiator rule).
