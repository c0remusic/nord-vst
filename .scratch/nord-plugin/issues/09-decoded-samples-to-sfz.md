# Decoded samples to SFZ

Type: task
Status: resolved

## Question

Turn decoded `.nsmp` content into something a sampler can actually load.

`tools/nsmp_decode.py` produces audio and reads the container, but the output is
loose WAV files. The Sample section needs a playable instrument, which means
walking the `map` section and emitting SFZ.

Do:

1. Parse the `map` section — the codec 3/4 unified 16-byte zone record gives
   root key, `keyLow`/`keyHigh`, `velMin`/`velMax`, zone mode, one-shot flag and
   the `globalID` that ties a zone to its `stk`. Global level and detune sit in
   the 6-byte prefix; per-note rows are 6 bytes on codec 3, 10 on codec 4.
2. Emit one SFZ per source file, with regions mapped from the zone table, loop
   points from the stroke region pointers (one-shot when loop-out equals end),
   and per-stroke `sample_rate` from the field at stroke offset `0x06` — which
   varies per stroke and is the recorded sample's own fine tuning, not a
   constant.
3. Batch over the 114 Synth and 14 Strings Analog files.

Two defects in the decoder to fix or accept along the way, both recorded in
`docs/references.md`:

- One stroke of fifteen in `Bwana Bass_G2` finds no valid audio start.
- The `peak` field offset is not universal — it reads as garbage in the Eminent
  file, which silently disables the amplitude validation the audio-start search
  relies on.

Unblocks the decision of how the Sample section plays content at all: a hosted
sampler fed SFZ, or an engine embedded in the plugin. That decision cannot be
argued sensibly until the content is in a standard format.

## Decision, 2026-08-14: the plugin reads `.nsmp` natively

Taken by the user once the content existed to argue over. **The Sample section
embeds its own player and reads Nord's files directly. SFZ is demoted to a
verification export** — useful for checking a decode in a third-party sampler,
not the path by which the plugin makes sound.

Four reasons, in the order they weigh:

1. **It removes the last risk ticket 08 could not close.** The shell
   architecture rests on hosted plugins publishing their parameters. Rhodes
   Anthology does, at 41. A hosted *sampler* is an unknown, and the Sample
   section exists to be driven from the Nord panel. Owning playback deletes that
   dependency for half the instrument rather than hoping about it.
2. **The expensive half is already built.** `tools/nsmp_decode.py` is verified
   three independent ways, and there are now **235 files as regression vectors**
   with the Python output as the golden reference. Porting a bit reader, a
   Pascal-triangle predictor and a block walker to C++ is small and testable
   against known-good output.
3. **Nord's files stay the single source of truth.** Measured expansion is
   **1.9×**: 502 MB of `.nsmp3` becomes about 1 GB of WAV. Native reading means
   no duplicate library, no conversion step, and no drift between a bank and its
   transcription — drop in a new Nord sample and it appears.
4. **Nord semantics survive.** The note table carries four zone indices per
   note, one per velocity layer, plus a per-note u24 pitch ratio where
   `0x100000` is unity. That is the mapping the instrument itself uses. SFZ can
   express velocity layers, but converting flattens a Nord-shaped structure into
   a generic one.

**It also made the loop fallback free** — which turned out not to be needed:
the region pointers were solved later the same day, see *The loops were right*
at the end of this ticket. A plugin that owns playback could have computed
period-aligned loops in memory at load time; instead it can use Nord's own.

**Scope note, recorded honestly.** This adds an engine to a project that decided
to host rather than build, and the map warns that proposals to add DSP deserve
suspicion. The justification: a sample player is not the DSP the map ruled out —
that was the rotary and the ~27 effects algorithms — and this ticket explicitly
left the choice open rather than settling it. What remains to write is a voice
pool, pitch interpolation, an amplitude envelope and looping: well-trodden work,
not research.

**Next**: port `nsmp_decode.py` to C++ under `source/`, with the 235 files as a
golden-file test corpus.

## Answer

Done 2026-08-14. [`tools/nsmp_to_sfz.py`](../../../tools/nsmp_to_sfz.py) walks
the `map` section and emits SFZ. **All three steps are complete.** The sections
below were written in order over the day and two of their conclusions were
later overturned by better evidence; each carries a marker where that happened,
and the corrections are at the end.

### The `map` layout, deduced from bytes and verified two ways

Nothing here came from documentation. The layout was read off two factory files
and then tested, per the `jun6v-format-preset-decode` discipline:

