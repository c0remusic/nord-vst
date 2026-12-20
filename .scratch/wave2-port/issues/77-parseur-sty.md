# 77 The `sty` parser: 24 bytes into the sample record, not the vibrato ids

Type: research
Status: resolved
Blocked by: 76

## Question

Ticket 76 inferred that a sample carries the vibrato ids `0xC8..0xE7` in its `sty` section. Where
does the Wave 2 ARM parse `sty`, where do its bytes go, and which byte is which id?

## Answer

Detail: `docs/research/wave2-firmware.md` 2.2.72 (2026-12-12, listing + corpus).

- **The parser (listing `0xC012EFC0..0xC012F520`, in the sample file reader `0xC012CED0`).**
  The reader looks up section `sty` with versions 7..11 (`0xC012A90C(stream, 0x00737479, 7,
  11)`). It then reads 24 bytes one by one: bytes 0..22 unsigned, byte 23 through `ldrsb` masked
  to 8 bits. Byte i goes to the word at `0xC042BA18 + 0xF8 + 4 i`, so to `+0xF8..+0x154`. Other
  versions fall through to the next section without these words.
- **The record (listing `0xC012D07C..0xC012D088`).** Those 24 words are copied as one block
  (`0x60` bytes, `0xC017BF44`) into the sample record being built, at its own `+0xF8`. The `hdr`
  and `map` words sit before them, and the `+0x158` word and the zone tables after.
- **The contents (corpus, `tools/wave2/nsmp_sty.py`).** In the 233 `.nsmp3` the bytes group by
  instrument family, not by vibrato:
  - byte 0 is 3 on brass and wind (Alphorn, saxophones, brass sections, French horn), else 0;
  - bytes 1, 2 are 0x53, 0 on basses, Mellotron celeste and the Polymoog, else 0, 0x7F;
  - byte 3 takes 13 values from 0x11 to 0x48, bytes 4, 11, 12, 14, 16, 23 two to four values;
  - byte 19 is 0x40 everywhere, and bytes 5..10, 13, 15, 17, 18, 20..22 are 0 everywhere.

  No three consecutive bytes vary together, so no C2 / C4 / C7 triplet. The violins carry no
  more than the basses. These read as per-sample default settings, not the sample vibrato.
- **Consequence for ticket 76.** The inference "the sample's `sty` holds `0xC8..0xE7`" does not
  hold for `.nsmp3`, the only sample format the Wave 2 reads (`sty` 7..11, where the `.nsmp4` carry
  17). The triplets ticket 76 saw are `.nsmp4` only. Where the Wave 2's vibrato ids get non-zero
  values stays open.

## Not done

- The consumer of the record's `+0xF8..+0x154`: which byte sets which parameter. Neither a table of
  ids nor a run of loads from these offsets was found. A run would need a sample in the emulated
  flash.
- What feeds `0xC8..0xE7`: no CC, no panel control, not `sty` 7.

## Plugin

Nothing.
