# Field layout of `.ns4p`, `.ns4n` and `.ns4y`, from two decoders

Research for ticket [01](../issues/01-field-layout-from-two-decoders.md), done 2026-11-25.

Tags: **VERIFIED** means checked here on the factory files. **READ** means taken from a source and not checked here. **ASSUMED** means my inference.

## Short answer

- **The format is a length-prefixed block chain, and both decoders read the same bits.** A file is a 44-byte CBIN header, then a big-endian u32 format version at `0x2C`, then a chain of blocks. Each block is a length byte followed by that many bytes of MSB-first bit fields. A `.ns4p` has 24 blocks. A `.ns4n` has the 5 piano blocks and a `.ns4y` the 10 synth blocks, byte for byte. nd-matrix-1 reads the same bytes as a 48-byte header plus "block tags", but its tags are the length bytes. VERIFIED on 1 728 files.
- **The import must accept:** magic `CBIN`, u32 LE `1` at `0x04`, the tag at `0x08`, and zero bytes from `0x1C` to `0x2B`. The u32 LE version at `0x14` must equal the u32 BE version at `0x2C`. The block chain must end exactly at EOF, with the block lengths of the layout. The checksum is CRC-32 (zlib, IEEE) of bytes `0x2C..EOF`, stored as u32 LE at `0x18`. Versions seen are 3.09 and 3.13 for programs, 2.02 and 2.03 for piano presets, 2.07 and 2.08 for synth presets. nd-matrix-1 hard-codes the 3.13 family, so a strict import built on it would reject every Rev H file. VERIFIED.
- **Source to follow:** OpenNord's **firmware layout** (`src/lib/ns4/layout.generated.ts`, the "Stage 4 OS 1.66 registry"). The ticket's two sources disagree on 15 points. Where they do, this layout agrees with nd-matrix-1 every time and settles the rest. In 12 points the difference is only how the bits are grouped. In 3, the ns4decode port that the ticket names (`offset-map.generated.ts`) reads the wrong bits or too few of them: the delay tempo and its morphs, the synth pan, and the piano EQ. OpenNord already patches the delay tempo at run time (`firmware-params.ts`). READ, and checked against the corpus.
- **One field neither decoder reads right on Rev H files: the Amp Sim/EQ type.** In format 3.09 it sits in a legacy 4-bit field, with its own value codes. Both decoders read the 3.13 field, which is always 0 in Rev H. The conversion rule was recovered from 3 264 RevK FX blocks. VERIFIED.
- **Size of the model, from the firmware layout:** 284 field definitions and **772 field instances** across the retained groups. That is 51 common fields, 167 piano and 554 synth. Of these, **264 are morph deltas** (66 piano, 198 synth). The map's figure of 354 includes the organ's 90. The ns4decode port covers 704 spans of these blocks and misses 84 firmware fields.

## Sources

| Short name | What | Where |
|---|---|---|
| **port** | ns4decode bitmaps ported by OpenNord, 406 params, absolute file bits | `src/lib/ns4/offset-map.generated.ts`, `interpret.generated.ts`, `morphs.generated.ts` |
| **fw** | OpenNord's firmware-registry layout: 24 blocks, 955 fields, each with width, min, max, default and encoding | `src/lib/ns4/layout.generated.ts`, framing in `src/lib/clavia/block-chain.ts`, fixes in `src/lib/ns4/firmware-params.ts` |
| **nd** | nd-matrix-1 spec and Rust decoder | `docs/specs/cbin-and-presets.md`, `crates/nord-core/src/cbin/{container,checksum,presets,fx_preset}.rs` |

- **OpenNord repository: ASSUMED to be the same project.** `github.com/simonflore/opennord`, the URL in the brief and in ticket 06, returns 404 today. The GitHub search finds `rsteel1/opennord` with the same description, the same file tree and the same 406-param offset map. All OpenNord files were fetched from `raw.githubusercontent.com/rsteel1/opennord/main/`.
- **The two decoders are not fully independent.** nd says its synth offsets "come from the third-party ns4decode map" (`cbin-and-presets.md` s4.1, Provenance). So where nd and the port agree on the synth blocks, they share one origin. nd's independent checks are its firmware name-table check of field order and widths, and its firmware program recall for the piano layer (same section). READ.
- **fw is derived from the firmware by OpenNord's maintainers.** I did not check it against the firmware. It names itself "Stage 4 OS 1.66 registry; ... 3.07–3.13 files carry the same 24 blocks" (`layout.generated.ts`, line 3). READ.

## Corpus and method

