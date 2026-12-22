# Reference figures

## Nord file formats — what is actually readable

Established from [OpenNord](https://github.com/simonflore/opennord) (AGPL-3.0,
alpha), a community reverse-engineering project, and its `docs/` notes.

| Format | Content | Status |
|---|---|---|
| `.nsmp` / `.nsmp3` / `.nsmp4` | Sample Library — electronic sounds, mellotron, strings, synths | **Decoded, verified here.** See below |
| `.npno` (CNSP container) | Piano Library — acoustics **and the electric pianos** | **Decoded, verified here** (2026-11-25), 5.x and 6.x, loop points included. Not NW1. See below |
| `.ns2p` / `.ns3f` / `.ns4p` | Programs, effects settings included | Decoded and displayed |

### Where the programs and presets on disk come from

- `content/ns4p/revk`, `content/ns4n/revk`, `content/ns4y/revk`: the `Program`, `Piano Preset` and
  `Synth Preset` folders of `Nord Stage 4 Factory Restore RevK v1.66` (Nord Stage 4 Sound Library,
  `Factory Restore`). The plugin lists them as "Usine", read only. `content/ns4p/revh` stays on
  disk, unlisted.
- `Documents\Nord VST\<bundle>`: the programs of the 11 sound bundles, unpacked by
  `tools/ns4pbundle_extract.py` (their pianos and samples go to `content/piano` and
  `content/samples`). `content/programs` is the tests' frozen fixture of the same bundles
  (`patch_library`, `patch_slot`, `stage_import`), not kept in step with the patch folder.