```
+0x0000   6 bytes     prefix — global level and detune
+0x0006   128 x 10    per-note rows, one per MIDI note (codec 4)
                        [0..2] u24 BE pitch ratio, 0x100000 == 1.0
                        [3..5] zero
                        [6..9] zone index per velocity layer (four)
+0x0506   32 bytes    zone-table header; byte 31 is the zone count
+0x0526   N x 16      zone records, N == number of `stk` sections
                        [0]  root key     [1]  key high   [2]  key low
                        [7]  1 (constant) [11] global id -> stk
                        [14] vel min      [15] vel max
+...      2 bytes     padding
```

**Check one — the length is predicted exactly.** `6 + 1280 + 32 + N*16 + 2`
gives 1560 for the 15-stroke file and 1656 for the 21-stroke file. Both are the
actual section sizes, to the byte. A wrong layout does not do that twice.

**Check two — the root keys agree across two independent structures.** The set
of root keys in the zone table equals the set read from the `stk` section
headers, on both files. The tool asserts this on every run.

A trap worth recording: `header[5]` is 15 in *both* files, which looks exactly
like the stroke count until you meet a file with 21 strokes. The real count is
**`header[31]`** — `0x0f` and `0x15`. Reading one file would have enshrined the
wrong byte.

The tool **refuses to emit** when the predicted length does not match, rather
than guessing offsets. A plausible-looking SFZ with wrong key ranges is worse
than none.

### Result on the two files that exist

| file | strokes | map | regions emitted | key span |
|---|---|---|---|---|
| `sample.nsmp4` (Bwana Bass_G2) | 15 | 1560, match | **15 / 15** | 0–108 |
| `eminent.nsmp4` (Eminent 310) | 21 | 1656, match | **21 / 21** | 0–108 |

Key ranges tile the keyboard with no gaps and no overlaps — 0–27, 28–33,
34–39, and so on up to 108. Velocity is a single full-range layer (0–127) in
both; the four per-note velocity slots all point at the same zone in
`sample.nsmp4`, and the note table in `eminent.nsmp4` does carry four distinct
indices per row, so genuine velocity layering exists in the format even though
neither of these files uses it across separate zones.

### Both known defects are fixed, and the fix came from the loop pointers

The two rough edges `docs/references.md` records are gone. Finding the region
pointers turned out to fix the decoder as a side effect, which was not the
expected outcome.

**The region pointers are not in samples.** They sit at `+0x12` (start),
`+0x1b` (loop-in), `+0x24` (loop-out) and `+0x2d` (end), u32 BE, nine bytes
apart, cumulative across the whole file. OpenNord documents them as
"per-channel samples". **They are 32-bit words of the compressed stream.**
`end - start` never equals the decoded sample count — the ratio wanders from
3.3 to 8.6 — but it tracks the compressed byte count divided by four across all
36 strokes of both files.

They pass an ordering test that random offsets would not: `start ≤ loop-in ≤
loop-out ≤ end` on **36 strokes out of 36**, with each stroke's start falling a
few words after the previous stroke's end.

**So the audio start can be computed instead of searched.** If `end - start` is
the compressed length in words, the audio begins `size - (end-start)*4 - 4`
into the section. Seeding the existing search there and taking the candidate
nearest the seed gives:

| file | before, fixed base 0x6C | after, seeded from regions |
|---|---|---|
| `sample.nsmp4` | 14 / 15 | **15 / 15** |
| `eminent.nsmp4` | 21 / 21 | **21 / 21** |

- **`stk[10] root=48` now decodes** — 610 blocks, 50 156 samples, slack 0. The
  stroke the fixed-base search could not find at all.
- **The peak field no longer matters.** The seeded search drops the amplitude
  test entirely: with the start localised to a few bytes, the structural test is
  decisive on its own. That is what makes the garbage `peak` in `eminent.nsmp4`
  a non-issue rather than a tolerated one.
- **Several strokes that already "worked" were quietly wrong.** Searching up
  from a fixed base finds the first *plausible* offset, which on some strokes
  is a few bytes early. `stk[3]` now yields 2391 samples where it yielded 2349,
  `stk[4]` 3945 where it yielded 3904. Those decodes were being truncated
  without any error.

### Loop points, emitted

A word offset cannot be turned into a sample index by arithmetic — blocks hold
a variable sample count at a variable bit width — so `decode_stream` records a
word-to-sample table while decoding, and the loop pointers resolve through it.
All 36 strokes produced in-bounds loop points.

> ⚠️ **Superseded 2026-08-14. Everything from here to the end of this section
> is a record of two wrong verdicts, kept because the mistake is instructive.
> The pointers are correct and loops now emit — see *The loops were right* at
> the end of this ticket.**

**They were then measured, and they are wrong. The SFZ ships without them.**

Two objective tests, neither needing an ear:

| test | a usable sustain loop | measured |
|---|---|---|
| splice discontinuity ÷ RMS of the looped segment | ~0.01 | **0.60** (Bwana Bass), **1.00** (Eminent) |
| loop length ÷ fundamental period | close to a whole number | 171.51, 137.78, 98.58, 156.67, … never near integer |

