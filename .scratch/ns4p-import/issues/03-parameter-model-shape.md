# Shape of the internal parameter model

Type: grilling
Status: resolved
Blocked by: 01

## Question

What is the internal parameter model that mirrors the schema? Its field identity (Nord's id such as `267-1`, or a name), its types (7-bit, 8-bit morph, enum), how per-layer instances are addressed, and how ANALOG-only fields sit beside SAMPLES fields.

Who reads it: the import, STORE/reload (`.nordprog`), the future panel, and the effects port. Decide how it is versioned, since the redesign will add consumers.

Raised by the field layout ticket, and to settle here:
- **Six bit runs vary across factory files and no source names them**: common
  274–275 and 304–306, synth layer 67–68, synth sound 61–62, FX 219–222, and
  the legacy Amp/EQ field. STORE must give a file back, so the model either keeps
  them raw or the round-trip is not exact.
- **Group `m` holds 7 organ-panel fields** in the organ block: pitch stick, rotary
  on, drive, stop position, stop on/off, slow/fast, vibrato/chorus. "`m` except
  the organ's FX chain" keeps them as written. Do they belong in the model?
- **Rev H files (format 3.09) hold the Amp/EQ type in a legacy 4-bit field.** A
  mapping rule to the newer field holds on all but 2 of 3 264 RevK FX blocks.

## Answer

Resolved 2026-11-25 (grilling with the user).

- **Shape: the file's block chain.** A Programme holds the 24 length-prefixed
  blocks of a Programme Stage, in their order (common, the 7 organ blocks,
  organFx, piano, pianoA/B, pianoA/BFx, synth, synthA-C, synthA-CSound,
  synthA-CFx). A field is addressed as block + name. Applying a Preset Stage
  copies its blocks onto the chosen layer's, since `.ns4n` and `.ns4y` carry
  the program's blocks byte for byte (ticket 01).
- **Storage: the raw bytes of the blocks are the only truth.** Named fields are
  accessors that read and write bits in those bytes. The 6 unnamed bit runs and
  the `_private` editor state are kept by construction, and STORE followed by a
  reload gives the file back bit for bit.
- **All 24 blocks are kept**, organ included, though nothing reads the organ: 820
  bytes per program. Exporting a Programme then keeps its organ.
- **Field identity: the names of OpenNord's firmware layout**
  (`layout.generated.ts`: `smpId`, `vibDly`, `ampTypeNew` …), not the old port's
  numeric ids, and not names of our own.
- **Types:** each field carries its kind (unsigned N bits, signed, enum with
  variation pairs, 8-bit morph delta, 32-bit sound reference), its width and its
  enum. Values stay raw integers. Physical units belong to ticket 21.
- **Definition: generated, never hand-written.** A tool turns a versioned JSON
  snapshot of the firmware layout into a C++ header and a Python module, as
  `PanelLayout.h` is generated.
- **Versions 3.04 to 3.13 are accepted and converted to 3.13 on import**, with
  the legacy Amp/EQ type rule of ticket 01 (2 exceptions out of 3 264 blocks).
  The model and STORE know only 3.13. All 255 programs of the 9 Signature Sound
  Banks have the 3.13 block chain, 3.04 included (VERIFIED: block lengths and
  end of file). The spec adds a range check of the 3.04 fields (Sean Alexander,
  32 programs) against the 3.13 layout, and reports any value out of range. od
  Stage's reader, read in its decompilation, shows no version range check either.
- **The 7 organ-panel fields of `m`** stay unexposed, like the rest of the organ,
  and are kept in the raw blocks. The pitch stick is the one to revisit if it
  turns out to bend the piano and synth.