- Since 2026-12-19 (the user's choice) `Documents\Nord VST` is the whole library: `Samples`,
  `Pianos`, `Usine\Programs`, `Usine\Piano Presets`, `Usine\Synth Presets` and `Wave 2` were moved
  there from `content/samples`, `content/piano`, the three `revk` folders and `content/nw2p`, and
  each old place is a junction to its new one, so tests, tools and saved projects keep their paths.
  The plugin reads these folders there before `content` (`ns4::kLibraryFolders`).

### NW1 decode — verified, not merely claimed

`tools/nsmp_decode.py` implements the codec and produces audio. Two factory
files from the Nord Piano 6 banks:

| File | Strokes decoded |
|---|---|
| `Bwana Bass_G2 CL 4.1.nsmp4` (Synth bank) | 14 / 15 |
| `Eminent 310 Str FullReg_PH 4.1.nsmp4` (Strings Analog) | 21 / 21 |

Three independent checks agree, which is what makes this a verification rather
than a plausible-looking waveform:

1. **Declared peak.** The `stk` header carries a source peak; reconstructed
   amplitude lands on it (7743 declared against 7354 decoded, and so on across
   strokes). A wrong predictor or bit reader diverges instead.
2. **Pitch ratios.** Root keys descend in fixed steps, so fundamental periods
   must form a geometric series. Measured across seven consecutive strokes six
   semitones apart: 1.424, 1.426, 1.418, 1.421, 1.407 against √2 = 1.4142 — and
   exactly 2.000 across the one octave interval. This needs no calibration.
3. **Absolute rate.** Root 42 is F♯2 at 92.5 Hz with a measured period of 380
   samples, giving 35 150 Hz — against the header field documented as 35 002.

**Correction to the published spec**: the `u16 BE` at stroke offset `0x06` is
described as a constant "pitch base" of `0x88BA`. It is not constant. Measured
values run 33 501 to 35 597 across strokes of one file. It is the per-stroke
playback rate — each recorded sample's own fine tuning — and should be read per
stroke, not assumed.

**Both former rough edges are fixed** — see *Region pointers* below. The stroke
header is variable-length (the optional SampleUnison block moves the audio
start), and the original tool searched upward from a fixed 0x6C base and
validated candidates against the declared peak. That left one stroke of fifteen
undecodable and made the decode depend on a `peak` field whose offset is not
universal. Seeding the search from the region pointers instead removes both
problems: **15/15 and 21/21**, with no amplitude test needed.

### Region pointers — units corrected, and they fix the decoder

Four u32 BE pointers in the `stk` header, nine bytes apart: **start `+0x12`,
the FAST ATK start `+0x1b`, the loop's start `+0x24`, end `+0x2d`**, cumulative across the
file. The loop ends at the end (*The loop points*, below).

**Correction to OpenNord**: its `readStrokeLoop` documents these as
"per-channel samples". They are **32-bit words of the compressed stream**.
`end - start` never matches the decoded sample count — the ratio ranges 3.3 to
8.6 across strokes — but it tracks compressed bytes ÷ 4 on all 36 strokes of
both files. They are in order 36 times out of 36.

Because `end - start` is the compressed length, the audio start is computable:
`size - (end-start)*4 - 4`. Seeding the search there and taking the nearest
valid candidate recovers `stk[10] root=48` (610 blocks, 50 156 samples) and
corrects strokes that were silently truncating — `stk[3]` yields 2391 samples
where it yielded 2349, `stk[4]` 3945 where it yielded 3904.

Turning a loop pointer into a sample index needs a word-to-sample table built
while decoding, since blocks hold variable sample counts at variable bit
widths; `decode_stream(marks=...)` records one. **All 36 strokes emit in-bounds
loop points.**

Recoverable from a decoded `.nsmp`: PCM audio, keyboard zones (root key,
`keyLow`/`keyHigh`, `velMin`/`velMax`), the start, FAST ATK start, loop start and
end pointers,
per-stroke root note, gain and detune as DSP-scaled integers, and a codec-4
unison block. That is everything an SFZ needs. Per-zone EQ, imaging, fades and
envelopes are editor-only and never stored in the binary.

### The `map` section — deduced and verified, SFZ emitted

`tools/nsmp_to_sfz.py` reads the keyboard layout and writes SFZ.

```
+0x0000   6 bytes     prefix — global level and detune
+0x0006   128 x 10    per-note rows (codec 4; 6 bytes on codec 3)
                        [0..2] u24 BE level, 0x100000 == 1.0 (not a pitch ratio)
                        [3..5] zero
                        [6..9] SYNTH UNISON's neighbour keys (codec 4)
+0x0506   32 bytes    UNISON's settings (below); byte 31 is the zone count
+0x0526   N x 16      zone records, N == number of `stk` sections
                        [0] root  [1] key high  [2] key low
                        [3] 1: every key at the recorded pitch (2 files: bb_vinyl, BC Perc Loop)
                        [11] global id -> stk   [14] vel min  [15] vel max
+...      2 bytes     padding; 6 on 45 files: a u32 at 1, then 1 on a sound without UNISON
                      (2 files: Xylophone 4.2, Spitfire StringQuintet Stac 4.2)
```

Verified two ways on both factory files: `6 + 1280 + 32 + N*16 + 2` predicts the
section length exactly (1560 and 1656), and the zone table's set of root keys
equals the set read from the `stk` headers. Output is 21/21 regions on the
Eminent file and 14/15 on Bwana Bass, key ranges tiling 0–108 without gaps.

**Trap**: `header[5]` reads 15 on *both* files and looks like the zone count.
It is not — the count is `header[31]`. One file would have enshrined the wrong
byte.

**The row's first three bytes were read as a pitch ratio until 2026-12-15.** The Stage 4's ARM
takes a note's pitch from the zone's root, the stroke's rate and the prefix's detune (its pitch
block's words, `sample_unison_test`); those bytes are a level (below). As a ratio, near 1 on
every key, they played a zone's keys at its root's pitch. The
prefix's last three bytes, signed, are the whole sound's detune in 1/256 semitone (17 files, up
to 35 cents). On the 4 codec 3 files among them that meaning is ASSUMED: the Stage 4 loads none.

#### A sample's level (2026-12-16)

The codec holds each stroke normalised, partly in 6 dB steps, and the file says what puts it back:
the prefix's u24 x the key's row u24 x the stroke's u24 at `stk` +9, each over 0x100000, x
2^(the byte at `stk` +12, minus 11). `Instrument::levelOf` (`source/nsmp/map.hpp`) is the ARM's
integer form of it, VERIFIED bit for bit on the 345 voices of `tests/sample_unison_cases.inc`
(its clamp, at 32 times unity, is the listing's: no voice reaches it). The ARM builds it as a table
of one word per key (0xC01E5EEC..0xC01E5F70) that a note-on reads into voice + 0x78 (0xC01E0BE8).
Until then the plugin played the samples as stored, so on the 583 codec 4 files it missed a step of
6 dB between two neighbouring keys somewhere in a typical sound (the median), over 12 dB in 33
sounds, 63 at worst (Dixie Trombone UL, whose quiet strokes are stored up to 66 dB too loud).
(EMPIRICAL, from the files' fields alone.) Open:

- A level at 0, any of the three: the ARM tests none of them (0xC01D7F34, 0xC01D9318, 0xC01E5EEC), so
  the voice would be silent (by the listing). No file of `content/samples` has one, in 816 files and
  24 249 strokes. The plugin takes it as unity, and a stroke's with it the exponent at 11: its own
  choice, so that a file written without the fields sounds. An exponent byte of 0 is not such a case:
  it is 66 dB down, in the ARM and here, and four strokes have it. Versions 1 and 2, of which no file
  is here, play at unity too.
- Not ported: a table of one gain per key that the ARM multiplies the word by at the note-on
  (0xC01E0C20): row 0 of the table at 0xC02FB310 + 0x844, all 1, or row 2, 0.954 falling to 0.139, when
  the note-on's word +0x60 is 2. What sets that word is not traced, and the 345 voices match without it.
- The SY chip slews a voice's gain, s' = t + 0.979 (s - t) a frame (nd-matrix-1 sample-gaps.md); here
  the level is at once the note-on's, and the section's own 0.979 de-zipper is after the sum.
- ASSUMED: the same bytes on codec 3, which the Stage 4 loads none of (it asks for map version 0x15;
  codec 3 has 0xC and 0xE). Their values stand in codec 4's range on all 233 files. EMPIRICAL: on 20
  codec 3 files the step in RMS between neighbouring strokes goes from 1.80 to 1.71 dB with it
  (2.27 to 1.64 on 20 codec 4 files), by a script that was not kept.
- ASSUMED: a LEGATO note keeps the level of the key its stroke started on.
- INFERRED: the SY chip's frames reach the voice core unscaled. Each side was run alone; the format
  agrees (the second frame shifted right by one, a flag in its top bit).
- Not ported, two low passes that make the hardware duller than the plugin. The voice core's input
  stage (0x124C3A) falls 0.4 dB at 2 kHz, 1.6 at 4, 4.9 at 8, 7.9 at 12, 9.9 at 16 (VERIFIED by
  run, `tools/ns4_synth_level_oracle.py` prints it; no test holds it). Before it the SY chip runs one pole on its ring,
  y = c0 x - c1 y[-1] (VERIFIED, nd-matrix-1 sy-pitch-entry-writer.md), on words the ARM picks by
  a byte of the stroke's header (0xC01E0D38: 0.5725 / -0.4275, 0.6857 / -0.3143 or none; which
  strokes take which not looked at). It runs on the stroke's own frames, so it moves with the key: at
  the root of a stroke at 35 002 Hz 0.5725 is 5.1 dB more at 8 kHz. Whether the codec's samples are stored brighter to
  make up for them is not known.
- Not ported: the 1 / fc gain of the hardware's resampling kernel (-0.8 to +1.0 dB by key: fc 1.1 and 0.895, nd-matrix-1 sy-dsp-map.md).
- A SAMPLES voice's DRIVE block runs at F, where the firmware's runs at 2F: a bright sample folds more (synth-spec.md, "SAMPLES, the rate").
- The top bit of a frame pair's second word, from the SY chip, lets the voice's envelopes run: at 0 they stand at their first step
  (VERIFIED by run, `tools/ns4_samples_drive_oracle.py`). Here a voice starts at its note-on; what the chip takes to set it is not measured.

#### SYNTH UNISON in SAMPLES (2026-12-15)

Ported from the Stage 4's ARM (OS v1.66) in `source/nsmp/unison.hpp`, which has the rule and its
addresses; held to the voices the ARM starts on 29 sounds (`tools/ndm1_sample_unison_oracle.py`,
ctest `sample_unison`, `samples_section`). The 32-byte header: [0] mode, [1] top key, [2..7]
three u16 detunes, [8..9] a fourth (below), [10..12] three pans, [13..16] not traced ([15] is 2 on
sounds the ARM still plays with three copies), [17..25] three u24 levels, [26..28] a fourth, not
traced, [29] zone alternation, [30] read at 0xC01E33A4 and 0 on every file, [31] the zone count.
Mode 1 is 363 of the 583 library files; 47 of them have their own detunes or pans. UNISON 1's
detune is 0 on every file, so no golden shows that bytes [2..3] are it. Open:

- ASSUMED: the two gains of a voice are its left and right channel's, applied after the filter
  and the amp. No read of them was reached: the harness stops at the DSP's acknowledge.
- ASSUMED: a setting moved while notes sound acts on the next note (the ARM rewrites its tables
  at once; a sounding voice was not run); MONO and LEGATO carry a note's copies to the next.
- ASSUMED: each copy takes a slot of the 48-voice pool, scored as any voice; a full pool with
  copies in it was not run.
- ASSUMED: a copy plays at the played note's pitch. The ARM words only its zone's root and
  rate; the key enters on the DSP side (nd-matrix-1 synth-sample-kernel-rule.md section 14).
  A zone that does not track the key takes no OCTAVE SHIFT either.
- ASSUMED: a copy whose zone has no playable stroke is left out (no library file has one), and an
  arpeggio step's lane switch multiplies the copies' gains.
- OCTAVE SHIFT: the section picks the zone, the partners, the top key and mode 0's detune by the
  played key. The ARM picks the zone by the shifted one (nd-matrix-1 synth-sample-kernel-rule.md
  sections 12 and 13), so a shifted sound plays other strokes there.
- Not ported: header byte 29 (2 or 3 on 95 files). The ARM then changes the zone a key plays
  from strike to strike, without UNISON too, through the neighbour keys; with UNISON the copies
  trade places. The port keeps the first strike's.
- Not ported: a map whose first neighbour byte is 0xFF, which takes header [8..9] as the detune
  of UNISON 1. No library file has one.
- Codec 3 files play one voice: the Stage 4's loader asks for map version 0x15, codec 4's, and
  a codec 3 map has neither neighbours nor header.

#### Codec 3 has two zone layouts, and neither is the codec 4 one

Established 2026-08-14 against the **Nord Electro 6 Sample Bank RevE**, a free
public download from Nord — 233 `.nsmp3` files, every one codec 3. The codec 3
path had been written from the codec 4 shape and never tested; it was wrong, and
the length guard caught it at **0 of 233** rather than emitting 233 instruments
with invented key ranges.

Both codec 3 variants replace codec 4's 32-byte zone-table header with a single
**count byte**, and share the 6-byte prefix and a 128-row note table of 6-byte
rows (ending at 0x306):

| layout | zone record | files |
|---|---|---|
| `codec3/rec11` | **11 bytes**, no `key_low` — zones tile upward, so the low edge is the previous zone's high plus one; `global_id` at [8], velocity implicit 0–127 | 205 |
| `codec3/rec16` | **16 bytes**, byte-identical to codec 4's record | 28 |
| `codec4` | 16 bytes after a 32-byte header | 2 |

**The `map` section version does not select the layout.** Both variants appear
under version numbers that do not separate them, so `nsmp_to_sfz.py` tries each
candidate and keeps the one whose zone table **reproduces the root keys read
from the `stk` headers**. A wrong split can coincidentally predict the right
section length; it will not reproduce fifteen specific root notes.

Result over the whole corpus — 233 bank files plus the two originals:
**235/235 layouts identified, 233/233 converted, 4101/4101 SFZ regions placed.**

**Loops are emitted**, from the right region since 2026-12-16 (*The loop points*, below). Codec 3's 6-byte rows
shift every later offset and are computed but untested — no codec 3 file exists
here.

### The community format documentation, checked and exhausted

`Chris55/ns3-program-viewer` and its `nord-documentation` submodule are the most
complete public Nord format work outside OpenNord, by the same author who
contributed OpenNord's piano-model dictionary. Mined 2026-08-14 so the question
does not need re-asking.

**It is entirely about programs, not audio.** The viewer reads `ns3f`, `ns3y`,
`ns2p`, `ns2s` and the bundle formats. Across the 205 KB of
`nord-documentation/index.md`, `npno` appears **once** and in passing;
`CNSP`, `NW1`, `nsmp`, `codec` and `audio` appear **zero** times. The work is
byte-level parameter mapping — which offset holds which program setting —
across many instruments.

Two structural facts worth keeping came out of it:

- **A single `.npno` can hold several variations.** The note reads
  "Clavinet D6 5.0.npno is a multi-file with all 4 pick-up variations", with the
  program selecting between CA, CB, DA and DB. Consistent with the family byte
  and metadata already readable here.
- **`npdl` is a separate file type**, Nord Pedal Noise, distinct from `.npno`.

Nothing here moves the audio wall. Both routes the tool suggests — program
decoding and parameter mapping — are already solved ground.

### The loop points: the region was wrong, and a weak test passed it

Corrected on 2026-12-16. The plugin looped `[+0x1b, +0x24]` from 2026-08-14 until
then, under an invented crossfade. The loop is `[+0x24, the stroke's end]`, and it
wraps as it is. A held note fell, then came back up at each wrap, by up to 33 dB
(Cimbalom Pizz 4.1), because the region looped was most of the attack and the decay.

- **The audio says so.** On every looped stroke of the 816 files of
  `content/samples` (versions 3.x and 4.x, 19 368 loops), the frames that end at
  `+0x24` equal the stroke's last frames, at least 4 of them on every channel: the
  codec's predictor state is the same at the two ends. 10 of the loops hold only
  silence there and prove nothing. A start one frame off matches on 16. The other
  4 881 strokes are one-shots: their `+0x24` is their end. `nsmp_golden` holds the
  seam on every looped stroke it decodes, and that a start one frame late fails it.
- **The firmware says so** (bank0, by the listing). The loader keeps the four
  words (`0xC01D9370`..`0xC01D93CC`), and a voice's loop runs from the third to the
  fourth (`0xC01E0D54`..`0xC01E0E14`).
- **`+0x1b` is the FAST ATK start**: the second word is where a voice starts when
  its layer's start mode is 1 (`0xC01E1EF4`); mode 0 starts it at the first
  (`0xC01E1F60`) and mode 2 at the loop's start (`0xC01E1EE4`). The manual's Fast Atk
  (PITCH/SMP menu: Natural, No Dyn, Fast Atk) is an alternate start past most of the
  attack. That the panel's value 1 is this mode 1 is INFERRED. The plugin does not
  play it: its SKIP ATK is the Wave 2's, a start of the envelopes and not of the
  sample (wave2-port ticket 67).
- Versions 1 and 2 (`.nsmp`): no such file is here, so the reading of their
  pointers is untested. The plugin loads no raw user sample.

**How the wrong region was accepted.** Two tests of the splice had rejected
`[+0x1b, +0x24]`, and they were right to. Instead of trying another pair of the four
pointers, the test was blamed: a Sample Editor project has a field
`m_loopXFadeLengthLong`, so the loops were taken to be crossfaded at playback and the
splice to mean nothing. The editor does fade a loop, and writes the result into the
file. The test that replaced it was stationarity: over 230 strokes the level differed
by `|log ratio|` 0.189 between the two ends, against 0.897 for a window in the attack.
That only says the region starts after the attack, which a sustained sound satisfies
anywhere. It was never run on a competing region, where it would have had to choose,
and one figure for 230 strokes hid the ones that fall by far more. The structural
checks passed too, and could not help: `+0x1b` is a real pointer to a block boundary.

Two structural facts stand, whatever the pointers mean:

- every loop start lands exactly on a block boundary (19 368 of 19 368);
- `end − start` equals the compressed word count with a median ratio of
  **1.0000** over **1031 strokes**, range 0.995–1.000, while the same span
  against decoded sample counts scatters from 0.081 to 0.868. The unit is
  settled: 32-bit words of the compressed stream.

Lesson worth keeping: a test that fails is a question about the reading before it is
one about the test, and a test that accepts a reading must be shown to refuse the
other readings the same bytes allow.

**Content warning**: a `find` over both drives locates exactly **two** `.nsmp4`
files on this machine, both in a Claude session scratchpad under `AppData\Local\
Temp`. They are the only inputs behind the verified decode above. A temp cleanup
destroys them.

## Firmware — characterised, 2026-08-14

Prompted by the observation that the Motorola DSP56300 already has a working
emulator (`dsp56300/gearmulator`, which runs original ROMs and ships a Nord Lead
2x target as `NodalRed2x`). If the piano engine ran on a 563xx, running the
firmware would beat decompiling it.

Measured on `Update Nord Electro 6 OS v2.66`, downloaded from Nord. The installer
is a Windows PE; the OS image is resource **`BIN/101`, 1 534 214 bytes**.
(`BIN/105` is a second PE, a helper, not firmware. The 10 KB overlay past the
last section is an Authenticode signature.)

Two payload blobs, each behind a 32-byte header:

```
blob1 @0x000020  len 0x12352C     blob2 @0x12354C  len 0x0533BA
header: [u32][u32][0x64][...][03 'SRAM'][0x02D4][u32][80 00 00 00][u32 checksum]
```

The `SRAM` tag and the `0x80000000` load address are legible; everything after
the header is not.

| question | answer |
|---|---|
| encrypted? | **no** — entropy 7.1–7.2 per 64 KB window, well under the ~7.998 of a cipher stream |
| compressed? | yes, and **not** by any standard scheme — zlib, raw deflate, gzip, lzma, bzip2 and lz4 all fail at every payload offset |
| DSP56300 code? | **no visible trace** — a 24-bit word image padded into 32 bits leaves every fourth byte zero, and the mod-4 zero rate is a flat 0.05 throughout |

**So the emulator route does not open.** Gearmulator emulates *machines*, not a
bare CPU — Nord Lead 2x (Motorola 56303, 1997), Virus, microQ, MW XT, all
1990s–2000s. The Electro 6 is 2017 silicon, and a 1.5 MB compressed OS loading at
`0x80000000` reads as a modern SoC. Even holding the ROM, a new machine target
means memory map, peripherals and boot sequence, which is the bulk of the work
per device.

**Corroborated independently, by teardown rather than by byte statistics.** The
Nord User Forum thread *"which DSP or microcontroller inside?"* (t23112) records
that Nord used the Motorola 56K family — the Nord Lead ran a **56002** — and
that *"Nord is not using custom-made DSPs these days, they are using SHARCs"*,
with the **Nord Stage 3 built on an ADI SHARC DSP plus a Texas Instruments
AM1705**.

Two facts fall straight out of that and both match the firmware measurement:

- The AM1705 is an ARM926EJ-S SoC whose DDR base **is** `0x80000000` — the exact
  load address in the blob headers above.
- The SHARC is a 32-bit part. The 24-bit word packing the mod-4 test looked for
  is the signature of the 56K family, which this hardware does not use. Its
  absence was not a null result; it was the right answer.

So the route is not merely "no machine target exists" — it is the **wrong chip
family**. `NodalRed2x` works because the 1997 Nord Lead genuinely is a 56002
machine, and that generation carries no piano content at all.

**What did move.** OpenNord records firmware RE as a dead end because the
coefficient table appears in no image. That is now sharper: the image is located,
its container is trivial to parse, and **the payload is compressed rather than
enciphered**. A proprietary compression is a finite problem in a way that "the
data is nowhere" is not. Anyone resuming this starts from `nord_os.bin` and the
header above, not from zero.

Superseded 2026-11-25, see "`.npno` — decoded" below. At the time: not recoverable: anything in `.npno`. The container and key map are mapped, but
the NW1 audio codec on the piano side is still under attack — the notes record
decoding attempts and exhaustive searches for the block-parameter directory,
not a working decode.

### Stage 4 OS update — unpacked and verified (2026-11-25)

`tools/ns4_os_unpack.py` turns `Update Nord Stage 4 OS v1.64.exe` or `v1.66.exe`
into its six firmware segments. Each segment is checked against the firmware's
own checksum, and CODE is checked both compressed and decompressed. All 12
checksums match on both versions. The container layout is the one nd-matrix-1
documents (`docs/specs/cbin-and-presets.md` section 5), re-derived here from the
bytes, with an LZO1X decompressor written from the format and not from their
code.

- **The image is PE resource `BIN/101`**, 4 034 756 bytes in v1.64 and 4 037 080
  in v1.66. The v1.66 size matches nd-matrix-1's. `BIN/105` (587 736 bytes) is a
  second PE.
- **Two banks**, each with three segments: SRAM (raw, loaded at 0x80000000), CODE
  (LZO1X, loaded at 0xC0000000) and ARM0 (raw, loaded at 0xFFFF0020). Bank 0 CODE
  is 0x53EBE0 bytes decompressed in v1.64 and 0x53EA70 in v1.66.
- **The checksum is `0xFFFFFFFF - (byte sum & 0xFFFFFFFF)`.** The CODE record
  carries two checksums: one over the decompressed bytes and one over the
  compressed stream.
- **Known-bad inputs fail**: a flipped bit in CODE (both checksums), a flipped
  bit in SRAM, CODE's size plus 1, a truncated installer, and the .zip passed in
  place of the .exe.
- **Value curves.** Bank 0 CODE of v1.66 holds 18 tables of 127 to 129 float32 LE
  between 0x2F730C and 0x2FDBF0. One of them, at 0x2F970C, is a geometric curve
  from 0.1 to 10.0 over 128 entries: the Q table nd-matrix-1 cites at that
  offset. Which parameter each of the other tables serves is **not identified**:
  that needs the ARM code that indexes them, and no disassembler is installed.
- **v1.64 and v1.66 share these tables byte for byte**, shifted by +0x170 in
  v1.64. So does the start of the DSP images at 0x44667C. Apart from that shift,
  only 16 % of bytes sit at the same offset. Finding a table by its content
  rather than by its offset works on both versions.

**The DSP images can be read here.** nd-matrix-1's `ns4_dsp_images.py` cuts bank 0
CODE into 5 images: FX at 0x44667C, PNO, ORG, SY1SY2 and SMP.

- SMP and SY1SY2 are 2148x `.ldr` boot streams. The `roblg/ghidra-sharc`
  extension (Apache-2.0, built for Ghidra 12.2) imports them directly: SMP gives
  1 299 instructions and 53 functions.
- FX is an ADSP-2157x boot stream: 624 blocks of 16-byte headers (code, target,
  count, argument), every header XOR zero, two applications (one per core), and
  the chain ends exactly at the end of the file. Laid out for the extension, with
  the short-word address equal to the local byte address / 2 and the bytes
  swapped per 16-bit word, it decodes as DSP code. The unswapped layout gives
  noise.
- **Most of nd-matrix-1's routine addresses are FX core 2 addresses.** Its own
  `fw_live.rs` says so: a core 1 address is the core 2 address + 0x974. On the
  core 2 image, all 25 addresses it names land exactly on the start of a routine
  (shift 0), and every one decompiles with no bad data except LP24. LP24 is a
  core 1 routine at 0x124EFA, and its core 2 copy sits at 0x124586. COMP sits at
  the same address on both cores. A first pass on the core 1 image found
  "shifts" of ±1 or ±2 parcels and read COMP and LP24 as matches. Those shifts
  were an artefact of decoding the wrong core and are withdrawn.
- The tools are in `C:\tools\sharc-fx`, outside the repository. The images are
  Clavia's firmware and stay out of it.

#### AMP's DRIVE with no amp model, LP24 or HP24 (2026-12-15)

`amp.h` said until then that the firmware installs no drive stage there. It does: a tube
overdrive nd-matrix-1 lists (`0xC0443A20`) but has not ported. Ported in `source/fx/tube_drive.h`;
the output is the oracle's word for word, 2048 of 2048, over 8 settings (`tests/fx_amp_test.cpp`,
`tools/ndm1_amp_tube_oracle.py`). All VERIFIED unless tagged:

- **The knob.** `kAmpDrive` / 127 goes out on every type, to two contexts: the amp drive's (sender
  `0xC010C748`; DM `0xB05E4` on synth unit 0) and the tube overdrive's (`0xC010C158`; DM
  `0xB04B8`), word c[-0x20] of each.
