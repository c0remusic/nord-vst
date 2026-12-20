# How a program names its sounds

Ticket: [02](../issues/02-how-a-program-names-its-sounds.md). Script: [02-sound-references.py](02-sound-references.py).

Tags: **VERIFIED** means measured here on the factory backup. **READ** means taken from a source without being measured. **ASSUMED** means neither.

## Answer

The nd-matrix-1 claim holds on the factory backup with no exception. A piano layer or a synth layer names its sound with a 32-bit hash of the sound's file stem, and every reference resolves inside the closed archive: 1498 of 1498 references from layers that play a sound (VERIFIED). Six of the eight known-bad variants of the hash resolve none of them. The seventh, which collapses double spaces in the stem, resolves 1446, because 52 references name stems that hold two consecutive spaces (VERIFIED).

## The hash

Source: nd-matrix-1 `crates/nord-core/src/cbin/presets.rs`, `nord_name_hash`, described there as OS v1.66 `ARM0 @ 0x0a5a44` (READ). The script reimplements it, and both unit-test vectors of that file come out equal: `Astoria Grand Lrg 6.1` gives `0x444EBB81` and `Ac Guitar Finger_ST Mart 4.1` gives `0xA281B28C` (VERIFIED).

- **Algorithm.** Austin Appleby's MurmurHash2 (32 bit, `m = 0x5BD1E995`, `r = 24`), with one difference: each 4-byte block is read **big-endian**. The stock little-endian reading resolves 0 of 1498 (VERIFIED).
- **Seed.** 0, so the initial state is `h = len(stem)`. nd-matrix-1 writes this as "seed = len" (READ). Seed `0x9747B28C` resolves 0 of 1498 (VERIFIED).
- **Tail and finaliser.** The standard ones: the remaining 1 to 3 bytes are XORed in at bits 16, 8 and 0, followed by `* m`, then `h ^= h >> 13; h *= m; h ^= h >> 15` (READ, and VERIFIED indirectly by the 100% resolution).
- **Zero.** A result of 0 is replaced by 1 (READ). No reference in the corpus is 0 or 1, so this rule is not exercised (VERIFIED: 0 zero hashes).
- **Input bytes.** The file stem: the file name without its directory and without the final extension (`.npno` or `.nsmp4`), case kept, spaces kept as they are, double spaces included (for example `Clavinet D6  6.1`). The extension included, the stem uppercased or lowercased, or the path inside the archive (`Piano/Clavinet/...`) each resolve 0 of 1498 (VERIFIED). All 233 stems are ASCII (VERIFIED), so the choice between UTF-8 and Latin-1 is not tested (ASSUMED UTF-8).
- **Uniqueness.** The 38 piano stems give 38 distinct hashes, and the 195 sample stems give 195 (VERIFIED). nd-matrix-1 also tries an uppercase fallback when the exact stem misses (`nord_name_hash_matches`, READ). The corpus never needs it: the rule alone gives 1498 of 1498, and the uppercased stem gives 0.

## Where the hash sits

Bit positions are counted MSB-first from the start of the section. The section offsets are file offsets (nd-matrix-1 spec section 4, READ). The section tag at each offset was checked in every file: `0x0C` and `0x1E` (VERIFIED, the script asserts it).

| Container | Section start (byte) | Layer bases (bits) | Hash bits in layer |
|---|---|---|---|
| `.ns4p` piano | `0xE4` | A `104`, B `200` | `+28..+60` |
| `.ns4p` synth | `0x177` | A `248`, B `656`, C `1064` | `+26..+58` |
| `.ns4n` piano preset | `0x30` | as for a program | `+28..+60` |
| `.ns4y` synth preset | `0x30` | as for a program | `+26..+58` |

Each hash is a 32-bit unsigned value read MSB-first, so it is big-endian and not byte-aligned. The synth layer bit `+8` is `is_osc_mode` (1 = oscillator, 0 = sample) (READ). The data supports this reading: the 538 layers with bit 0 resolve at 100%, against 647 of 1766 (37%) for the layers with bit 1 (VERIFIED).

## Counts on the factory backup (RevK v1.66)

The archive was listed with `zipfile`. It holds 384 `.ns4p`, 96 `.ns4n`, 384 `.ns4y`, 38 `.npno` and 195 `.nsmp4` (VERIFIED).

