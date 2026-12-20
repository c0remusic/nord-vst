# Map: import of Stage programs and presets

Labels: `wayfinder:map`

## Destination

A spec that someone can build from, without another decision: it covers opening a factory **Programme Stage** (`.ns4p`) or **Preset Stage** (`.ns4n` piano, `.ns4y` synth) in the plugin. Its values land in an internal parameter model that mirrors the Nord schema, and the sounds it names are loaded from `content/piano` and `content/samples`.

## Notes

- **Domain.** Terms are in `GLOSSARY.md`: Programme, Programme Stage, Preset Stage. Consult `domain-modeling` on every grilling ticket.
- **Scope decided while charting (2026-11-25):**
  - The groups read are `p` (piano), `y` (synth) and `m` (master), except the organ's FX chain that sits in `m`.
  - A synth layer in ANALOG mode is imported with all its fields. The engine that plays it is a separate effort.
  - The import writes an **internal parameter model that mirrors the schema**, not the current panel. The panel will be redesigned.
  - Every field of the retained groups is stored, morphs included (354 per program). STORE then reload must give back every field.
  - Values are stored raw (0..127, 8-bit morphs). The curves to Hz or dB belong to ticket 21 (effects port).
  - Opening a Programme Stage sets the instrument at once, with no file written. STORE makes it a Programme. The program browser lists `.ns4p` next to `.nordprog`.
  - A Preset Stage applies to the selected layer of its section.
  - The sounds a program names are loaded.
- **Sources on disk (Downloads, not versioned):**
  - `Nord Stage 4 Program Banks Rev H.zip`: 384 `.ns4p`.
  - Piano Presets Rev H: 96 `.ns4n`. Synth Presets Rev H: 384 `.ns4y`.
  - Piano Banks Rev H: 44 `.npno`. Sample Banks Rev H: 211 `.nsmp4`.
  - `Nord Stage 4 Factory Restore RevK v1.66.ns4b`: a zip of the whole factory state (384 programs, 38 pianos, 195 samples, 96 piano and 384 synth presets). It is a closed world, so every program reference must resolve inside it.
  - `Update Nord Stage 4 OS v1.66.zip`.
- **Prior art.** Ticket 06 of `.scratch/nord-plugin/` holds the effects field model, taken from OpenNord. nd-matrix-1 has `docs/specs/cbin-and-presets.md`, which covers the CBIN header, the payload layouts and the sound references by hash. Both are reverse-engineered, and neither is ground truth. Agreement between them is the cheap check.
- **Method.** As in the repo's `CLAUDE.md`: read a format across many files, never one. Every check ships with a known-bad input.

## Decisions so far

<!-- one line per closed ticket -->
- [How a program names its sounds](issues/02-how-a-program-names-its-sounds.md): a sound is a 32-bit MurmurHash2 (big-endian blocks, seed 0) of its exact file stem, at piano `+28` and synth `+26` (sample mode only); 1498 of 1498 factory references resolve, and a missing sound is an ordinary hash that the lookup does not find.
- [Field layout of .ns4p, .ns4n and .ns4y, from two decoders](issues/01-field-layout-from-two-decoders.md): framing is a CBIN header, a u32 BE version at `0x2C`, then length-prefixed blocks (presets carry the program's piano or synth blocks byte for byte), checked by CRC-32 of `0x2C..EOF`; the spec follows OpenNord's firmware layout, not the ns4decode port, which misreads the delay tempo, the synth pan and the piano EQ; Rev H (3.09) files hold the Amp/EQ type in a legacy field; 772 field instances, 264 of them morphs.
- [A sound the library lacks](issues/05-a-sound-the-library-lacks.md): an anomaly, not a state. Every factory reference a layer plays resolves, and the 1 119 that do not are stale hashes on oscillator-mode layers (decide on bit `+8`). Loading refuses a program whose playing layer names an absent sound, and names it from a hash-to-name catalogue. The hash is stored raw and resolved at every load.
- [Shape of the internal parameter model](issues/03-parameter-model-shape.md): the file's 24 raw blocks are the model, named fields generated from OpenNord's firmware layout are accessors over them, values are raw integers, and versions 3.04 to 3.13 are converted to 3.13 on import.
- [`.nordprog` carries the whole model](issues/04-nordprog-carries-the-whole-model.md): an `ns4` node in the one state tree holds the 24 raw blocks, it is not synced with today's panel, old files get Royal Grand 3D, and the round trip over the RevK backup and 9 Signature Banks must give every block back.

## Not yet specified

Nothing left. The fog patches listed while charting were settled as follows:
- Rev H against RevK: settled by the version decision of the model ticket. Every version from 3.04 to 3.13 converts to 3.13.
- How morphs are read by the controllers, and how an imported ANALOG layer is shown: these are engine and panel behaviour. The import stores both raw. Ruled out of scope below.

## Out of scope

- Live slots (`.ns4l`) and global Settings. Ticket 14 already ruled that Live Mode means nothing in a host that saves state itself, and the settings belong to the machine.
- The organ: group `o`, and the organ's FX chain in `m`.
- The panel redesign, which is a separate effort.
- The 0..127 curves to physical units, which go to ticket 21. nd-matrix-1's firmware-derived tables are its lead.
- Building the ANALOG synth engine.
- Porting the Stage 4's native effect routines (nd-matrix-1 has ported most of them, checked against a SHARC oracle). This belongs to the effects port, not to the import.
- Writing a `.ns4p` back for a real Nord. The raw blocks keep it possible ([`.nordprog` carries the whole model](issues/04-nordprog-carries-the-whole-model.md)).
- How morphs are applied by the wheel, aftertouch and pedal, and how an ANALOG layer is shown without its engine. The import stores both; reading them belongs to the engine and to the panel redesign.