- **The routine.** FX core 1 `0x12500A`, core 2 `0x124696`, PNO core 1 `0x125371`. Its three
  tables are the amp drive's.
- **Its words.** c[-0x10] 128, c[-0xF] 16, c[-0xE] 8, c[-0x11] 3.0, sent at boot (`0xC022178C`,
  `0xC0221854`, `0xC022191C`, `0xC02219E4`); c[-0x15] 0.99999988 in the image.
  Immediates of core 2's code: the glide `0x3f7a233a` (`0x12469E`), the mix 20.0 (`0x1246EB`), the
  high-pass `0x39bdb6af` (`0x12470B`). The clip at c[-0x11] is never reached: the tables bound the
  wet signal near 1.0, so no test holds it.
- **Who runs it.** The Amp layer's routine `0x1231CF` (core 2 `0x12285B`) calls three slots in
  turn on the same frames. The type switch fills them (`0xC021D02C`, `0xC021CED0`, `0xC021CD74`;
  DM `0xC1AA1..3` on synth unit 0, `0xC1AB9..B` on piano unit 4), read back from the booted ARM
  for types 0, 1, 3, 5, 7, 8 and 9:

  | type | slot 1 | slot 2 | slot 3 |
  |---|---|---|---|
  | 0, no model | EQ | tube overdrive | null `0x1231CB` |
  | 1, 3, 5, the amps | EQ | amp drive `0x123243` | cabinet |
  | 8, 9, LP24 and HP24 | EQ | LP24 `0x124EFA` | tube overdrive |
  | 7, TO ROTARY | EQ | `0x125142` (synth), `0x125103` (piano) | null |

