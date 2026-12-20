# Can NW1 read npno audio?

Type: research
Status: resolved

## Question

How far does the working NW1 block decoder get on `.npno` audio?

`tools/nsmp_decode.py` now decodes the Nord Sample Library. `.npno` shares the
CBIN envelope, and OpenNord records that legacy `.nsmp` decodes "via the same
NW1 family codec". Twenty-one `.npno` files sit in the user's Downloads folder,
including every Electric piano and both Wurlitzers.

Do, in order:

1. Walk the CBIN sections of an `.npno` and report the section tags, versions
   and sizes, the way the tool already does for `.nsmp`.
2. Locate the audio body inside the CNSP container.
3. Run the existing block-header parser over it. Report what the first block
   words decode to: sample counts, filter orders, bit widths. Are they in valid
   ranges, or nonsense?
4. If the headers look valid, run the predictor and check amplitude against any
   peak-like field.

**A negative result is a real result here** and must be reported as precisely as
a positive one: which step failed, and what the bytes looked like where it
failed. OpenNord attempted this and stopped, so failure is the expected outcome;
the value is in knowing exactly where the wall stands.

Do not attempt to defeat encryption. If the audio body turns out to be encrypted
rather than merely a different codec variant, say so and stop.

## Answer

Measured 2026-08-14 with `tools/npno_probe.py`, written for this ticket and
reproducing the result on any file. **The NW1 block decoder gets nowhere on
`.npno` audio — but the body is not encrypted either.** The wall is a different
codec, and it stands at step 3.

Corpus: 26 `.npno` files in Downloads (the 21 the ticket counted, plus five
duplicate `(1)` copies), spanning container versions 520, 530, 600, 610, 620
and 630 — every Electric piano, both Wurlitzers, the Clavinet, the DX pair, the
DigiGrands, the Electric Grands.

### Step 1 — container: readable, and it is not a section list

The CBIN envelope parses with the existing code. On `EP1 Deep Timbre Lrg 6.1`:

```
CBIN fmt=1  type='npno'  version=610  size=12442702  body=0x2C
CBIN CRC-32 @0x18: 0b89090c
inner tag @0x2C: b'CNSP'   ver @0x30: 0x0464   CRC @0x32: 4ff9357a
```

Read differentially across all 26 files rather than guessed from one:

- **`CNSP` sits at 0x2C on every 6.x file**, followed by a constant `0x0464`
  and four bytes that vary per file with no relation to file size — a second
  CRC, not a length. The 5.x files (520, 530) do **not** have `CNSP` at 0x2C;
  their body starts elsewhere, so the legacy generation is a separate layout.
- `0x0464` repeats at 0x42, ahead of a small enumeration that tracks the
  instrument family: `02` for EP1–EP9, `03` for both Wurlitzers, `04` for the
  Clavinet, `0e` for the DX and DigiGrand files, `0f` for Ballad EP and Hybrid.
- The name block at 0x48 holds `"EP1 Deep Timbre#Stage MK1 Lrg"`, the short name
  at 0x68, and a description at 0x88 (`"1978 Stage Mk1"`).
- The per-note key map starts around 0xB5 and is plainly visible: an ascending
  run 35, 40, 45, 50, 55, 60, 65, 67, 70, 72, 75, 80, 85, 90, 95, 100, 107, each
  value repeated, which is the sampled-root layout the references already
  record as mapped.

**But `.npno` is not framed as a flat `[tag][version][size]` section list.**
`walk_sections` under modern framing yields **zero** sections; under legacy
framing it yields one bogus `'CNS'` claiming 6 574 073 bytes of a 12 442 702-byte
file — an artefact of reading `CNSP` three bytes at a time. This is the first
substantive structural difference from `.nsmp`: there is no `stk` chain to walk,
so there is no per-stroke header to find an audio offset relative to.

### Step 2 — audio body: located by entropy, since nothing names it

With no section table, the body was located statistically. Entropy over 4 KB
windows sits at 4.3–4.5 b/B through the metadata, climbs from about 0x9000, and
oscillates between 4.5 and 6.7 thereafter — the low/high alternation of a
block-structured compressed stream. Over the last megabyte it reaches 7.775.

### Step 3 — block headers: nonsense, everywhere, and this is the wall

The NW1 header parser was run **at every 4-byte-aligned offset in the whole
file** — 3 110 675 offsets — for both channel counts and both codec-3 and
codec-4 word packings. Not at a guessed base: everywhere.

| variant | longest chain | ≥8 blocks | ≥20 | ≥50 | ≥200 |
|---|---|---|---|---|---|
| ch=1 codec4 | 24 (`bad-order`) | 26 569 | 89 | **0** | **0** |
| ch=2 codec4 | 26 (`sentinel`) | 24 267 | 40 | **0** | **0** |
| ch=1 codec3 | 24 (`bad-order`) | 26 569 | 89 | **0** | **0** |
| ch=2 codec3 | 22 (`bad-order`) | 24 066 | 19 | **0** | **0** |

A 12 MB NW1 body would need **thousands** of blocks and would consume its
payload to within 0–4 bytes, which is exactly the test that validated the
`.nsmp` decode. The longest chain found anywhere is 26 blocks and it dies on an
out-of-range filter order or a false sentinel.

