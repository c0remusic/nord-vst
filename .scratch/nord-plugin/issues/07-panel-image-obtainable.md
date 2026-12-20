# Panel image obtainable?

Type: task
Status: superseded

## Question

Does a usable panel image actually exist?

The plan rests on using a photograph of the Nord panel as the UI background,
which was estimated to halve the panel work. That estimate has never been
checked against a real image - the checking could not be done with text tools.

Establish:

- Is there a straight-on, perspective-free shot of the panel at a resolution
  that survives being displayed at plugin size? Product photography is usually
  three-quarter and often retouched.
- If not, can one be assembled - perspective-corrected, or composited from
  several shots?
- What is the panel's aspect ratio at usable resolution, and does it fit a
  plugin window without either scrolling or unreadably small controls?

Blocked on ticket 02: Electro and Stage panels are different images.

If the answer is no, the panel estimate needs revisiting and the fallback is
drawing the layout rather than photographing it.

## Partial answer — the third bullet is settled, and it reframes the other two

Worked 2026-08-14. **The aspect-ratio question needs no image and was answered
first, which turns out to matter more than whether a good photograph exists.**

### Published dimensions, both candidate instruments

Width × height × depth, from Nord's own specification pages.

| model | width | height | depth |
|---|---|---|---|
| Stage 4 88 | 1282 mm | 121 mm | 349 mm |
| Stage 4 73 | 1069 mm | 121 mm | 349 mm |
| Stage 4 Compact | 1066 mm | 104 mm | 322 mm |
| Electro 6D 61 | 900 mm | 97 mm | 296 mm |
| Electro 6D 73 | 1066 mm | 97 mm | 296 mm |
| Electro 6 HP | 1074 mm | 121 mm | 344 mm |

The panel is the strip behind the keys, so its depth is the instrument depth
less the key length. A white key's exposed length is about 150 mm, which puts
the Stage 4 panel near 180–200 mm deep and the Electro 6D panel near 140–150 mm.
**These are estimates and the residual uncertainty is exactly what the manual
image would remove** — but the conclusion below is robust across the whole
plausible range.

### The full panel does not fit a plugin window

| instrument | panel aspect | at 1282 px wide | knob size at 1:1 |
|---|---|---|---|
| Stage 4 88 | ≈ **6.7 : 1** | 1282 × 190 | ≈ 20 px |
| Electro 6D 73 | ≈ **7.3 : 1** | 1066 × 146 | ≈ 20 px |

A Nord knob is roughly 20 mm across, so a 1:1 pixel-per-millimetre rendering
gives a 20-pixel knob — half the size a plugin knob normally needs. Reaching a
usable 40 px means rendering at 2×, which puts the Stage 4 window at **2564 px
wide**: past a 1920 screen and at the very edge of a 2560 one. Backing off to
1.5× on a 1920 screen yields 30 px knobs in a 1923 × 285 window.

Typical plugin windows run near 1.7 : 1. A 6.7 : 1 strip is not a variation on
that; it is a different shape of object.

### But this project does not need the full panel — and that is the real finding

Organ and VA synth are both out of scope, ruled out by the user and recorded on
the map. On a Nord panel those two sections occupy a large share of the width,
laid out left to right alongside Piano, Program and Effects. Cutting them leaves
roughly the Piano, Sample and Effects region — call it 500–650 mm of the 1282.

That lands the required panel near **3 : 1**, which fits comfortably: about
1200 × 380 at a scale that gives 40-pixel knobs on an ordinary screen.

**The consequence is the one worth carrying to ticket 02 and to the panel
estimate.** The moment the organ and synth sections are cut, the artwork is no
longer "a photograph of the Nord panel". It is a composite of two or three
non-adjacent regions of that panel, joined across seams where sections used to
be, with the Program section relocated. The original estimate — that a
photograph halves the panel work — assumed using the image whole. **It does not
survive the scope that has already been decided.** Whether the remaining work is
better spent perspective-correcting and re-compositing a photograph, or simply
drawing the layout, is now an open design question rather than a settled plan.

### Answered in full — the image exists, it is vector, and the crop is clean

The user granted the download on 2026-08-14. Both manuals were fetched and
rendered with PyMuPDF. **Every bullet is now a yes, and the composite worry
above was wrong for the Electro.**

**There is no panel *photograph* in either manual — there is something better.**
The largest embedded raster images in both files are 1.6-aspect product photos,
not panels. The panel overviews are **vector artwork**: Electro 6 page 7
("THE ELECTRO 6 PANEL"), Stage 4 page 9. Straight-on and perspective-free by
construction rather than by correction, and scalable without limit. The concern
that product photography is three-quarter and retouched simply does not apply.

Rendering the Electro 6 panel region at 1200 dpi gives **5081 × 1999 px** with
no resampling artefacts, and it can go higher.

**And the section order settles the composite question.**