- **DRIVE 127.** The smoothed drive never reaches 1.0: it stops at `0x3f7fffd5` (tube) and
  `0x3f7fff94` (amp), from 0 and from 126 alike. The port started settled at 1.0, where FIX
  overflows past the tables: an amp switched on at 127 was silent. It starts on the routines' own
  value now, the amp models included.

Open:

- **The EQ comes first in the firmware, last in the port** (`amp.h`, nd-matrix-1's order). With no
  model the port has the firmware's order. With LP24 and HP24 it swaps the EQ and the filter, near
  enough to linear to commute (ASSUMED, not measured). With SMALL, JC and TWIN the order is
  audible as soon as BASS, MID or TREBLE is off 0, and it is not corrected.
- A change of type starts the port's tube overdrive afresh (high-pass at rest, drive settled).
  The firmware sends no context word there, so its state runs on.
- Types 2, 4 and 6 (the variations) were not run. Type 7's `0x125142` / `0x125103` is not ported.
- The piano and organ units run two frames a call (c[-0xB] = 1), the synth units four: the port
  runs four everywhere, so PIANO's DRIVE glides half as fast as the firmware's.

### Wave 2 OS v1.24 — the wave tables, read at run time (2026-12-13)

`content/wave2/bank0_CODE.bin`, the Wave 2 OS v1.24 update's ARM image (3,880,504 bytes, SHA-256
`602c1355…191294b`), not versioned. `w2::WaveTableImage` reads its 55 wave records and the
interpolation table; `w2::Oscillator::Routine::WaveTable` plays them (wave2-port ticket 83,
`docs/research/wave2-firmware.md` 2.2.78), ctest `w2_wavetable`. Open:

- ASSUMED: the voice word `DM(-16, I1)` that shifts the key index and the increments is 0 (every
  oracle run).
- ASSUMED: before a voice's first key on the routine's samples read 0 (the oracle reads
  `DM(0..)` there and outputs 0).
- Unported: the panel and the Stage import do not select bank 2 yet; voices 1..3's directories
  (`0x97510`, `0x97710`, `0x97910`) are not exercised.
- ASSUMED: the key index's `ABS` for a negative and `EXP 0` = -31 for a zero pitch increment (no
  golden reaches either).
- Held only at the default program's ratios (1) and mix weights (lane 1 copies lane 0's
  oscillator 1); the half-rate samples of every oscillator and lane are compared, the weights
  are not swept.
- The `w2_ports.pairs` capture defect (2.2.76, 2.2.78) is worked around in `w2_wavetable.py`, not
  fixed in `boot-core1-words.txt`.

The ANALOG voice's pitch as the Wave 2 increment, `w2::Pitch::voiceIncrement` (wave2-port ticket
87), ctest `w2_voice_pitch`, held to `w2::Pitch`. Open:

- Gap, not closed: every voice gets channel 0's key offset `0x00024DFE`; the Wave 2 gives channel
  N its own, `DM(0xC16B4 + 2N)` (`docs/research/data/wave2/boot-core1-words.txt`), -0.96 to +0.90
  cent (ticket 86).
- ASSUMED: the voice's offset rounds to the nearest word (no firmware step; no test pins it, a
  word moving the increment about 1 step in 24, one-off probe).
- ASSUMED: `|note - 60 + semitones|` stays under 128, where the conversion's saturating sum and
  the block's wrapping add agree.
- VERIFIED: the increment is a step per Wave 2 pass, 4 frames at 2F (wave2-firmware.md 2.2.79).

OSC TYPE `W2`, ANALOG (the saw, wave2-port ticket 88; the other bank 0 waves, ticket 93) and WAVE TABLE (ticket 90): `AnalogVoices::processW2` plays a `w2::Oscillator` per
voice in place of the Stage 4 oscillator, before the shared filter; ctest `analog_section` (through
the voice), `panel_audio`, `panel_params`, `stage_import`. Open:

- VERIFIED (listing + run, `tools/wave2/w2_rate.py`, wave2-firmware.md 2.2.79): the octave. A pass
  per Stage 4 call, 4 frames at 2F, is the Wave 2's own rate: its host counts 21701.17 = F / 2
  updates a second and the DSP takes one a pass. Note 60 is 261.76 Hz in the oracle and in the
  plugin (ctest `analog_section`). 2.2.73's "at F" (130.9 Hz) was wrong.
- VERIFIED (listing + run, ticket 91): the sample filter's interpolator (`w2::Interpolator`, ctest
  `w2_sample_filter`) and its rate, 2F. The plugin's own, the user's choice, no firmware source:
  every second frame kept to go back to F, and no interpolator with ENABLE off (the Wave 2 runs it
  always). A filtered note comes 0.81 frame of F (19 us) later, not declared to the rack.
- ASSUMED, the sample filter: the stream's frames are at F (2.2.79; its hardware is not in the
  oracle); the strokes' full scale is the stream words', which sets where the filter's clip at 1.0
  acts; it steps on the note's first call, where the Wave 2 runs nothing on the key on's pass. Not
  ported: the block between its interpolator and itself (`0x124447..0x1245E3`: vibrato, a smoothed
  gain, a delay line mixed in; 2.2.75), which leaves the samples as they are in every golden.
- WAVE TABLE: the 55 records of `content/wave2/bank0_CODE.bin`, named and played from the user's
  image; silent without it. Samples sign-extended: the boot sets `MODE1`'s SSE bit (listing), which
  the oracle does not model, so the goldens hold the zero-extended reading (wave2-firmware.md
  2.2.80). ASSUMED: a held note takes another table at once. DUAL is ignored: no golden covers it.
- DUAL (ticket 89): `w2::dualRecord`, the ARM's words for modes 0..3, held by ctest `w2_osc`. The
  voice's right channel is the oscillator's lane 1. ASSUMED: lane 0 is the left; a held note takes
  an edited DUAL at once (the ARM rewrites the records; no golden edits one mid-note).
- ASSUMED: the stage steps on the key on's call; the Wave 2 skips its routine on the key on's pass.
- ASSUMED: each note starts the oscillator at channel 0's boot (phases 0); the firmware keeps a
  channel's phases across notes, its key-on reset flags off on the boot record (ticket 86). With
  DUAL, every note so starts with its copies in phase and the same beating.
- The voice's modulated pitch reaches the conversion as `shift + 12 log2(inc / dt)`, a float
  ratio; no test compares a modulated increment (unmoved, the term is 0 exactly).
- ANALOG (ticket 93): 37 of bank 0's 61 waves, each under its edit's words (`w2_bank0.h`, the ARM's
  run, held to the goldens by ctest `w2_osc`). Left out: waves 6, 11, 12 and 32 (the firmware's own
  silent routine 0x1249A2: an import names them silent) and 41..60 (routines 0x1241F5, 0x121C68,
  0x1249AE.. not ported; the corpus uses 41..43, 10 layers). OSC CTRL k is CC 38's value 127 k, the
  base of the shape word (`w2::Control`, VERIFIED on five run words); its modulations do not reach
  it (on the Wave 2 they reach DM(0xC2A26) and the second shape word, not ported). ASSUMED: a wave's
  words land on the boot's (on the Wave 2 on the previous wave's; whether an edit rewrites those
  equal to the boot's is not read); each note starts from the image's noise state and stack phases
  (the firmware keeps them across notes, its noise one state for sixteen channels); DUAL acts on the
  saw only. Names: the image's list (0xC01A9A94) for waves 0..5 and the two noises, plain from their
  routine; the list's order past 5 is not the waves', so the others show their number.
- Not used under `W2`: OSC CTRL's modulations (above), UNISON (the Wave 2 oscillator's second lane
  is DUAL's), the per-channel pitch offset (ticket 86).
- No golden covers the chain W2 oscillator into the Stage 4 filter: the hybrid of ticket 84.

### `.npno` — measured, not assumed

