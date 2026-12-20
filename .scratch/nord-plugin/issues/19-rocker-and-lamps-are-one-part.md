# The rocker and its lamp column are one part on the hardware

Type: grilling
Status: resolved
Opened: 2026-08-18

## What the photograph shows

Cropped from `content/reference/stage4/stage4_piano.webp` at PIANO SELECT while
modelling the parts for the 3D panel, and it is not what this panel draws.

The Stage's PIANO SELECT is **one black rocker** with **six triangles on its
face**, in three rows of two — a left-pointing and a right-pointing triangle per
row, each aimed at the name in the column beside it. **One triangle is lit red.**
Pressing the top half of the rocker steps one way and the bottom half the other.

So the selector and the indicator are the same component: the lamps are *on* the
rocker.

## What this panel draws

Two parts. A column of six round lamps with a name beside each, and a separate
portrait cap with two pale arrow tips, packed next to it. Six times over —
PIANO SELECT, SYNTH SELECT and the four effect types.

The names are in **one column**, not two, so the hardware's left-and-right
triangle pairing has nothing to point at here.

## What is already decided and is not in question

Ticket 17 ruled **one lamp per name**, against the hardware's two-lamps-for-
three-names encoding, on the grounds this panel has twice chosen legibility over
density and says so. That ruling stands and this is a different question: not how
many lamps, but whether the lamps and the cap are one part.

## What is at stake

- **The acceptance criterion.** The user's is that the plugin looks like a real
  Nord. Six pairs of parts where the hardware has six single ones is a visible
  difference, and it is a bigger one than the lamp encoding.
- **Sixteen millimetres of plate, six times.** A cap beside a column costs its
  own width and a gutter; on the rocker's face it costs nothing.
- **The two-column list.** Adopting the hardware's part means the names go in
  two columns either side of the rocker, which changes every list on the panel
  and the packer's idea of what a list is.
- **Against all of that**: the arrow tips this panel draws are a legitimate
  reading of the same marking — they say which half does what — and a
  single-column list is easier to read than a split one.

## Resolve

1. Does the rocker carry its own lamps, as the hardware's does?
2. If it does, do the lists split into two columns, or do the lamps stay in a
   column beside a rocker that now also carries triangles?
3. If it does not, is the current pair the right *shape* — a blank stepper cap
   would match every other stepper on this panel, and the tips are the only
   place a stepper is marked.

## One thing to correct either way

The composer's note reads *"the photographs show both ends marked on every one
of them"*, which was written of this crop. It is a reading of the **triangle
array**, not of a rocker's own markings, and the difference is what this ticket
is about.

## Resolved 2026-08-18 — the rocker carries its own lamps

Ruled by the user after the four shapes were drawn at panel scale beside the
photograph: **A, the hardware's own part**, "mieux fait". The rocker carries
three rows of two triangles, one lit, and the six names sit in two columns
either side of it. The lamp column and the separate stepper cap are gone from
all six blocks — PIANO SELECT, SYNTH SELECT and the four effect types.

### What was measured before anything moved

`tools/rocker_check.py`, new, over five rockers in two photographs — PIANO
SELECT plus MOD 1, MOD 2, AMP SIM/EQ and REVERB in the LAYER EFFECTS frame.
`ROCKER = (11.0, 22.0)` was the last dimension on the panel with no provenance
comment; it is now read against the standard cap in the same frame:

    body            11.4 x 22.6 mm     the guess was 3.4 % and 2.6 % out
    row pitch        7.56 mm           0.335 of the body height (0.331 .. 0.343)
    mark             2.91 x 4.91 mm    0.256 and 0.432 of the body width
    gap              1.77 mm           between the pair, 0.156
    margin           2.02 mm           edge to first mark, 0.178
    unlit lens       13.1x the moulding in linear light, chroma 1.000 0.962 0.808

The body is in cap units because the PIANO frame has a validated cap in it;
everything on the face is a fraction of the rocker's own width, which needs no
scale and can therefore be read off all five instances. A first pass anchored
the LAYER EFFECTS frame on a 17.3 mm knob instead and came out 21 % low — a
knob is a truncated cone, so its silhouette is the base and `KNOB` is not.

Two measurement traps paid on the way, both recorded in the tool:

- **The threshold.** Taking the bright end at the 98th percentile put it above
  the five unlit marks on every rocker with a lamp on, so four of the five
  found no rows at all. The median against the 85th separates them.
- **The height.** A coverage rule — "a fifth of the width is bright" — measures
  a triangle's *waist*: the mark narrows to a point, so both its ends are
  thrown away and it read 3.7 mm against about 5 in the crop. Rows are found by
  coverage, which is stable at three on all five, and each mark's height is then
  extended by presence within its own half-pitch.

### What it cost the layout, measured

The two-column block is 64.8 x 25.2 mm against the pair's 47.1 x 45.2 — 38 %
wider and 44 % shorter, and the smallest of the four shapes by area. v25's
objection was real and it was only ever counted on one axis.

At the old 960 mm band the extra width wraps EFFECT 2 alone onto a second row
and leaves 736 x 75 mm of LAYER EFFECTS bare — 45 % of it. Re-swept at 6 mm
steps from 960 to 1080: 966 and 972 still wrap, 978 and up sit in one row, and
**978 is the only width in the sweep with two holes rather than four**. Wider
buys nothing back — 1050 and above put a second hole in PIANO and take the
worst from 15.2 % to 19.6 %.

    before   978 x 458 mm, 2.14 : 1   1 hole, SYNTH 13.7 %
    after    996 x 446 mm, 2.24 : 1   2 holes, PIANO 15.2 % and SYNTH 14.3 %

So the panel is slightly emptier overall and closer to the instrument. Both
holes are packing questions about what those two bands hold, not defects of
this part.

### The three answers the ticket asked for

1. **Yes** — the rocker carries its own lamps.
2. **Two columns**, as the hardware has them. The names are ranged against the
   rocker: the left column right-aligned, the right column left-aligned, so each
   name meets the triangle that points at it.
3. Moot — the pair is gone.

### And the correction the ticket asked for

The composer's note *"the photographs show both ends marked on every one of
them"* was a reading of the triangle array and it is deleted. A rocker on this
panel now carries no marking of its own; its face is blank moulding and the
marks on it are lamps with their own openings.

### What is still not the hardware, and is visible at crop scale

- **The list runs the other way.** The photograph puts GRAND at the bottom left
  and reads upward — ELECTRIC, UPRIGHT, GRAND down the left column, CLAV,
  DIGITAL, MISC down the right. This panel fills the left column downward from
  the list's first item. Reversing it is one line, and which way a rocker's top
  half steps is a decision rather than a measurement, so it is left open.
- **No rule round the block.** The hardware draws a thin light outline broken by
  the title. This panel has no such treatment — the "set and leave / reach for"
  carrier the state document lists as lost.
- **The moulding is flat.** There is no `tools/blender/rocker.py`: the part is
  painted, not rendered, so it has the sheet's cut edge and chamfer but no
  grain, no dome on the lens and no halo under the lit one.