```
Electro 6    ORGAN | PIANO | PROGRAM | SAMPLE SYNTH | EFFECTS
Stage 4      ORGAN | PIANO | PROGRAM | SYNTH/EXTERN | LAYER EFFECTS
```

This project is Piano + Sample + Effects. On the **Electro 6** everything wanted
is to the right of the Organ and the Sample Synth section is *wanted*, so a
single straight cut at the left edge yields the whole scope **contiguous, with
no seam**. What remains is a real Nord panel with its left end trimmed.

On the **Stage 4** the Effects sit at the far right with the Synth section
between them and Program. Cutting Organ *and* Synth leaves two non-adjacent
pieces and a synth-shaped hole. That is the composite this ticket feared, and it
applies to the Stage only.

**Measured, from the Electro 6 page 7 artwork:**

| region | size (pt) | aspect |
|---|---|---|
| full panel as drawn | 552.0 × 119.9 | 4.60 |
| **Piano + Program + Sample + Effects** | **304.8 × 119.9** | **2.54** |

2.54 : 1 fits a plugin window without argument — about 1200 × 470 at a scale
that leaves knobs comfortably readable. The earlier estimate of ~7 : 1 from
published chassis dimensions was right about the *instrument* and irrelevant to
the *crop*.

The cut was tuned to 248 pt to clear a sliver of organ drawbar; 244 and 252
bracket it if the edge needs adjusting.

**What the crop contains**, all legible at 600 dpi: the Piano section with
Level, KBD Zone, Octave, Equalizer (Brt/Mid/Soft, Dyn1/Dyn2), Soft Rel, String
Res, KBD Touch and Piano Select; the Program section with its OLED, four program
buttons, Live Mode, Shift/Exit; the Sample Synth with Level, Octave, Attack,
Sustain, Decay/Release, Dynamics, Filter and Sample Select; and the full Effects
strip — Equalizer (Bass/Freq/Gain/Treble), Effect 1, Effect 2, Spkr/Comp, Delay
and Reverb.

**Consequence for the estimate.** The claim that a panel image halves the panel
work survives for the Electro and fails for the Stage. This is now a design
argument for the target instrument, which is ticket 02's business — see there.

### Superseded: why bullets 1 and 2 were open before the download

Whether a straight-on, perspective-free panel image exists still requires
**looking at candidate images**, which this session cannot do: the browser pane
is not displayed, so no page or PDF can be screenshotted, and image inspection
therefore needs local files.

What was established about the candidates:

- **Nord's own *Images & videos* pages carry no downloadable stills** — the
  Stage 4 page is video only. Product photography elsewhere on the site is the
  usual three-quarter marketing kind, which the ticket already suspected.
- **The user manuals are the strong candidate and were located.** Nord manuals
  carry a flat panel overview, straight-on by construction rather than by
  correction. Both are free and public:
  - Stage 4, English v1.6X Edition N — **48.7 MB**
    `nordkeyboards.com/wt/documents/951/Nord Stage 4 User Manual v1.6X-Edition-N.pdf`
  - Electro 6, English v2.6x Edition J — **13.3 MB**
    `nordkeyboards.com/wt/documents/778/Nord Electro 6 English User Manual v2.6x Edition J.pdf`
- **Neither is on disk.** A search across both drives finds Nord Lead 2x manuals
  only. The Stage 4 manual was used to rewrite `docs/effects-spec.md` in an
  earlier session but was not kept.

**Blocking**: fetching either PDF is a file download, which needs the user's
say-so. With one on disk, the panel overview can be read and rendered directly,
and bullets 1 and 2 close in minutes — including the panel depth that would
replace the estimate above with a measurement.

The 48.7 MB Stage 4 file being seven times the size of a text-only manual is
itself weak evidence that it carries high-resolution panel artwork.

## Superseded 2026-08-18 — the question stopped applying before it was finished

Audited with the closed tickets, and it was marked resolved carrying a section
headed **"Partial answer"**: the aspect-ratio bullet was settled and the two
that the ticket was actually opened for — is there a usable panel image, and can
it be obtained — never were.

They no longer have an answer to reach, and that is the honest closure. From
`CLAUDE.md`, hardened 2026-08-18:

> Il ne sert même plus la mise en page. Reproduire le crop Electro a produit le
> panneau de Clavia, commutateurs SOURCE compris. L'artwork est une **source de
> métriques** (pas, gouttières, corps de texte) ; la mise en page est écrite
> dans `tools/compose_panel.py`.

So the panel is not an image any more and no image would be used if one existed.

**The part that survives is the part that was answered**, and it is still load
bearing: a full Nord panel is 6.7 : 1 and does not fit a plugin window, cutting
organ and VA lands it near 3 : 1, and a knob needs about 40 px to be usable. The
composed panel is 978 x 426 mm at 2.30 : 1 with a 17.3 mm knob at 2 px/mm — 35
px — which is that finding, arrived at from the other end.