`tools/npno_probe.py` settles how far the working decoder reaches, over 26
factory files spanning container versions 520 to 630. Two results, both
negative in the useful direction:

**The NW1 block framing is absent.** The header parser was run at every one of
the 3 110 675 four-byte-aligned offsets in a 12 MB file, for one and two
channels, under both codec-3 and codec-4 word packing. Longest chain anywhere:
**26 blocks**, dying on an out-of-range filter order. Zero chains of 50 blocks;
a real body of that size needs thousands. Chains of 8+ turn up at 0.85 % of
offsets against the ~0.4 % expected from chance alone, so every hit is
coincidence. Confirmed on a second file.

**The body is compressed, not encrypted.** Against an `os.urandom` baseline
measured in the same run (entropy 7.9998, chi² 230, zlib 100 %), the `.npno`
bodies give entropy 6.71–6.93, chi² of 2.7–4.6 **million**, and zlib still
removes about a fifth. Encrypted output cannot look like this.

So the wall is an undocumented block framing, not a cipher and not the
container. Also learned: `.npno` is **not** a flat `[tag][version][size]`
section list — `walk_sections` finds nothing under modern framing — so there is
no `stk` chain to hang an audio offset off. The 5.x generation (520, 530) does
not even put `CNSP` at 0x2C. (Corrected 2026-11-25: it is the 6.x layout, with the
body at 0x18 because its CBIN header is format 0.)

**This matters more than it looks.** `.npno` is not merely a harder container.
It carries pedal-up and pedal-down layers, release samples, pedal noise and
velocity crossfades, and the piano engine itself runs on the instrument's DSP
behind its firmware. The file is not a self-contained recipe. A cracked
container would still not hand over the Nord electric piano sound, because that
sound is substantially the engine, not the samples — which is the same
conclusion this project reached from the opposite direction, and the reason the
build effort belongs in velocity mapping, timbre curves and the effects chain.

### `.npno` — decoded