The `≥8` column is the control that makes this conclusive rather than merely
disappointing. A random 32-bit word clears the per-word check about half the
time (the order field only has to land under 8), so chains of 8 should appear at
roughly 0.5⁸ ≈ 0.4 % by chance; the observed 26 569 / 3 110 675 = 0.85 % is the
same order of magnitude. **Every chain found is consistent with coincidence.**
The first block words at any candidate offset decode to counts, orders and
widths that are individually in range and collectively lead nowhere.

Confirmed on a second file (`Wurlitzer 1 6.3`): longest 22 blocks, zero at ≥50.

### Step 4 — not reached

The predictor was never run: step 3 never produced a header chain worth
feeding it.

### Not encrypted — so the ticket's stop condition does not fire

This is the finding that changes what a future attempt should do. Three
measurements on a 1 MB mid-body sample, against an `os.urandom` baseline taken
in the same run:

| sample | entropy | chi² vs uniform | zlib residual |
|---|---|---|---|
| `os.urandom` baseline | 7.9998 | 230 | 100.0 % |
| EP1 Deep Timbre 6.1 | 6.8964 | 3 172 612 | 81.1 % |
| Wurlitzer 1 6.3 | 6.7096 | 4 574 198 | 77.5 % |
| Clavinet D6 6.1 | 6.9343 | 2 694 303 | 82.1 % |
| Silver EP 5.2 | 6.8369 | 4 256 884 | 79.0 % |

Chi-squared runs **four orders of magnitude** above the uniform expectation, and
zlib still removes a fifth of the bytes. Encrypted output cannot look like this.
The body is **compressed and unencrypted**, on both the 6.x and the legacy 5.x
generation.

### Where the wall actually stands

Not at encryption, and not at the container. It stands at **an undocumented
block framing**: the audio is compressed with something whose header layout is
not NW1's `[count:14][order:4][width:4]` word. Whoever attacks this next should
start from the framing, not from the container — and should know that the
`.nsmp` decoder contributes nothing but its predictor bank, which may or may not
still apply.

### Cross-checked against OpenNord — whose two notes disagree, and the
### measurement settles which one is right

Read after the measurement, so it is a check rather than an input.
`docs/NPNO-AUDIO-ASK.md` and `docs/NPNO-RECORDING-RECIPE.md` in OpenNord tell
different stories, and only one survives contact with the scan.

**`NPNO-AUDIO-ASK.md` claims the framing is known and the coefficients are the
gap.** Its words: the audio "is stored in Nord's NW1 sample codec", the decode
path "lives DSP-side", the coefficient table "is absent from every firmware
image" and is loaded to DSP RAM at boot, and — explicitly, under *What NOT to
spend effort on* — "Treating the codec as the gap — it isn't; the missing data
is the DSP coefficient table, **not the algorithm framing**."

**`NPNO-RECORDING-RECIPE.md` says the opposite in its first line.** Its stated
goal is to capture ground-truth PCM from hardware "so we can pin the CNSP audio
codec's **exact block-header layout** by correlation", and it calls this "the
only reliable unlock". You do not correlation-attack a layout you already have.

The scan sides with the recipe. If the `.nsmp` framing applied and only the
predictor coefficients were missing, the header chain would still parse and
consume the body — headers are read before any coefficient is used. It does not
parse, anywhere, at any alignment. **The framing is genuinely different, not
merely uncoefficiented.**

A mechanism that reconciles both notes: OpenNord's own tree carries
`src/lib/ns4/nw1-fir.generated.ts`, 42 KB of FIR data. A FIR- or transform-based
DSP variant would not use the `.nsmp` block-LPC word at all, which is exactly
what was measured. "NW1" is then a codec *family* name covering two different
framings — a sample side this project decodes, and a piano side it does not.

**The operational consequence is the one that matters for ticket 04.** OpenNord's
unlock list is JTAG, a DSP RAM capture, an instrumented boot, or a community
drop — and its own recipe needs someone to play five named root notes on a real
CP80-loaded Nord into a line out. **Every route to the codec runs through
physical access to the hardware.** That is the same prerequisite as simply
sampling the instrument, which yields the engine-rendered sound instead of raw
samples, for less work. The codec attack is not merely unbounded; it is
*dominated*.

### What this does not change

`docs/references.md` already argues that a cracked `.npno` container would still
not hand over the Nord electric piano sound, because that sound is substantially
the instrument's engine — pedal-up and pedal-down layers, release samples, pedal
noise, velocity crossfades — rendered by firmware, not a self-contained recipe.
That argument is untouched by this result and is the more important one. This
ticket only establishes that the cheap route is closed: **there is no
five-line variant of the existing decoder that reads these files.**

Unblocks ticket 04 (*Electric piano content route*), which now chooses between
an unbounded codec attack and sampling hardware, with the codec attack measured
rather than assumed.

Tool: [`tools/npno_probe.py`](../../../tools/npno_probe.py) — run it on any
`.npno` to reproduce the table (`--quick` limits the scan to the first
megabyte).
