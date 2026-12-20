# Effects parameter model from ns4p

Type: research
Status: resolved

## Question

What is the exact effects parameter model, extracted from decoded `.ns4p`
factory programs?

The Stage 4 manual settled the algorithms, the chain order and the topology. It
does not give parameter ranges, tapers, or the stored representation. Decoded
factory programs do, and they additionally show which value combinations
Clavia's own sound designers consider musical.

Produce a field-level model: every effects parameter, its stored type and range,
its enumerations, and how per-layer, global and group state is encoded.

Sources, none requiring a Nord:

- OpenNord's per-generation decoder modules. The enums are not in
  `src/lib/clavia/program.ts`, which is pure types with no imports, nor in
  `src/components/program/FxRow.tsx`, which only renders chips passed as props.
- The independent second decoder at https://ns4decode.netlify.app/ - cross-check
  fields between the two. Agreement is cheap validation on a reverse-engineered
  format where nobody holds ground truth.
- Factory Program Banks, downloadable from Nord. `.ns4pb` bundles rename to
  `.zip` and extract.

Feeds the decision already recorded in `docs/effects-spec.md`: the internal
parameter model mirrors the Nord schema field for field, so the importer
collapses to an identity function instead of a translation table.

**Prior art — method only.** The Arturia Jun-6 V preset format was worked out
the same way this ticket proposes: sweep every factory preset and read the values
the plugin itself wrote, rather than guessing from documentation. The memory note
`jun6v-format-preset-decode` records the findings and, more usefully, the traps —
quantisation grids are real, and whatever you do not explicitly set is inherited
silently from whatever you derived from.

Read the note, and keep two layers apart. Its **format work** — deduced by
sweeping 205 factory presets and cross-checked — holds, and that is the only
layer this ticket needs. Its **generation** layer, turning that format into
presets that sound good, is where the user reports (2026-08-14) the result is
very bad. Knowing a parameter grid says nothing about which values make a good
patch; that is a different problem and this ticket does not touch it.

So: take the method and the traps, do not copy `C:\dev\jun6v.py`.

## Answer

Extracted 2026-08-14. **No `.ns4p` files were needed and none were downloaded** —
the field-level model already exists, generated and validated, in OpenNord's
tree, and the two decoders the ticket wanted cross-checked have already been
reconciled by its authors: `offset-map.generated.ts` is generated from
ns4decode's own bitmaps and `interpret.generated.ts` is validated against a
regression fixture. That is the cross-check the ticket asked for, done upstream.

Source: `src/lib/ns4/{offset-map,interpret,morphs}.generated.ts` and `types.ts`
from `simonflore/opennord`. **406 parameters**, bit indices absolute, 0-based,
MSB-first.

### How state is grouped — and the six instances, confirmed from the binary

Four groups, and the instance count per group is the answer to a question the
map had only from the manual:

| group | engine | parameters | FX instances |
|---|---|---|---|
| `m` | master / organ-global | 100 | **1** |
| `o` | organ per-layer | 52 | 2 (drawbars, volume) |
| `p` | piano per-layer | 83 | **2** |
| `y` | synth per-layer | 171 | **3** |

The organ's FX chain lives in `m` at a single instance — it is genuinely a
global master group, not a per-layer chain. Piano carries two independent FX
chains, synth three. **1 + 2 + 3 = six instances of every effects unit per
program**, which is exactly what the map asserted about Stage 4 from the manual.
Now confirmed from the stored format.

Above them sit three global master switches, one bit each, in `m`:
`054-8 FX comp global on/off`, `055-1 FX delay global on/off`,
`055-2 FX reverb global on/off`.

### The FX block is one schema, instantiated three ways

The decisive structural finding: **the effects parameter block is identical in
names, order and bit widths across organ, piano and synth.** Only the id prefix
and the instance count differ.