| Source | Layers | Resolve | Oscillator layers (no sample played) | Unresolved |
|---|---|---|---|---|
| Programs, piano A/B | 768 | 768 | n/a | 0 |
| Programs, synth A/B/C | 1152 | 246 (sample mode) | 906 | 0 |
| Piano presets | 192 | 192 | n/a | 0 |
| Synth presets, A/B/C | 1152 | 292 (sample mode) | 860 | 0 |

All counts are VERIFIED. The program and the preset layouts are not the same:

- A synth preset seems to be stored with three layer slots. The script reads the three slots of the `0x1E` block, as in a program. A `.ns4y` applies to one layer (map note), but only one slot meaning has not been confirmed (ASSUMED).
- A piano preset carries both piano slots, and all 192 resolve.

**Disabled layers keep their sound.** 506 piano layers and 145 sample-mode synth layers are switched off in both scene I and scene II (enable bits at section `+9`/`+12` for the piano and `+10`/`+15` for the synth, READ). Every one of them still carries a valid hash that resolves (VERIFIED). An importer must therefore not treat an off layer as soundless: it still names a sound and must load it, or must be able to load it later.

**Coverage.** Programs and presets together reference all 38 pianos and 136 of the 195 samples (VERIFIED). The other 59 samples are in the archive but are not named by any factory program or preset.

## What a reference to an absent sound looks like

Inside this closed world, no layer that plays a sound points outside the archive (VERIFIED: 0 unresolved). No sentinel exists either: no reference is 0, and every non-zero value is a real hash (VERIFIED). An absent sound therefore looks like any other reference, and only a failed lookup reveals it.

The oscillator-mode synth layers show this. They keep the hash of the last sample they played, and 1119 of these hashes are absent from the backup (6 distinct values). All 1119 name a real Nord sample found in other libraries in Downloads (VERIFIED, `stale()` in the script):

| Hash | Count | Stem (library) |
|---|---|---|
| `E53DB350` | 1088 | `SymphStr Legato Amb_ProjectSAM 4.1` (Sample Banks Rev H) |
| `CBF56040` | 23 | `SwingStr Legato Amb_ProjectSAM 4.1` (Sample Banks Rev H) |
| `F96178A7` | 3 | `Fat Bass 1_Mini CL 4.1` (Synth library) |
| `96A47169` | 2 | `Godwin Symphony 8+4_BR 4.1` (Strings Analog) |
| `62AC3592` | 2 | `FM Late Bass_TX CL 4.1` (Synth library) |
| `8938055A` | 1 | `Thrill Bass_Mini CL 4.1` (Synth library) |

The 1088 copies of `SymphStr Legato Amb_ProjectSAM 4.1` suggest that this is the init sample of a synth layer (ASSUMED). This matters for ticket 05: an importer gets a bare hash and cannot recover a name from it. It can only show "missing" with the hex value, or look the hash up in a name table built from every library it knows. The other 647 oscillator-mode layers keep a hash that does resolve inside the archive. An importer must not load a sample for them merely because the lookup succeeds, so `is_osc_mode` decides, not the hash.

## Rule for the spec

1. To read a piano layer: section bits `base + 28` to `base + 60`, MSB-first. To read a synth layer: `base + 26` to `base + 58`, used only when bit `base + 8` is 0 (sample mode).
2. To build the index: for every `.npno` or `.nsmp4` file, compute `murmur2_be(stem bytes, seed 0)`, where the stem is the file name without its extension, case and spaces exact.
3. To resolve: look the hash up in the index of the right kind. If it is absent, the sound is missing. Keep the raw 32-bit value, so that a STORE writes it back unchanged.

## Not verified

- The rule that replaces a 0 result by 1. No reference in the corpus exercises it.
- The text encoding of non-ASCII stems. The corpus has none.
- What the firmware does with a hash that resolves to nothing. This is known only from the data, not from the firmware's behaviour.
- Whether the three synth slots of a `.ns4y` all have a meaning. They are counted here as for a program.
- User sounds and the Rev H corpus (390 programs) were not run. Only the RevK backup was.

## Method note

The first `unzip` call with folder patterns matched nothing under Git Bash, so it extracted the whole archive (3.0 GB) into the scratch directory. The audio folders were deleted at once, and the run used only `Program/`, `Piano Preset/` and `Synth Preset/` (2.4 MB). The script reads the sound names from the zip index and never touches the audio.