The codec was published by [nd-matrix-1](https://github.com/ymatrix1/nd-matrix-1)
(PolyForm Noncommercial), in `crates/nord-core/src/cbin/piano_sample.rs`. It is
not NW1, which is why the block search above found nothing. It uses pages of 1022
bytes per channel with a 2-byte header (filter order and residual width), a fixed
LPC predictor of order 0 to 4, and a 64-frame overlap between pages.
`tools/npno_decode.py` ports it to Python and writes WAV and SFZ. The full layout
is in its docstring.

Verified on all 22 files in the corpus (`npno_decode.py --check`):

- Strokes are stored back to back. The last one ends at the end of the file, and
  the per-key counts add up to the stroke count.
- The frame count rebuilt from the pages matches the record's frame count, for
  every stroke.
- **Loop points**, which nd-matrix-1 does not read: record +0x24 is the loop
  start and +0x28 the loop length. Each sustain stroke stores its loop already
  unrolled. From the loop start onward, `x[n] == x[n + len]` holds exactly, on
  both channels of the stereo files. With `len + 1` it fails. This exact
  repetition through the tail also checks the decoder across page boundaries: a
  wrong predictor or wrong overlap breaks it.
- **The 5.x generation**, which nd-matrix-1 rejects, uses the same layout. Its
  CBIN header is format 0, so the body starts at 0x18 rather than 0x2C.
  `parse_cbin` already knew this. All four 5.x files pass.
  Counts: 5 384 loops verified on a tail that is not silent. 4 loops repeat only
  silence, so they prove nothing (DX7 1, EP9 2, Wurlitzer 2 1). 1 sustain stroke
  has no loop (DigiGrand 2 #177) and plays once.
- Known-bad inputs all fail: a flipped payload bit, the loop length + 1, the loop
  start − 200, and a corrupted key count.

Extended on 2026-11-26 to the whole Nord Piano Library as downloaded (65 files,
4.77 GB, 5.x and 6.x, grands, uprights, electric pianos, harpsichords, mallets),
46 of them never checked before: **65 of 65 pass** `check_file`. 29 942 loops
verified on a tail that is not silent, 17 loops that repeat only silence, and
1 sustain stroke with no loop (DigiGrand 2 Sml again). The checks are the ones
above; the run did not count stroke kinds.

**In the plugin.** `source/npno/npno.hpp` is the C++ port. It builds an
`nsmp::Instrument`, so the Sample player plays it. `tests/npno_golden_test.cpp`
holds it to the Python decoder on all 8 318 strokes: frames, loop fields, and a
CRC-32 of the samples. The same test checks the player:

- A note-off fires the key-off stroke once. That stroke plays to its own end.
- A held note on a loop matches the decoded stroke sample for sample, through two
  loop lengths past the stroke's end. The worst error is 9e-9.
- A flipped bit moves the CRC.

The player checks were each broken on purpose and seen to fail: a crossfade
applied to the loop (the player had one until 2026-12-16) gives an error of 3e-4,
and dropping the double note-off guard trips the test.

**Velocity was a hypothesis** (replaced by the firmware's law, on 6.x on 2026-12-09 and on 5.x on
2026-12-16, below; `tools/npno_decode.py` still exports by it). The layer bound is not in MIDI units, and its unit
depends on the generation. On 5.x the top sustain layer starts at raw 0..31, and
the bound is multiplied by 4. On 6.x it starts at raw 0..150, and 13 of 18 files
have no bound above 127, so the bound is read as MIDI. Bounds above 127 are
clamped: 14 of EP9's layers then share a bound with a neighbour and never play.
Dividing 6.x by 2 was tried and rejected, because it put the top layer at MIDI
15..75. Nothing was checked against a Nord. On 5.x, the first two layers of many roots share bound 0; the second never
plays.

**The layers are normalised.** Attack RMS does not rise with velocity: 214 of 370
adjacent layer pairs on EP7 get louder, and only 37 of 83 on Ballad EP2. So the
level for each layer is stored somewhere else. Until it is read, the player's
velocity² gain is the only velocity response (read for 6.x since 2026-12-09, below).

**Record +0x3C (i16) was tested as that per-layer gain, and the test does not
settle it** (2026-11-25, attack RMS over the first 100 ms of every sustain layer).
On 6.x, level = RMS dB − k·field rises with velocity in 86 % of adjacent pairs at
k = 0.135 dB per step, against 59 % with no gain. The k is stable when it is fitted
on one half of the files and scored on the other (0.871 and 0.850). Shuffling the
field among a root's layers removes the gain, so the field carries real
information about the layers. But a decoy made only from the velocity rank
scores 0.998, so "rises with velocity" cannot tell a gain from any field that
falls with velocity. The other test is level continuity between neighbouring
roots at equal velocity. There, applying the field makes things worse: 0.6 dB
median gap raw, 1.5 dB at k = 0.135. That test, however, favours raw samples,
because peak-normalised samples are flat by construction. Neither result is
decisive, so the field is not applied. On 5.x the field tracks the velocity bound
(0/3, 6/9, 17/18 …) and is not a gain at all. A side observation: the peaks of
decoded strokes sit at exactly −0.446 dBFS or −1.446 dBFS, 1 dB apart. That
quantised normalisation may be part of the level scheme.

**Settled for 6.x by the firmware** (2026-12-09, `source/npno/touch.hpp`). Record
+0x3C is the level offset the ARM's `0xC00A1EB4` reads (nd-matrix-1 frames the
record 8 bytes later and calls it +0x34), and the stroke is not picked by the
+0x0D bound at all: of a root's sustain strokes, the last whose byte +0x7C
(nd-matrix-1's +0x74) is not above the KB TOUCH velocity position T. The level
is `2^(-n/60)` with `n = offset + 2 X + 60 - (b1 + b2 + b3)`, the three per-key
bytes at body +0x10C, +0x38C and +0x40C. `tests/npno_touch_test.cpp` holds this
to 97 amplitudes the ARM stored (Clavinet D6, Pearl and Felt Upright).

**The 5.x files and the harpsichords, read by the firmware** (2026-12-16, `fiveRecord` in
`source/npno/npno.hpp`). The Stage 4 loads a 5.x file (version word 0x0450) into the same records as a
6.x one: its record converter `0xC0020088` turns the raw fields into positions and tenths of a dB.
With b the byte +0x0D, s the byte +0x3B and v the word +0x3C: bound 5 b, step 5 s, level 10 v - 2 bound
(10 v - 2 step on a key-up stroke, 0x7FFF for a negative v), the threshold the midpoint with the
record below, and a key-up's rate from the per-note byte at body +0x30C. The two per-note trims are
halved. The note-on and the key-up then run as on 6.x, but the key-up's lookup starts from a moved
position, and DYN COMP stays OFF, as on a harpsichord. A harpsichord (class 7, 5.x or 6.x) answers velocity by a quarter
of the others' range, and looks its key-up stroke up from how far the held voice has fallen, whatever
its velocity. `tests/npno_keyup_test.cpp` holds 110 records, 384 trims, 63 note-ons and 135 key-ups of
three 5.x sounds to the ARM's own routines (`tools/ns4_keyup_oracle.py five`). Still open: a
harpsichord's key-up below -43 dB reads the key-up's own velocity, which the plugin does not have, and
takes the middle value (ASSUMED), where the pedal's lift takes the highest (INFERRED, `0xC003EBD8`);
TIMBRE on a 5.x electric piano has three settings, mapped another way (`0xC00B2894`, no such file here); a
Clav's eight, its EQ's rockers, reach the sound by a routine not found, and are not played; the
hold rate, the damper, TIMBRE, SOFT RELEASE and UNISON were not run on a 5.x sound: their routines
read no version, and the converter copies their fields as they are (run on the loop rate of every
sustain record of the 22 files: unchanged).

**The damper and SOFT RELEASE, read by the firmware** (2026-12-11,
`source/npno/damper.hpp`, held to 272 ARM note-ons in `tests/npno_damper_test.cpp`).
A held voice's key-up sets its SMP fall from body +0x49C (the family), the
per-note byte at body +0x20C, and two firmware tables. When body +0x410 is set, a
grand, an upright or an electric piano of family 0 reads record +0x7A instead of the
per-note byte, and record +0x7B under SOFT RELEASE (corrected 2026-12-16 on 108
key-ups of `tools/ns4_keyup_oracle.py damper`: the first captures were of sounds
whose two bytes agree). The notes from body +0x40D up have no damper and no key-up
stroke. Under SOFT RELEASE the key-up voice takes the trim at body +0x5A2. The held rate F17 is,
ahead of the loop, the u24 (Q23) at record +0x3F + 4 min(root - note + 1, 13) (`0xC00A9114`; the i16 at
+0x44, scaled by the pitch until 2026-12-22, is the root's own word there), and the u24 at record +0x37
(no pitch in it) past the loop's start (2026-12-16: the ARM sends both, DM `0x9252C` and `0x9252B`; until then a held note fell at the first
alone, too slowly on its loop, and an undamped note whose first rate is 1 never ended). Still open: what sets
ctx +0x48 to 2, which halves the loop's fall (`0xC00A8658`); when the Stage 4 gives up a looped voice: the SMP
ends one only at the end of a stroke without a loop, and the ARM's allocation ranks voices by the level it reads
back (`0xC00B6B34`), so the plugin's end 100 dB down is its own (ASSUMED); the release of family 1 (DX RubbaTines, DX7, DigiGrand
2, EGrand 3, Ital Harpsich 1A, 1B and 1C), which keeps the player's 0.3 s.

**How loud a key-up stroke is, read for 6.x by the firmware** (2026-12-16,
`source/npno/keyup.hpp`). It follows the held voice down: the ARM reads the voice's
level L in dB back from the SMP and takes `a = 5 clamp(-L, 1, 96)`, which sets both
the key-up record and its level, about 1 dB softer per dB fallen. L includes the
attenuation, in dB, that is **byte 0 of the stroke page** being read.
`tests/npno_keyup_test.cpp` holds the meter to 114 rows of the SMP image and the
lookup and level to 270 of the ARM's, both made by `tools/ns4_keyup_oracle.py`.
Still open: the lookup's branch on
note state +0x18 and +0x1C; the halving of the rate at ctx +0x48 == 2; whether L sees
the KB ZONE fade, and the key-up takes it; whether two strikes of one key under the
pedal share one key-up; how much earlier than playback the SMP changes page.

Not decoded: record +0x02..+0x07 and +0x2C..+0x75 (a second pair of frame
positions, and 16 entries that look like levels), and the header
between the key map and the channel count. Stroke kinds in the corpus: 0
(sustain) in 82 of 82 files, 2 (key-off release) in 78, 1 (damper) in 45. No
zone plays kind 1. On the hardware it is the extra first voice of grands and
uprights, and the SMP holds that voice at gain 0 (nd-matrix-1
`docs/research/smp-slew.md` s6, `piano-extra-voices.md`). The 35 000 Hz rate comes from nd-matrix-1 and is not checked here. The
release velocity bounds go above 127, and their scale is unknown.

**Corroborated by a third implementation** (2026-11-25). od Stage 0.1.0
(odxmusic, a HISE/JUCE instrument that reads the Nord Stage 4 library) has a
native `.npno` decoder (`FUN_1407898a0`, found by its error strings: "no CNSP
container", "bad stroke directory", "damaged stroke record", "bad block size").
Its Ghidra decompilation reads the same layout as `tools/npno_decode.py`:
channels at body + 0x61E, per-key stroke counts at body + 0x622, key map at body +
0x8C (128 bytes), stroke records 0x76 apart with a bounds check of
`n * 0x76 + 0x732`, and a 64-frame overlap between pages. These are facts about
the format, read from the decompilation. None of od Stage's code was copied.

What the earlier paragraph says about the engine still holds. The file supplies
the samples, not the Nord's pedal and resonance modelling.

### Categories — samples, piano types and patches, read (2026-12-12, patches 2026-12-15)

`source/nsmp/category.hpp`, held to the OS image by `tests/category_test.cpp`.
The program browser groups by them.

**Samples.** Every `.nsmp3` / `.nsmp4` of the library carries a top-level `cat`
section (version 7, 8 bytes) between `hdr` and `map`: byte 0 the category, byte
1 the sub-category, bytes 2..7 zero in all 816 files. The names are the tree the
firmware builds in its static initialiser at 0xC0047A00..0xC0048200 (19 records
`{id, subs, count}` at object +0x76C, long and short names at +0x51C, sub-names
at +0x5B4), rebuilt by tracking its stores: Undefined, Bass, Drums,
Accordion/Harm, Effects, Guitar/Plucked, Organ, Percussion, Piano, Strings,
Synth, Choir, Brass, Orchestral, Misc, User, Mellotron, Rhythmic, Wind, each with
its subs. The display name is `<category> <sub>`, or the category alone where
the sub-name is empty. VERIFIED: 816 of 816 decode (21 pairs), and for the 195
samples of `Nord Stage 4 Factory Restore RevK v1.66.ns4b` the name equals the
`Samp Lib/<folder>/` Nord files them under, 195 of 195. Not traced: the
instruction that reads the `cat` bytes.

**Pianos.** The sound family is the byte at CNSP body + 0x18
(`npno::kSoundClass`), on 5.x files as on 6.x: the loader at 0xC00B85B0 copies
four header bytes to +0xEA2 whatever the CNSP version, and 0xC00B8990 stores
+0xEA2 to +0x6424. The getter at 0xC023C270 gives the type `table[family - 1]`
from the u32[16] at file 0x444CE8, Misc past its end; the labels are the
pointer table at 0x2472E4: Grand, Upright, Electric, Clav, Digital, Misc.
VERIFIED: 82 of 82 pianos carry a family, and the 38 `.npno` of the same backup
sit in the `Piano/<type>/` folder their family gives. The 22 5.x files are not
in the backup (ASSUMED, strongly: their families are consistent with the 6.x
ones).

**Trap.** nd-matrix-1 reads the piano type from the CBIN header word at file
0x0C. It is the slot the instrument wrote at install: 54 of the 82 files hold
0xFFFF there (the Piano Library downloads, every 5.x file, the XL variants),
and Ballad EP2 and Silver EP hold 5 (Misc) where the firmware types their
family 15 as Digital.

Not decoded: CNSP body +0x19 (a model within the family?) and +0x1A.

**Programs and section presets.** The category of a `.ns4p`, `.ns4n` or `.ns4y`
(the Stage 4's Cat sort) is the byte at 0x10 of its CBIN header, after the bank
and slot. The names are the set the constructor at 0xC0246AAC makes for a kind
of patch, each name stored at slot `code` of the set: the getter at 0xC0247368
is asked for set 1 by the organ presets, 2 by the piano presets, 3 by the synth
presets; any set past 2 has the same 23 names, Piano Acoustic to User. The test
reads the pairs (code, name) back from the constructor's instructions. VERIFIED:
the 864 factory programs and presets all carry a code of their set, and the
names agree with it (Felt Upright 9 Piano Acoustic, Finger Bass 1 Bass, Wah
Clav 1 27 Clav). Of 1151 programs, bundles included, one has none: "its a Wave",
code 17, which the piano and organ sets call `<None>`. ASSUMED: programs use the
third set (the call that gives it to them was not traced; all 22 other codes
they hold are in it). Not traced: the instruction that reads the byte.

### PIANO SELECT's TYPE key — run on the ARM (2026-12-16)

`tools/ndm1_piano_type_oracle.py` works the real TYPE key, MODEL's dial and the layer buttons over a piano
list it fills, OS v1.66 (`source/plugin/PianoTypes.h`, `tests/piano_type_test.cpp`).

- VERIFIED: TYPE goes round Grand, Upright, Electric, Clav, Digital, Misc and skips a type without a
  piano; it lands on the last piano chosen in the type, by the dial or left by TYPE, on either layer,
  else on the type's first. A layer put in focus is not a choice. With no piano at all it does nothing.
- ASSUMED: a piano a program, a preset or a project brings is a choice only once TYPE leaves it, as a
  layer put in focus; loading one was not run.
- ASSUMED: a click on an arrow goes to its type by the same rule, and does nothing for a type without a
  piano (the Stage has LEDs there, nothing to press); TYPE on a layer without a piano goes to the first
  type that has one (the Stage's layer keeps a type then).
- A type's first piano is the first in the plugin's list, by name; on the Stage it is its library's.
- MODEL's dial stays inside the type on the Stage; the plugin's goes through every piano.

### PSTICK/RNG's ranges — the firmware's list (2026-12-17)

- VERIFIED: the ten choices are ±1, 2, 3, 4, 5, 7, 10 and 12 semitones, then +2/-12 and +2/-24: their strings
  at `bank0_CODE.bin` 0x2D3478, whose bytes 0xA1 and 0xA3 are a plus-minus and a slash in its fonts
  (0xC029E0AC). nd-matrix-1 reads the last two as -12 and -24, an inverted stick; so did this plugin.
- The bend itself at those two was read from the text, not run. PIANO has no such parameter: 2 semitones.

### The value of a turned knob — the firmware's names and texts (2026-12-17)

`tools/ndm1_knob_texts_oracle.py` reads them from the booted ARM's memory, OS v1.66, into
`source/plugin/KnobTexts.h`; `rack::knobHint()` shows them on the MENU display.

- VERIFIED: each knob and fader has a name and a text for every position (0.0 to 10.0, dB, Hz, bpm,
  semitones). The LFO's amount, the filter's RES/FREQ HP and the amp's MID have a second one.
- VERIFIED (manual p. 12, and pp. 36, 42 for the arpeggiator's RATE and DELAY's TEMPO): the hints are on the
  Program display, whatever the section.
- By the disassembly only: LFO MOD AMT is in semitones with PITCH, RES/FREQ HP is "HP Frequency" with LP+HP,
  the amp's MID is "Filter Resonance" with LP24 and HP24. Not seen on a display.
- ASSUMED: MASTER LEVEL, which the firmware has no text for, reads 0.0 to 10.0 as printed around it; the
  hint leaves after 1.5 s.

### Section presets — `.ns4n`, `.ns4y`, the whole section in each (2026-12-15)

Read by `tools/ns4_decode.py` and `source/ns4/program.h` on the program's own
layout (`tools/ns4_layout.json`).

**File.** The program's container (CBIN header, u32 BE version at 0x2C, chain of
length-prefixed blocks, CRC-32 of 0x2C..EOF), holding one section's blocks byte
for byte:

| | Size | Version | Blocks |
|---|---|---|---|
| `.ns4n` | 195 bytes | 2.02 (Rev H), 2.03 (RevK) | `piano`, `pianoA`, `pianoB`, `pianoAFx`, `pianoBFx` |
| `.ns4y` | 541 bytes | 2.07 (Rev H), 2.08 (RevK) | `synth`, `synthA`..`synthC`, `synthASound`..`synthCSound`, `synthAFx`..`synthCFx` |

The Rev H versions go with program 3.09 and the RevK ones with 3.13: the legacy
Amp Sim/EQ conversion applies to the former. VIBRATO's DLY raw 0 read as 7 does not:
all 72 layers in DLY mode of Nord's own RevK presets kept it. VERIFIED on the 480
RevK presets and the 480 Rev H ones: framing, CRC, and every layer present in
every file. ASSUMED: no other version exists.

**One layer or the section.** The whole section, always. Scene I lights more than
one layer in 23 of the 96 piano presets and 127 of the 384 synth ones; in 5 it
lights none.

**Which layer a load onto a single layer takes.** The first one scene I lights, A
when it lights none. It is A for 478 presets and B for two. Read in the OS image
(v1.66, base 0xC0000000) and held by the programs:

- 0xC00FFFE4 pairs the layers: it reads the preset's scene I enables (0 counts as
  A) and, for a single-layer load, gives the first lit one to the target.
- 0xC01055C8 copies it and lights the target. The fields copied come from the
  masks of 0xC00FF914 (synth) and 0xC00FFBAC (piano): the layer's own blocks (the
  layer, its sound, its effects; KB ZONE and OCTAVE SHIFT are in the first), never
  the section's. So LEVEL, PAN, their Morphs and the section's KB HOLD stay.
- 0xC0106DA8, after every preset load, puts GROUP off (piano or synth), the
  synth's multi-layer filter, arpeggiator and LFO, and the GLOBAL of COMP, DELAY
  and REVERB.
- The factory programs name the preset each layer came from, by hash, with how
  many layers it set: the ones loaded onto B or C alone hold the preset's layer A
  (about 40), and B's for the two that light B alone. LEVEL equals the preset's in
  170 of 183 section loads and 2 of 30 single-layer ones.

nd-matrix-1 (`cbin-and-presets.md` 5.6) says layer A: wrong for those two. The
manual (pp. 42-43) gives the target: the focused layer.

**In the plugin** (`importPreset`, `importStagePreset`):
as the Stage, onto the focused layer of the preset's section, with that section's
GROUP and every GLOBAL off (the user's decision, 2026-12-15). The other layers'
settings do not move. Two departures: a layer's KB HOLD goes
off when the preset's is off and stays otherwise, as the section's flag has no
parameter here (ASSUMED); and a preset whose sound is missing, or whose wave is
not ported (5 of 384: BroStep LdBass, Dist Sub Whl, House Keys 1, Sub Sine Atk Bs,
Sub Sine Pad), is refused and named with nothing changed, where a program loads
the layer at LEVEL 0: LEVEL is not the preset's, and the next one would stay
silent.



Published numbers used to seed the DSP. Every entry names its source and its
confidence. Nothing here is tuned by ear yet — these are hypotheses for the
measurement bench to confirm or replace.

### The Master Clock — what stays open (2026-12-16, patch-nav ticket 21)

Read in the firmware: the subdivisions, their names and multipliers, the arpeggiator's grids, DELAY's time.
ASSUMED, each named where it is used:

- the clock's word is 0 on the beat (nd-matrix-1 OQ36: what writes it is not traced), `source/fx/master_clock.h`;
- the arpeggiator's position moves 2^19 units a quarter note (OQ39), and its updater is called as often as the
  free clock's tick, `source/synth/arp.h`;
- what a host does that a Stage cannot: a stop lets the clock run on, a start or a move of an eighth of a
  quarter note is a jump, `source/fx/master_clock.h`;
- DELAY's synced time is scaled as its free one, `source/fx/delay.h`;
- TAP is the mean of a run of taps, `source/fx/master_clock.h`.

Keyboard Sync is the firmware's since the ARM's reset was run (`tools/ndm1_clock_reset_oracle.py`,
`tests/golden/clock_reset_arm.h`): stored 0 Off, 1 Soft, 2 On; the position goes to 0; Soft needs a quarter note
or more, either way, from where the last key went up; a MIDI clock that runs is never restarted. Still open:

- ASSUMED: a host that plays counts as that running MIDI clock;
- which keys count is read, not run (listeners 0xC01215C0, 0xC0121754, 0xC01243DC; their switch 0xC011E0DC,
  0xC011F0B0): those of a layer whose ARP, LFO or MOD 1 (on, and A-PAN, TREM, WAH or PUMP) is on MST CLK. DELAY's
  MST CLK alone does not count. A switch turned while the layer's keys are down acts there at the next first key;
  the firmware takes the layer out at once when it goes off (0xC011F158), and what it does when it goes on is
  not read;
- an arpeggiator on MST CLK takes its first step from the Master Clock alone: its KB SYNC and its RUN restart the
  layer's own clock, which the pattern is then not on (0xC02421FC; a first key VERIFIED by a run, RUN read). That
  contradicts the manual (p. 37), where each layer's KB SYNC decides whether its arpeggio follows a restart.

### The synth's held keys — what stays open (2026-12-17)

`tools/ndm1_held_keys_oracle.py` runs the ARM on MONO, LEGATO and their priorities with the pedal, and on a
layer or the section put out. Still open:

- what the DSP does with the velocity of a LEGATO key: the ARM sends the new key's, the plugin keeps the
  first's;
- the second voice MONO and LEGATO start with the first key (low byte `0x21`): the plugin plays one;
- KB HOLD under MONO, LEGATO, LO and HI: not run. ASSUMED: a key it holds counts as down;
- under LO and HI the ARM lets the keys the pedal held go from the lowest up, each handing the voice to the
  next within one pass. The plugin goes straight to the last of them; the golden keeps that state alone;
- a layer put out: run in poly, on layer A;
- a key struck after VOICE moved to MONO or LEGATO over keys still held in poly: the ARM starts no voice for it, and
  under LO and HI one that outranks them ends them too, which leaves silence. The plugin plays it. The rest of that
  switch is the ARM's (`tools/ndm1_voice_switch_oracle.py`, 264 scenarios): each voice ends with its own key, and
  MONO's goes back by the priority its key was struck under.

LAST keeps no order of the keys. The note-off (`0xC01DF800`) goes back to the note played before the one that ends,
if its key is down, and to the highest key down if not. Each note played, in POLY and on going back too, moves the
last note (`0xC056374C`, a word a layer) into the one before (`0xC056378C`): so after one going back, with no key
struck since, the next is to the highest. Read in the code, and run on 20 phrases of three to six keys in drawn
orders, the pedal in 8, in MONO and LEGATO under each priority. ASSUMED: a key no zone of a sample
answers moves neither word.

GLIDE's law is the DSP's (`tools/ns4_glide_oracle.py`, ANALOG's core). Still open:

- strip word 52, the share of a glide's length in its rate: ASSUMED never written (none of the ARM's messages
  over a reset, the voice modes, GLIDE and keys);
- the voice's own word the DSP adds to the knob's: 0 in the runs, its writer not traced;
- the same note struck again on the way keeps its span on the DSP, and takes a new one in the plugin;
- SAMPLES: ASSUMED the same law.

### The synth's envelopes — what stays open (2026-12-16)

Where DECAY ends was read by a run of the ARM's words on PNO core 2 (`tools/ns4_decay_oracle.py`,
`source/synth/adr.h`). Seen in the same runs and not ported:

- DECAY moved under a held key. The firmware's word reaches the voices that sound: DECAY 32 moved to 127
  brings a fallen level back to 1 in some 0.1 s, 127 moved to 32 lets a held one fall (the tool prints both, no
  test holds them). Here a note keeps the DECAY of its note-on.
- The word's smoothing, under 3 000 passes (0.14 s): a key struck within it after a program change falls to a
  threshold still on its way. Here the settled one applies at once.
- SAMPLES: the ARM sends the same words on a program in that mode ("Marcus Solo J3": the recall's and every DECAY
  value's, by the tool's first half). ASSUMED: its voices' decay ends on them as ANALOG's; the core was run to a
  decay's end on ANALOG only.
- Layers B and C: the ARM's words were read there at DECAY 126 and 127 only, and the core was run on layer A.
- The level byte (DM 0xC1DDC) that the voice allocation reads: its sign bit is set while the attack runs, and the ARM
  reads that as 127. `docs/synth-spec.md`, "Level byte L".
- **SAMPLES: the attack a sample slows at low velocity.** Ported 2026-12-17 (`nsmp::SoftAttack`, `adr.h` `attackIndex`).
  At a note-on the core (pc 0x1204BC) reads a word of a table the ARM fills, 129 a layer slot from DM 0xB16C2, by the key word's note
  (OCTAVE SHIFT in it) less 60 plus 64; bits 16..23 are the attack index m of velocity 0. The index played is the knob's
  w if it is not below m, else floor(m + (w - m) G / 128), G the key byte. ANALOG has m = -64, where the velocity drops
  out (`tools/ns4_attack_oracle.py`). A `.nsmp4` carries m in its `sty`: bytes 82, 83 and 84 less 64, at entries 40, 64
  and 88, two lines between them, if byte 88 is not 0; else m = -64 (0xC01C1F4C..0xC01C2070). VERIFIED by a run from the file to the core
  (`tools/ns4_sample_attack_oracle.py`): the ARM's own loader, the edits that choose the sample, its table (equal to the
  law on the 35 files that have the flag, 7 others and 5 patched copies), then the core's levels over the whole attack. One
  thing is stubbed: the harness has no library index, so the lookup of the sample's number answers the file loaded.
  35 of the 583 `.nsmp4` have the flag (the Supreme brass, 4 basses, 5 pads, Flute Multi, Saxophone, Trumpet, Marimba 1,
  Sun Drum, Thaigong); the 548 others have 0 in all four bytes.
  - ASSUMED on layers B and C: the run is layer A's.
  - The key byte is the plugin's own: SAMPLES reads the Wave 2's curve of the velocity (the user's choice of 2026-12-13,
    `w2::keyWordVelocity`), 27 at velocity 40 and 82 at 80 where the Stage 4 has 12 and 58. A soft note's attack is so a
    little shorter here than on a Stage 4 at the same MIDI velocity; at the same key byte the two are equal.
  - With the amp's SUSTAIN on, the Wave 2's envelope plays and takes no sample's attack (the Wave 2 has none).
  - `.nsmp3` (an older `sty` of 24 bytes, refused by the Stage 4) is not read for it.