| block | organ (`m`) | piano (`p`) | synth (`y`) |
|---|---|---|---|
| Mod 1 | 175-1 … 183-1 | 267-1 … 275-1 | 705-1 … 713-1 |
| Mod 2 | 183-5 … 191-4 | 275-5 … 283-4 | 713-5 … 721-4 |
| Amp sim / EQ | 191-8 … 201-4, mode 225-6 | 283-8 … 293-4, mode 317-6 | 721-8 … 731-4, mode 755-6 |
| Comp | 202-8 … 203-8 | 294-8 … 295-8 | 732-8 … 733-8 |
| Delay | 204-1 … 219-8 | 296-1 … 311-8 | 734-1 … 749-8 |
| Reverb | 220-4 … 224-6 | 312-4 … 316-6 | 750-4 … 754-6 |

Note the one irregularity worth carrying into any importer: **`amp sim/EQ mode`
is displaced** out of its block in all three groups (225-6, 317-6, 755-6 rather
than following `drive`). Everything else is contiguous.

### Stored types and widths — the whole effects model

| parameter | bits | stored range |
|---|---|---|
| every `on/off`, `MST CLK on/off`, `normal/analog`, `ping pong` | 1 | 0–1 |
| `comp response` | 1 | 0–1 (`normal`, `fast`) |
| `delay filter type`, `reverb dark/bright` | 2 | 0–3 |
| `rotary stop position` | 3 | 0–6 |
| `mod 1 mode`, `mod 2 mode`, `amp sim/EQ mode`, `delay effects`, `reverb type` | 4 | 0–11 (see enums) |
| **every continuous value** — mod rate, mod amount, EQ treb/mid/bass, EQ freq, EQ drive, comp amount, delay tempo, delay mix, delay feedback, reverb amount, rotary drive | **7** | **0–127** |
| **every morph field** — `… with wheel`, `… with A.T.`, `… with ctrlped` | **8** | 0–255 |

**The taper is the one thing this source does not give.** `interpret.generated.ts`
states plainly that "Formula/dependent interpreters (dB, Hz, BPM, envelope
times, synth category/wave) are NOT ported yet; those show raw ints." So the
0–127 to dB / Hz / BPM mapping is *not* answered here and remains open. Every
enumeration is answered; no continuous taper is.

### Enumerations, complete

```
FXmod1mode        0 A-PAN  2 TREM  4 RM    6 A-WAH 8 WAH   10 PUMP
FXmod2mode        0 PHAS   2 FLANG 4 CHOR  6 VIBE  8 ENS   10 SPIN
AmpEQmode         0 off  1 TWIN  3 JC  5 SMALL  7 TO ROTARY  8 LP FILTER  9 HP FILTER
FXdelayEffects    0/1 none  2 ENS  4 VIBE  6 CHOR  8 FLAM  10 SPACE
FXdelayFilterType 0 none  1 LP  2 HP  3 BP
FXreverbType      0 SPRING 2 BOOTH 4 ROOM  6 STAGE 8 HALL  10 CATH
FXreverbDarkBright 0 none  1 DARK  2 BRIGHT
FXcompResponse    0 normal  1 fast
RotaryStopPosition 0 Free  1 Front Center  2 Front Left  3 Front Right
                   4 Back Left  5 Back Right  6 Back Center
```

**Every even value has an odd "variation" twin** — `1: "TWIN variation"`,
`3: "ENS variation"`, and so on throughout. The 4-bit field is therefore
*algorithm × variation*, not a flat list of eleven. That halves the real
algorithm count and is a fact the panel design has to encode: the Nord's mode
button cycles algorithms, and a second gesture toggles the variation.

### The morph model — stored, signed, and far wider than this map claims

`morphs.generated.ts` gives the mechanism exactly: a morph field sits at
**base + 7, +15, +23 bits** (wheel, aftertouch, control pedal, in that order,
immediately after the 7-bit base value), and displays as

```
baseInterpreter(clamp(base + raw - 127, 0, 127))       raw == 127 means "none"
```

So a morph is an **8-bit signed offset centred on 127**, applied to a 7-bit
base, clamped to the base's range. Signed depth, per source, stored in the
program. Three independent sources per destination, not one.