A splice as large as the RMS of the signal is a click on every cycle. The
period test is independent and agrees: real loops are cut at zero crossings a
whole number of cycles apart, and these are not.

The tell that pointed at the cause: on `eminent.nsmp4` **eight strokes of
different root keys produced the identical loop 1242 → 3932**, though their raw
relative word offsets differ (440, 437, 419, 420, …). They were all landing in
one block. So the table was rebuilt to interpolate *within* a block using each
block's own sample-per-word rate — and **both numbers were unchanged**, 0.60 and
1.00. Granularity was not the problem; the interpretation is.

So the pointers are located, they are internally consistent, they yield the
compressed length correctly enough to fix the audio start — **and their mapping
onto sample indices is still not understood.** Emitting them would ship an
instrument that clicks on every note held. `loop_mode=one_shot` is still written
where loop-out equals end, which needs no mapping; neither file has such a
stroke.

**Correction — those two tests were the wrong tests.** The user pointed at
[BartBral/Nord-Sample-Editor-Project-to-SFZ-Converter](https://github.com/BartBral/Nord-Sample-Editor-Project-to-SFZ-Converter),
which maps Nord Sample Editor project fields to SFZ opcodes. Its table includes
`m_loopXFadeLengthLong` → `loop_crossfade`. **Nord loops carry a crossfade.** A
crossfaded loop needs neither waveform continuity at the splice nor an integer
number of cycles — the player fades the two edges together. Both tests above
assumed otherwise, so neither one proves anything.

**A crossfade-tolerant test still says the points are not usable.** The audio at
`loop_start` and at `loop_end` is the same repeating region, so it should
correlate strongly however the edges are faded. Normalised cross-correlation
over a three-period window, against a control window taken mid-loop:

| file | loop-edge correlation | control |
|---|---|---|
| `sample.nsmp4` | **+0.310** | −0.018 |
| `eminent.nsmp4` | **−0.050** | −0.147 |

A correct loop gives 0.8 to 0.99. The bass file lands clearly above its control,
so the neighbourhood is roughly right and the exact offset is not; the string
file shows nothing at all. That is the signature of a word-to-sample conversion
accurate to within a block but not within a sample — enough to fix the audio
start, where a search then snaps to the exact byte, and nowhere near enough to
place a loop.

**So the decision not to emit them stands, on better evidence.** The yardstick
for a future attempt is the correlation figure, not the splice.

**And the yardstick is now calibrated, which makes it much sharper.** Searching
each stroke for the lag that maximises self-correlation returns the fundamental
period — 12 samples at root 102, 8 at root 108, 24 at root 90, matching
`rate ÷ f` exactly — at a correlation of **0.999**. So the method reaches 0.999
on this material when the offset is right. Against that control, +0.310 and
−0.050 are not "approximately right"; they are wrong.

**Two candidate word-to-sample models were then tested and both fail.**

| model | `sample.nsmp4` | `eminent.nsmp4` |
|---|---|---|
| block-boundary lookup | — | +0.036 |
| pure linear scaling by total samples ÷ total words | −0.525 | −0.007 |
| *reference: correct offset on this data* | *0.999* | *0.999* |

Refining the granularity was never going to help, because the error is not
granularity. **Something in the interpretation itself is wrong** — plausibly
that these four pointers are not start / loop-in / loop-out / end at all, whatever
OpenNord's `readStrokeLoop` names them. What they demonstrably *are* is a
reliable encoding of the stroke's compressed length, which is what fixed the
audio start and is worth keeping for that alone.

**The bar for the next attempt is 0.99, not 0.8.** Anything less is not a loop.

One further observation that may matter more than cracking the pointers: because
the sustain region is highly periodic, **a loop is seamless at any multiple of
the fundamental period within it**. Computing usable loop points directly from
the audio — find the stationary region, cut period-aligned — is a standard
sampler technique and would give a playable instrument without reading Nord's
pointers at all. That is a different deliverable from the one this ticket asked
for, so it is noted rather than done.

That converter does not help here directly and says so itself — it reads the
plain-text `.nsmpproj` project files, explicitly *not* the proprietary `.nsmp`
binaries, so it has the loop points handed to it. It is worth knowing for a
different purpose: multisamples the user records in Nord Sample Editor convert
to SFZ today, with crossfade and one-shot handling included. It does nothing for
the Nord factory library, which is what this ticket decodes.

### Step 3 is done — the content was a free download all along

Corrected 2026-08-14, later the same day. Step 3 was reported impossible for
want of files; that was wrong. The **Nord Electro 6 Sample Bank RevE** is a free
public download from Nord — 505 890 487 bytes, **233 `.nsmp3` files**: the
mellotrons, the Chamberlins, the solo strings, the NL2X basses. No hardware and
no account needed. The "two files on the machine" finding was true and the
conclusion drawn from it was not.

Every one of the 233 is **codec 3**, which is precisely the path this tool
computed but had never been able to test.

**It was wrong, and the guard earned its place.** The codec 3 layout had been
inferred from the codec 4 shape. First run: **0 of 233** accepted — the length
check refused every file rather than emitting 233 instruments with invented key
ranges.

Solved by sweeping the corpus. Codec 3 has **two** zone layouts, both replacing
codec 4's 32-byte header with a single count byte:

| layout | zone record | files |
|---|---|---|
| `codec3/rec11` | 11 bytes, no `key_low` — zones tile upward so the low edge is the previous zone's high plus one; `global_id` at [8] | 205 |
| `codec3/rec16` | 16 bytes, byte-identical to codec 4's record | 28 |
| `codec4` | 16 bytes behind a 32-byte header | 2 |

**A design change came out of this.** The `map` section version does *not*
select the layout — the same version number covers different structures. The
tool now tries each candidate and keeps the one whose zone table **reproduces
the root keys read from the `stk` headers**. A wrong split can coincidentally
predict the right section length; it will not reproduce fifteen specific root
notes. Layout is chosen on evidence, not on a version field, which is also what
lets a future variant be accepted without a code change to recognise it.

**Result: 235/235 layouts identified, 233/233 files converted, 4101/4101 SFZ
regions placed, no failures.** The Sample section has a real Nord library rather
than two demonstration files.
- **Whether the Eminent loop windows are musically right** — see above. It needs
  a listening test.
- **Codec 3** takes 6-byte note rows, which shifts every offset after the note
  table. The tool computes that path but no codec 3 file existed to test it, and
  it says so in its docstring.

### Where the source files were, and the risk

The two `.nsmp4` files were found in **a previous Claude session's scratchpad**
under `AppData\Local\Temp`. They are the only Nord sample content on the
machine and the sole inputs behind the decode that `docs/references.md`
documents as verified. A temp-directory cleanup destroys the evidence for that
claim. They have been copied into this session's scratchpad, which is no safer.
**They need a permanent home outside `Temp`, and that is a decision for the
user.**

## The loops were right — the test was wrong, twice

Settled 2026-08-14 against the 233-file bank, which is what made the difference:
the earlier verdicts were argued from 36 strokes in two files.

**Superseded 2026-12-16**: the loop is `[+0x24, end]`, stored already faded; see `docs/references.md`, *The loop points*.

**The mistake.** Both rejections measured **waveform continuity at the splice** —
first as a discontinuity ratio, then, more carefully, as a loop-edge correlation
with a yardstick calibrated at 0.999. The yardstick was correct. The quantity
was not.

**Nord loops are crossfaded.** `m_loopXFadeLengthLong` appears in the Nord
Sample Editor's project format, and this ticket's own notes had already recorded
it. The samples either side of the splice are therefore *not meant to match* —
the blend happens at playback. Both tests were rejecting a correct answer for
failing a property the format never claims.

**The valid test for a crossfaded loop is stationarity**, and the pointers pass
it comfortably. Over **230 looped strokes**, comparing 512-sample windows at
`loop_in` and `loop_out` against a control window taken in the attack:

| measure | at the loop points | control |
|---|---|---|
| `\|log(RMS_out / RMS_in)\|` | **0.189** | 0.897 |
| `\|ZCR_in − ZCR_out\|` | **0.0078** | 0.0157 |

Level 4.7× closer, spectral character 2× closer. That is a sustain region.

**Two structural confirmations, both from the enlarged corpus:**

- **744 of 744** loop points land *exactly* on a block boundary. Values that
  meant something else would not.
- `end − start` equals the compressed word count at a **median ratio of 1.0000**
  over **1031 strokes** (range 0.995–1.000), while the same span measured
  against decoded sample counts scatters from 0.081 to 0.868. The unit is
  settled beyond argument: 32-bit words of the compressed stream.

**What also dissolves**: the "loop length ÷ fundamental period is never an
integer" test. A crossfade removes the need for period alignment, so a
non-integer count is expected rather than damning. And the observation that
eight strokes shared one loop was a real granularity issue, since fixed —
resolution is now exact on every measured point.

`loop_mode=loop_continuous` with `loop_start` and `loop_end` now emit, with
`loop_mode=one_shot` where `loop_out == end`. The period-aligned fallback
recorded as a possible route is no longer needed.

**Lesson worth carrying**: calibrating a test is not validating it. A yardstick
can be perfectly calibrated and still measure the wrong quantity. Before
trusting a negative result, ask what property the format actually promises.
