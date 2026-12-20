# Field layout of `.ns4p`, `.ns4n` and `.ns4y`, from two decoders

Type: research
Status: resolved

## Question

What is the exact bit layout of the retained groups (`p`, `y`, and `m` without the organ's FX chain) in a `.ns4p`? How do `.ns4n` and `.ns4y` lay out the same `p` and `y` blocks?

Take it from OpenNord's `src/lib/ns4/offset-map.generated.ts` (as ticket 06 did) and from nd-matrix-1's `docs/specs/cbin-and-presets.md`. List where the two agree and where they differ. Name the CBIN header fields and the checksum that the import must accept.

The answer names the source the spec will follow, field by field where they differ. It also gives the size of the model: how many fields per group, and how many instances.

## Answer

Resolved 2026-11-25. Full findings: [research/01-field-layout.md](../research/01-field-layout.md).

- **Framing:** a 44-byte CBIN header, then a big-endian u32 format version at `0x2C`, then a chain of length-prefixed blocks. A program has 24 blocks, `.ns4n` has the 5 piano blocks and `.ns4y` the 10 synth blocks, byte for byte. nd-matrix-1's "block tags" (`0x2C`, `0x0C`, `0x1E`, `0x36`, ...) are these length bytes. Verified on 1 728 files: 864 from Rev H and 864 from RevK.
- **The import accepts:** `CBIN`, u32 LE 1 at `0x04`, zeros from `0x1C` to `0x2B`, the version at `0x14` (LE) equal to the version at `0x2C` (BE), and a chain that ends exactly at EOF with the layout's block lengths. The checksum is CRC-32 (zlib) of `0x2C..EOF`, stored LE at `0x18`, and all 1 728 files pass. Versions: programs 309 (Rev H) and 313 (RevK), piano presets 202 and 203, synth presets 207 and 208. nd's schema table lists only the RevK values.
- **The spec follows** OpenNord's firmware layout (`src/lib/ns4/layout.generated.ts`), not `offset-map.generated.ts`. Where nd-matrix-1 and the port disagree, the firmware layout sides with nd-matrix-1. The port reads three fields wrongly: the delay tempo (14 bits + three 15-bit morphs), the synth pan (7 bits, signed) and the piano EQ (4 bits). The other 12 differences only group the same bits differently.
- **Neither decoder reads the Amp Sim/EQ type on Rev H (3.09) files.** In 3.09 it lives in a legacy 4-bit field. The mapping from it to `ampTypeNew` was recovered from the RevK files.
- **Size:** 284 field definitions and 772 instances in the retained blocks (common 51, piano 167, synth 554), 264 of them morph deltas. Six bit runs vary in the files without any source naming them, so the model must keep them raw.
