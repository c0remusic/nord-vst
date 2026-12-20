# 73 The sample filter (SmpFlt 0xC3..0xC7): words, key-on cutoff, routine, input door

Type: research
Status: resolved
Blocked by: none

## Question

Next in the map's order after the envelopes: the sample filter (`SmpFltEnable/Type/Freq/KbdTrk/
VelAmt`, ids `0xC3..0xC7`, inventory 24 section 2, "needs the oracle"). What does each id make
the ARM write to the voice core, where does the voice core use it, and can the oracle hold a port
to goldens even though the emulated sample flash is blank?

## Answer

Detail: `docs/research/wave2-firmware.md` 2.2.69 (2026-12-11, listing + run).

- **The ARM words (run).** Each id carried on CC 14 (parameter `0x5A` rewritten, as ticket 67
  does), in bank 4 and bank 0. Channel 0's words:
  - Enable and Type: `DM(0xC1B35)` = -1 while Enable is 0, else Type (0 or 1; 2 clamps to 1).
    Message `0x51` (`0xC000A7C8`) writes it through table `0xC01A9F68` = {-1, 0, 1} to
    `DM(0xC1B35 + 0x3C * slot)` on cores 0 and 1. Written in bank 0 too.
  - Freq: `DM(0xC1B37)` = `(v - 64) << 24`.
  - KbdTrk: `DM(0xC1B36)` = 0, -1/3, -2/3, -1 for 0..3 (`0x00000000`, `0xD5555555`,
    `0xAAAAAAAA`, `0x80000000`); 4 and 5 write nothing.
  - VelAmt: `DM(0xC1C27)` = `v << 24`.
- **The key-on cutoff (listing `0x1204B9..0x1204D8`, run).** The cutoff is computed once per
  note: `clip(Freq + vel * VelAmt - KbdTrk * (0x18000000 + (note - 60) << 24), ±0.5)` in 1.31
  products that round toward minus infinity. vel is key word bits 8..14 shifted to the top, and
  `0x18000000` puts the tracking pivot at MIDI 36. The voice block (`DM(-18, I3)`) keeps the
  cutoff at `-30` and the type at `-32`, both lanes. Two traced cases match the model to the bit:
  `0x40000000`, the clip, from `0x60000001`; and `0xFECA0000` (note 72, velocity bits `0x1B`,
  Freq 0, KbdTrk 3, VelAmt 127).
- **The routine (listing `0x1245E4..0x1246FF`, run).** The filter ends the sample voice routine
  `0x1243A9`, which runs for 16 voices per pass. It reads the cutoff at `0x1245E9` and the type at
  `0x124615` in bank 4 only (a read watch: bank 0 reads neither).
  - The cutoff's top byte indexes two tables, `0xC1092` and `0xC1113`, interpolated by its low 24
    bits.
  - Per sample, two cascaded state-variable stages run on the input averaged with the previous
    one, each giving its averaged low-pass.
  - Type 0 writes the first stage's output over the voice's samples, type 1 the second's, and -1
    writes neither.
  - The type semantics are from the listing only.
- **The input door (run).** The routine reads 4 float words per voice per pass at
  `DM(0xC0100 + 4 v)` (pointer `DM(0xC0205)`), which nothing on the DSP writes. So the blank
  flash is not a wall: a message before each pass feeds them. A 0.5 step on all 16 voices reaches
  the filter's input (`0x124619`) through the voice's interpolator (`0x3F13784D`, `0x3F00BC06`,
  ... then `0x3EFFFFED`). The failing path, seen: without the feed the input is 0 at every pass.

## Not done

- **The port** (`w2::SampleFilter` and its goldens): next ticket. Feed the buffer, capture the
  filter's input and output words per pass for type 0 and 1 over a cutoff sweep, then port the
  key-on cutoff and the two stages against them. The type semantics and the tables'
  contents are read there.
- The interpolator between the buffer and the filter (the `DO` loop at `0x1243FB`, PM
  coefficients at `0x96005`), and the rate word the voice writes at `DM(0xC0000 + 4 v)`, which
  presumably asks the streaming hardware for the next samples. Neither is read.
- How the Enable edit reaches message `0x51`: the edit handler's jump table sends `0xC3` to its
  default, yet the word is written (run). That path is not read.

## Plugin

Nothing yet. The plugin's SAMPLES layer plays the Nord Sample Library through its own voice, so
where a sample filter would sit in it, and as which controls, is the user's call once the port
exists.