- **SAMPLES: a sample's release along the keyboard.** Bits 8..15 of the same words are added to the amp's release index
  (EMPIRICAL); for a sample they are `sty` bytes 79 to 81 less the largest of the three, along the same two lines (VERIFIED,
  same run: the words only, checked by the tool and not in its golden). Not ported: the 117 `.nsmp4` whose three bytes differ release alike at every key here.
- Bits 24..31 of those words (`sty` bytes 85 to 87) and the second set of tables (DM 0xB19C8) enter a gain of the velocity
  (listing); not traced, not ported. The three bytes are 127 on 349 files; 234 have others, the 35 above among them: their level
  by velocity may still differ from the Stage 4's.
- Layers A, B and C use the table's slots 0, 2 and 4. Slots 1, 3 and 5 keep the 0 of the start, which would scale
  the attack; nothing seen in these runs reads them, and what they serve is not known.
- In ANALOG the attack was run on one program ("Smooth Lead"), note 60, layer A; on layers B and C only the ARM's words
  were read. 223 edits, KB TOUCH and the envelopes' VELOCITY among them, leave the table alone (run). The menus'
  MIDI and aux keyboard velocity curves were not tried: ASSUMED to act on the key byte only, which the attack
  reads on the 35 samples above and nowhere else.

## Rotary — 122-style cabinet