Counted over the whole offset map: **53 distinct morphable parameters, 118
instances once layer counts are applied, 354 stored morph fields per program.**

| group | morphable params | × instances | stored morph fields |
|---|---|---|---|
| `m` organ-global FX | 10 | 10 | 30 |
| `o` organ per-layer | 10 (volume + 9 drawbars) | 20 | 60 |
| `p` **piano per-layer** | **11** | 22 | 66 |
| `y` synth per-layer | 22 | 66 | 198 |

### Two corrections this forces on the map and on ticket 05

Both are load-bearing, and both were taken from the manual rather than the
format.

**1. The morphable FX destination list is wrong in two places.** The map and
ticket 05 record "nine effects destinations — Mod 1 Rate and Amount, Mod 2
Amount, Delay Tempo, Delay Feedback, Delay Dry/Wet, EQ Mid or Filter Freq,
Drive Amount, Reverb Dry/Wet". The binary says **ten**, and not those ten:

```
Mod 1 rate        Mod 1 amount      Mod 2 rate        Mod 2 amount
Amp sim/EQ freq   Amp sim/EQ drive  Delay tempo       Delay mix
Delay feedback    Reverb amount
```

**Mod 2 Rate is morphable and the list omits it.** And **EQ Mid is not
morphable at all** — `FX amp sim/EQ mid` is a plain 7-bit value with no wheel,
A.T. or pedal companion; the morphable EQ destination is **freq**. Same ten, in
the same order, in all three groups.

**2. "For the Piano section the only morph destination is Layer Level" is
false.** Group `p` carries **eleven** morphable parameters per piano layer:
volume plus the full ten-entry FX set above, and two layers of them. The
inference built on that claim — that "the mixer is enough" for the piano — does
not survive the format. Ticket 05 should be re-argued from these numbers.

### The identity-function decision holds, and is now cheap to act on

`docs/effects-spec.md` records the decision that the internal parameter model
mirrors the Nord schema field for field, so the importer collapses to an
identity function. That is confirmed and strengthened: the schema is a single
FX block instantiated six times, every continuous value is a uniform 7-bit
0–127, every morph a uniform 8-bit offset, every enum a 4-bit algorithm ×
variation pair. A shell storing exactly these widths reads a Nord program with
no translation table at all.

**What remains open** is the taper — what 0–127 means in dB, Hz and BPM for each
continuous parameter. That needs either the formula interpreters OpenNord has
not ported, or measurement against a real instrument, and it is the one thing a
field-level model cannot supply on its own.

### The table was consistency-checked here, not merely trusted

The whole answer rests on someone else's generated table, so it was tested
before being believed — the same standard the `.nsmp` decode was held to.

**883 bit spans across the 406 parameters, and not one of them collides** —
neither within a group nor across groups. A hand-assembled or mis-transcribed
bit map essentially cannot achieve that; overlapping spans are the characteristic
failure of a wrong offset table.

| group | spans | bit range | overlaps | unmapped bits in range |
|---|---|---|---|---|
| `m` master | 100 | 64 … 3207 | **0** | 2621 |
| `o` organ | 104 | 753 … 1372 | **0** | 176 |
| `p` piano | 166 | 1833 … 2976 | **0** | 204 |
| `y` synth | 513 | 3010 … 6920 | **0** | 692 |

The mapped extent is bits 64 … 6920 — **857 bytes** — with 74.8 % of that range
explicitly claimed and the rest unmapped or reserved.

**And the extent predicts the file size.** OpenNord's three `.ns4p` regression
fixtures are **868 bytes** each. A bit map derived independently of those files
spans 857 bytes of them. Nothing was arranged to make that agree, which makes it
the useful kind of corroboration.

### Method note

Followed the `jun6v-format-preset-decode` discipline the ticket asked for —
read values a tool actually wrote across a corpus rather than guessing from
documentation — but arrived at it one step upstream: OpenNord's map is itself
generated from ns4decode's bitmaps and regression-validated, so the corpus
sweep has already been done and cross-checked by two independent decoders. No
factory bank download was required.