The checks ran on two corpora, 1 728 files in all:

- Rev H: the three zips in `Downloads`, holding 384 `.ns4p`, 96 `.ns4n` and 384 `.ns4y`. The map's 390, 98 and 390 count the zip's folder entries.
- RevK v1.66: the 864 `.ns4p`, `.ns4n` and `.ns4y` entries of `Nord Stage 4 Factory Restore RevK v1.66.ns4b`, read from the local archive.

835 files exist in both corpora under the same bank folder and name. They give a version-to-version comparison.

Scripts (run with `py -3 -I`, kept in the session scratchpad and not durable): `C:\Users\LEETJ\AppData\Local\Temp\claude\d4f070a8704e6394\eba31e28-fd02-4c50-9bd9-f0e71dea5efc\scratchpad\r01\scripts\` (`sweep.py`, `sweep2.py`, `fwsweep.py`, `nd_vs_fw.py`, `h_vs_k.py`, `amp.py`, `delay.py`, `chainbad.py`, `counts.py`).

## 1. Header, version and checksum

| Offset | Size | port / OpenNord `clavia/cbin.ts` | nd `container.rs` | Corpus (Rev H; RevK) |
|---|---|---|---|---|
| `0x00` | 4 | `CBIN` | `magic` `CBIN` | 864 of 864; 864 of 864 |
| `0x04` | u32 LE | format type, 1 = NSM era | `format_version` = 1 | always 1 |
| `0x08` | 4 | tag (port `009-1`, file bits 64..95) | tag | `ns4p`, `ns4n`, `ns4y` |
| `0x0C` | u16 LE | bank (port reads only bits 101..103) | `bank_index` | equals the folder (`Bank A` = 0, `Bank 1` = 0), 0..5 |
| `0x0E` | u16 LE | location (port reads only bits 114..119) | `location_index` | 0..63, unique per (bank, loc) |
| `0x10` | u32 LE | category (`categories.ts`) | `category_id` (nd: mapping open) | 18 ids for programs, 6 for piano presets, 17 for synth presets. nd's "`0x2D` for `.ns4y`" is false on both corpora. |
| `0x14` | u32 LE | **version** × 100 (`313` = 3.13) | `schema_id_le` | 309, 202, 207; 313, 203, 208 |
| `0x18` | u32 LE | CRC-32 of `0x2C..EOF` (`clavia/checksum.ts`) | same (`checksum.rs`, D51) | **864 of 864; 864 of 864** |
| `0x1C..0x2B` | 16 | zero | part of `reserved[18]` | always zero |
| `0x2C` | u32 BE | **body format version** (`block-chain.ts` `walkBlockChain`) | 2 reserved bytes, then `schema_id_be` u16 at `0x2E` | equals `0x14` in every file |
| `0x30..` | | block chain: length byte, then payload | "payload", with the length bytes read as block tags | see section 2 |

**Agreement:** both decoders compute the same CRC over the same range. VERIFIED, with three known-bad inputs on every file. Flipping a payload bit or byte `0x2C` breaks the CRC. Flipping byte `0x2B` leaves it intact, which shows the range starts at `0x2C`.

**Difference 1, a naming difference only:** OpenNord's header is 44 bytes, followed by a 4-byte version word. nd's header is 48 bytes, with a u16 "schema" at `0x2E`. The bits are the same. The spec should use OpenNord's reading, because the version word starts the block chain that `block-chain.ts` walks.

**Difference 2, the one that matters:** the accepted versions. nd's `expected_schema_id()` lists `0x0139` for `ns4p`, `0x00D0` for `ns4y` and `0x00CB` for `ns4n`. Those are the RevK values. Rev H files carry `0x135`, `0xCF` and `0xCA`. nd's parser only checks that LE equals BE, so it accepts them (READ, `container.rs` l. 214). But its spec table presents those values as the file type's schema. fw accepts programs from 3.07 to 3.13 (`versionRange: [307, 313]`). It gives no range for presets. **Accept:** LE equals BE. Program versions 307 to 313. Piano presets 202 and 203, synth presets 207 and 208, the only values seen. ASSUMED that no other preset versions exist.

## 2. Block chain: one layout for programs and presets

VERIFIED on all 1 728 files: the chain walk from `0x30` ends exactly at EOF, and the block lengths equal fw's list. Four known-bad inputs fail on every file: the first length byte plus 1, the same byte minus 1, a truncated file, and a padded file.

| fw block | body offset | length | nd "tag" | In `.ns4n` | In `.ns4y` |
|---|---|---|---|---|---|
| common | 4 | 44 | `0x2C` "global program header" | | |
| organ … organBVibPerc (7 blocks) | 49..126 | 17, 3, 23, 2, 3, 23, 2 | `0x11` organ, `0x03` layers | | |
| organFx | 129 | 54 | `0x36` | | |
| piano | 184 | 12 | `0x0C` | block 1 | |
| pianoA, pianoB | 197, 209 | 11, 11 | `0x0B` | blocks 2, 3 | |
| pianoAFx, pianoBFx | 221, 276 | 54, 54 | `0x36` | blocks 4, 5 | |
| synth | 331 | 30 | `0x1E` | | block 1 |
| synthA, synthB, synthC | 362, 413, 464 | 50 × 3 | `0x32` | | blocks 2..4 |
| synthASound … synthCSound | 515, 563, 611 | 47 × 3 | `0x2F` | | blocks 5..7 |
| synthAFx … synthCFx | 659, 714, 769 | 54 × 3 | `0x36` | | blocks 8..10 |

Every nd "tag" equals the block length. `0x2C` is 44 and `0x36` is 54. Ticket 06 and nd read these bytes as type markers. They are length prefixes (`block-chain.ts`: "an 8-bit length followed by that many bytes"). VERIFIED.

**Presets reuse the program blocks.** A `.ns4n` body is the version word plus the five piano blocks: 4 + 13 + 12 + 12 + 55 + 55 = 151 bytes. A `.ns4y` body is the version word plus the ten synth blocks: 4 + 31 + 3 × 51 + 3 × 48 + 3 × 55 = 497 bytes. Each piano or synth field therefore sits at its program position minus a fixed shift: 1 440 bits for `.ns4n` and 2 616 bits for `.ns4y`. These are the shifts of OpenNord's `preset.ts`, 180 and 327 bytes, and nd's statement in `cbin-and-presets.md` s5.6 says the same. VERIFIED: all inner length bytes match in 96 `.ns4n` and 384 `.ns4y`, and all port enum fields decode in range at the shifted positions.

**Addressing for the spec:** each field is addressed as block + bit, relative to the first payload bit after the block's length byte. The file bit is `0x2C·8 + (offset + 1)·8 + bit`, the `fieldBodyBit` of `block-chain.ts`. nd counts from the length byte, so an nd position equals the fw bit + 8. The port uses absolute file bits.

## 3. Retained fields: port vs fw vs nd

**port vs fw**, every span of groups `m`, `p` and `y` (`fwsweep.py`):

| group | exact match | inside a wider fw field | spans several fw fields | no fw field |
|---|---|---|---|---|
| `p` (166 spans) | 148 | 16 | 2 | 0 |
| `y` (513 spans) | 471 | 39 | 3 | 0 |
| `m` (100 params, organ FX included) | 88 | 4 | 2 | 1 (`048-1`, a byte of the version word); 5 more are header fields |

**nd vs fw**: 197 nd items, morph deltas counted one by one (`nd_vs_fw.py`, nd positions from `cbin-and-presets.md` s4.1 and `fx_preset.rs` `unpack`). 182 are exact. 11 sit inside a wider fw field. 4 group the bits differently and hold the same bits. **There is no real conflict between nd and fw.**

### Where the sources differ, and which one the spec follows

Positions are fw block bits (payload-relative). "port" and "nd" give what each decoder reads.

| Field | port | nd | fw | Corpus | Follow |
|---|---|---|---|---|---|
| **Delay tempo** (all FX blocks) | 7 bits at 234. Morphs: 8 bits at 248, 256 and 264. | 14 bits at 234 + three 15-bit deltas, biased by 16383 | `dlyRateClkDiv` 14 bits at 234. Deltas 15 bits at 248, 263 and 278, `offset` encoding, range −16383..16383. | The low 7 bits are non-zero in 105 Rev H FX blocks and 101 RevK ones. 9 to 15 blocks have a non-zero A.T. delta, which the port reads across the delta boundary. VERIFIED. | **fw = nd.** OpenNord patches this itself in `firmware-params.ts` (`DELAY_TEMPO`, "the port reads the tempo as its top 7 bits"). |
| **Synth layer pan** | 6 bits | 7 bits | `layerPan` 7 bits, two's complement, −60..60 | Odd values such as −37 and −39 occur, so the 7th bit is used. VERIFIED. | **fw = nd** |
| **Osc env amount morphs** | generic morph rule, bias 127 (`morphs.generated.ts` leaves these raw) | delta + 120 | `offset` encoding, −120..120 | | **fw = nd.** Every other 7-bit morph is −127..127 (72 fields). |
| **Piano EQ / timbre** | `timbre` 3 bits at 62 | reserved bit at 61, `timbre` 3 bits at 62 | `eq` 4 bits at 61, range 0..7 | Rev H has `eq` = 10 in `Bounce Clav` and 8 in `Vista Layer Whl`, piano A. Both are outside 0..7, and both are fixed in RevK (0 and 3). VERIFIED. | **fw.** Store the 4 bits raw. |
| Layer enables | one bit per layer | `enable_i` and `enable_ii` fields | `layerEnablePno_I` 2 bits, `layerEnableSyn_I` 3 bits | | fw, same bits |
| Voice mode | `mono` and `legato`, 1 bit each | same | `voiceMode` 2 bits, 0..2 | | fw, same bits |
| Acoustic | `soft rel` and `string res`, 1 bit each | `acoustic_level` 2 bits | `acoustic` 2 bits | | fw = nd |
| Vibrato delay | 5 bits at 364 | 5 bits at 364 | `vibDly` 7 bits at 362, `offset`, 1..30 | raw values 0 to 19, so the readings are the same on these files | fw |
| Sample id | `sample slot` 12 bits at 6 | not read | `smpId` 16 bits at 2 | max 2304 | fw |
| Osc bank, category, wave | 2, 3 and 6 bits | 2, 3 and 6 bits | `oscBank` 4, `oscCat` 6, `oscWave` 7 bits | max 3, 7 and 35, so the readings are the same on these files | fw |
| Section enables (common) | 1 bit each | two 3-bit fields | 1 bit each | | fw, same bits |
| Delay mode, ping pong, filter | `analog` 1 bit, `ping pong` 1 bit, `filter type` 2 bits | `delay_mode` 2 bits + two 1-bit fields; its helpers recombine them as the port does (`fx_preset.rs` `delay_filter_type`) | `dlyMode`, `dlyFbkPingPong`, `dlyFbkFilt` 2 bits | | fw (= port) |
| Reverb type | 4 bits at 397 | 3 bits + bit 400 (`reverb_type4`) | `rvbType` 4 bits, 0..11 | | fw (= port) |
| **Amp Sim/EQ type** | `amp sim/EQ mode` 4 bits at 405 | low 4 bits of a 9-bit `amp_type_new` at 400 | `ampTypeNew` 4 bits at 405, 0..9 | **0 in every Rev H FX block.** See section 4. | fw, plus the legacy rule |
| Master clock | not read | 8 bits, BPM = 30 + raw | `masterClockRate` 8 bits, `offset` 30..240 | 60..160 BPM | fw = nd |

**Fields only fw reads, inside the retained blocks: 84 of them.** In common: master clock, keyboard sync, the preset positions and name hashes of the organ, piano and synth, the preset layer counts, the layer scene, aux keyboard, the output buses, the pedal switches and four `_private` editor-focus fields. In the piano and synth blocks: editor-focus fields, aux keyboard control, multi-layer filter and LFO, and three reserved 24-bit fields where the pan morphs used to be. Per synth layer: `libName`, the whole Extern page, and the arp range morphs, which nd lacks and the port has. Per sound: `smpDynamic` and `smpTimbre`. Every one of them decodes within fw's range on RevK. READ, checked.

**Labels:** the port's enum tables (`interpret.generated.ts`, from ns4decode) are the only source of value labels. 172 enum-mapped fields fall inside their tables on both corpora, with 0 violations. VERIFIED. fw's ranges confirm the sizes. For example, `fx1Type`, `fx2Type`, `dlyFbFxType` and `rvbType` are all 0..11, which is algorithm × variation, and `AmpEQmode` is 0..9. nd checked the order of several of these lists against firmware UI strings (READ, `fx_preset.rs` doc comments).

## 4. Amp Sim/EQ type in format 3.09

`ampTypeNew`, fw bits 405..408, the field both decoders read, holds 0 in all 3 264 Rev H FX blocks. RevK files of format 3.13 fill it. RevK also keeps a legacy 4-bit field at fw bits 401..404, which fw does not claim. Across all 3 264 RevK FX blocks, `ampTypeNew` follows from the legacy field (VERIFIED, `amp.py`):

| legacy (bits 401..404) | 0 | 1 | 2 | 3 | 4 | 5 | 6 | 7 | 8 | 10 | 12 |
|---|---|---|---|---|---|---|---|---|---|---|---|
| `ampTypeNew` | 0 | 0 | 1 | 2 | 3 | 4 | 5 | 6 | 7 | 8 | 9 |
| RevK blocks | 2 977 (+2 → 2) | 1 | 20 | 26 | 6 | 5 | 44 | 12 | 8 | 79 | 84 |

Rev H blocks carry the same legacy values, 247 of them non-zero, with `ampTypeNew` = 0. **Read as either decoder does, every Rev H program has Amp Sim/EQ type "off".** **Import rule:** when the version is below 313 and the legacy field is non-zero, take `ampTypeNew` from this table. Unknowns: the codes 9 and 11, the version where the new field appeared (3.10 to 3.12 are not in any corpus), and 2 RevK blocks that pair legacy 0 with new 2. ASSUMED. The model should also store the legacy field raw, so that STORE gives the bits back.

## 5. Bits no source names, and what changed from 3.09 to 3.13

**Unclaimed bits that vary in the factory files, in the retained blocks** (VERIFIED, `fwsweep.py`):

| Where (fw bit) | Width | Notes |
|---|---|---|
| common 274..275 | 2 | set in 336 of 384 programs |
| common 304..306 | 3 | 9 to 21 programs |
| each synth layer, 67..68 | 2 | between `vibMode` and `voiceMode` |
| each synth sound, 61..62 | 2 | between `oscTuneCoarse` and `oscEnvAtk` |
| each FX block, 219..222 | 4 | equals the legacy amp field in 3 230 of 3 264 blocks; meaning unknown |
| each FX block, 401..404 | 4 | the legacy amp type (section 4) |

No decoder names them. The model must keep them, or keep the raw block bytes, for STORE to return the file unchanged. All other unclaimed bits are zero in every file.

**From Rev H to RevK** (835 files present in both): no block moved. The firmware-wide changes are `vibDly`, which is raw 0 in all 2 304 Rev H synth layers and set in RevK, `ampTypeNew`, and organ fields. The rest are sound-design edits: samples (`smpId`) in 28 to 77 files, and many `.ns4y` synth B parameters. 72 of 96 piano presets and 213 of 384 synth presets are byte-identical from `0x30` on. VERIFIED.

## 6. Size of the model

From fw, the retained blocks (VERIFIED by counting `layout.generated.ts`):

| Block | Definitions | Instances | of which morph deltas | Notes |
|---|---|---|---|---|
| common | 51 | 51 | 0 | 6 are 32-bit name hashes, 8 are `_private` editor state |
| piano | 15 | 15 | 6 | the level A and B morphs |
| piano layer | 14 | × 2 = 28 | 0 | |
| FX (piano) | 62 | × 2 = 124 | 30 each | |
| synth | 29 | 29 | 9 | 3 reserved 24-bit fields |
| synth layer | 56 | × 3 = 168 | 12 each | |
| synth sound | 57 | × 3 = 171 | 21 each | |
| FX (synth) | 62 | × 3 = 186 | 30 each | |
| **Total** | **284** | **772** | **264** (piano 66, synth 198) | |

Ticket 06's piano and synth morph counts (66 and 198) hold. The map's "354 per program" counts the organ's 30 + 60.

From the port: `p` has 83 params, × 2 = 166 spans. `y` has 171, × 3 = 513 spans. `m` has 100 params, of which 25 are retained: 23 in common and 2 in the synth block (`synth arp group on/off` = fw `multiLayerArp`, and `synth KB hold`). The other 75 are 5 header fields, 1 byte of the version word, 62 in the organ FX chain and 7 that sit physically in the organ block: pitch stick, rotary on, drive, stop position, stop on/off, slow/fast and vibrato/chorus type. The map keeps "`m` except the organ's FX chain", which literally retains those 7 organ-panel fields. Whether they count as organ is a call for the map, not for this research.

## 7. What stays unverified

- fw itself was not checked against the firmware. It is consistent with the corpus on every check run here: 0 range violations on RevK, block lengths exact on 1 728 files. READ.
- `rsteel1/opennord` is taken to be the project once at `simonflore/opennord`. ASSUMED.
- The meaning of the six unclaimed bit runs in section 5.
- The legacy amp codes 1, 9 and 11, and the version boundary of the amp rule.
- What the instrument does with out-of-range values, such as Rev H's piano `eq` 8 and 10. OpenNord says "the firmware resets these to default on load" (`block-chain.ts` `outOfRangeWarning`). READ.
- Which preset versions besides 202/203 and 207/208 exist.
- Category ids. Both decoders store them raw. The labels in OpenNord's `categories.ts` were not checked.
- Value curves (Hz, dB, ms). Out of scope; ticket 21.