Source: setBfree `whirl.*` parameter defaults, as documented in the
[setBfree(1) manual page](https://manpages.debian.org/testing/setbfree/setBfree.1.en.html).

This project is personal and never distributed, so licence compatibility is not
a constraint on it. setBfree's `whirl.c` is fair game to read, port or lift
wholesale — it is the most mature open Leslie model available and re-deriving
it from scratch would be spending time to get a worse result.

| Parameter | Published | Converted |
|---|---|---|
| `whirl.horn.slowrpm` | 40.32 RPM | 0.672 Hz |
| `whirl.horn.fastrpm` | 423.36 RPM | 7.056 Hz |
| `whirl.drum.slowrpm` | 36.0 RPM | 0.600 Hz |
| `whirl.drum.fastrpm` | 357.3 RPM | 5.955 Hz |
| `whirl.horn.acceleration` | 0.161 s | exponential time constant |
| `whirl.horn.deceleration` | 0.321 s | exponential time constant |
| `whirl.drum.acceleration` | 4.127 s | exponential time constant |
| `whirl.drum.deceleration` | 1.371 s | exponential time constant |

`whirl.horn.brakepos` / `whirl.drum.brakepos` default to 0, documented as
"free-stop". A real 122 has no brake, so Stop is modelled as coasting to zero
and halting at an arbitrary angle.

### Open questions for the bench

- **Drum acceleration of 4.127 s is long.** Three time constants is over 12 s
  to substantially reach speed, against a folk description of "a couple of
  seconds". Plausible if the ear stops tracking after the first two constants,
  but unverified. Highest-priority measurement.
- **Definition of the constant.** Confirmed as exponential by the manual page
  wording, but the reference implementation may scale it. Fit against a real
  ramp before trusting the absolute value.
- **Crossover frequency.** Commonly cited at ~800 Hz, 12 dB/oct, passive.
  Not yet sourced to a service manual.

### Conflicting figures seen elsewhere

Forum reports quote "0.5 s horn / 1.2 s bass acceleration" and, separately,
"5 to 8 seconds" for a full speed transition. The first is consistent with the
horn constant above (3 tau at 0.161 s is roughly 0.5 s) but not with the drum
one. The second likely describes a belt-tension service adjustment rather than
stock behaviour. Both are unsourced; treat as noise until measured.

## Rotary — microphone positions

The Nord Electro 7 exposes three rotary microphone positions, described as
varying both the perceived movement and the tonal character, from "punchy and
present" to "smooth and open"
([Nord Electro 7 product page](https://www.nordkeyboards.com/products/nord-electro-7/)).
Useful as a design target for the mic model: the parameter should change
Doppler depth and comb character together, not just EQ.

## Sound references

- [Nord Electro 7 sounds page](https://www.nordkeyboards.com/products/nord-electro-7/sounds/)
  — official audio demos of the Nord's own effects chain.
- [Nord downloads](https://www.nordkeyboards.com/downloads/) — free manuals,
  which are the authoritative source for workflow, parameter ranges and model
  names.

## PIANO ON and SYNTH ON

Manual pp. 18, 23, 27: the section's ON button turns it on or off. VERIFIED on OS v1.66 with nd-matrix-1's
ARM harness (unicorn), 2026-12-16:

- A program stores the section's switch (`common.sectionEnablePno_I`, `common.sectionEnableSyn_I`; ids 0x9B,
  0x9C) apart from its layers' (`piano.layerEnablePno_I`, `synth.layerEnableSyn_I`; ids 0xB4, 0xA1). A layer
  plays a key when both are on (nd-matrix-1 `engine-routing.md`, section 2), so off and on again restores the
  layers as they were. No layer stored on is layer A (section 7).
- Off, a section starts no key. Nothing is sent to its voices: the words are the same with the switch on and
  off, a held key's note-off still goes out at its key-up, and the note KB HOLD keeps stays (manual p. 36), a key
  played meanwhile included, which does not end it. PIANO the same.
- A layer's button pressed while its section is off turns the section on with that layer alone, focused, whichever
  layers were set on (SYNTH: A and B set on, SYNTH off, A pressed: A alone; a press held longer the same). SYNTH
  ON alone brings both back. Run on the whole machine, its keys pressed through the matrix (nd-matrix-1
  `arm_screens.py`, the matrix read as `firmware-gesture-timings.md` section 4 has it), 2026-12-17.
- SOUND INIT leaves SYNTH's switch and its layers' as they are, off or on (same run).
- With the section off its layers' lamps do not show which are set on: what the machine sends its lamps is the same
  bit for bit with A, with B and with A and B, and the lamps that tell B from A and B once SYNTH is on are all out.
  Same run. That the layers' lamps are dark is INFERRED from that: which lamp is which bit is not read.
- A PIANO layer's own ON, put out, does what the section's does: its handler (ids 0xB4, 0xB6) writes the layer's
  zone byte, which lets keys start, and sends the DSPs nothing (VERIFIED, 2026-12-17). That a held piano note
  then sounds on at its LEVEL is INFERRED: the harness has no piano loaded, so no piano voice ran.

ASSUMED: PIANO's buttons and lamps as SYNTH's; a sound opened from a list or a section preset turns the section on,
so that it is heard, as it lights its layer, with the other layers it had on; a running arpeggiator goes on with the
keys it holds. The MENU display and the browser, this plugin's own, show a layer lit when both switches are on; a
click on a dark one turns its layer on, with the section off as its button does, and choosing a layer there moves
the focus alone. The manual says a preset chosen by MIDI does not turn the section on (p. 56), and the plugin has
no such message.

Not built: the ON button held for half a second, SOLO (the other sections off).
