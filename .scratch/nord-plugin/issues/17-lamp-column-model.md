# Lamp columns: three shapes drawn as one

Type: grilling
Status: resolved
Opened: 2026-08-18

## Question

The panel draws every list of positions the same way — one lamp per name, in a
column, with a cap that steps them — and the parameter model reads all of them
as one-of-N choices. **The photographs show at least three different things
wearing that shape**, and two of them are not choices at all.

## What the photographs show

All readings are from `content/reference/stage4/`, in frames where other lamps
are plainly lit, so a dark lamp is dark and not an unpowered instrument.

**1. Two lamps for three names.** `stage4_piano.webp`, UNISON: the names read
`2`, `1` and `3`, and there are **two** lamps — `2` beside the upper, `1`
beside the lower, `3` between them and beside neither. DYN COMP is drawn
identically. So the encoding is four states in two LEDs: none lit, lower, upper,
both. This panel draws three lamps and three names in a column, which is a
different control.

**2. More than one position lit at once.** Same frame, ACOUSTICS: SOFT REL is
dark, **STRING RES is lit and PED NOISE is lit**. Two of three together, so
ACOUSTICS is three independent switches sharing a title, not a list. The
parameter model currently emits one choice for it, which can never express the
state the photograph is in.

**3. A range, not a position.** KB ZONE, bottom of the same frame: four lamps,
**two of them lit green and adjacent**. A range with two ends, which is what a
keyboard zone is.

## What has already been changed on the strength of this

- **UNISON, DYN COMP and VOICE gained an off position** and default to it.
  That much is unambiguous from the frames and is wired
  (`tools/emit_layout.py`, `CAN_BE_OFF`), with `tests/panel_params_test.cpp`
  holding it.
- **FILTER and VOICE gained the cap that steps them.** They were drawn as a
  lamp column beside a knob and nothing else, so two lists on the panel had no
  control able to change them. Found by the parameter model rather than by
  looking — it emits a choice for a column *and its stepper*, and had nothing
  to name these.

## Resolve

1. Does this panel adopt the two-lamps-for-three-names encoding, or keep one
   lamp per name? The hardware's is denser and less legible on a screen; ours
   is legible and is not what a Nord looks like. **The acceptance criterion is
   that the plugin looks like a real Nord**, which argues for the hardware's —
   and against it, that a screen is not a front panel and this panel has
   already chosen legibility twice.
2. What is ACOUSTICS, in this project's model? Three toggles that share a title
   is a shape the composer has no vocabulary for, and the parameter model has
   no kind for it either.
3. Is KB ZONE in scope at all? It is a keyboard split control on a plugin with
   no keyboard, which is exactly the question
   [15-split-and-zone-scope.md](15-split-and-zone-scope.md) is open on. If
   split goes, so does the range, and the shape question with it.
4. Which of the remaining lists have an off position that these four frames do
   not happen to show? The reading used here is sound but one-sided: a lamp lit
   in a frame proves a position exists, a column dark proves an off exists, and
   neither proves the absence of anything.

## Resolved 2026-08-18

### 1. One lamp per name. The hardware's encoding is not adopted.

UNISON and DYN COMP put **two** lamps under three names and read four states out
of them — none, lower, upper, both. This panel keeps three lamps and three
names, and that is a **declared departure** rather than an oversight.

The reason is the trade this panel has already made twice and written down both
times: **the legend is 1.72x hardware cap height**, and **the printed scale is
kept at 3.40 mm** against a legibility floor it fails, deliberately. A lamp is
3.2 mm — 6.4 px at the 2 px/mm this panel is judged at — and asking the eye to
read *both of two 6-pixel dots lit means three* is a task the hardware solves
with a physical panel at arm's length and a manual on the desk. A screen has
neither.

Against it, and it is real: the acceptance criterion is that the plugin looks
like a real Nord, and this is a place it visibly does not. It is one of three
such places and they are all written down.

### 2. ACOUSTICS is three switches. Built and tested.

`stage4_piano.webp` shows **STRING RES and PED NOISE lit at the same time**, so
it is not a list and no one-of-N control can express the state that photograph
is in. It is now three caps, each with its own lamp and name, through a new
`c_switch_column` in the composer — and three toggle parameters, held by
`tests/panel_params_test.cpp`, which also asserts that `piano.acoustics` is
**not** one control over the three.

The hardware puts a single cap under ACOUSTICS and steps combinations with it.
That cycle order is not knowable from four photographs, and a cycle nobody can
predict is worse on a screen than three switches. Same trade as question 1,
declared the same way.

It also paid for itself in the layout: the plate is taller and narrower than the
stepped one it replaced, and PIANO's remaining hole went with it — two holes to
one, and the one left is SYNTH's.

### 3. KB ZONE is in scope. Answered by ticket 15.

The split is in, per program, two points and three zones, with the off that
means the whole keyboard. So the range shape is real and the question is
whether **KB ZONE's four lamps showing two lit adjacent** is how this panel
draws a zone. It is not: this panel's zone is a *choice* of one of three, which
three lamps and one lit says exactly. The hardware's four-lamp range display
belongs to a control that sets both ends, and neither the panel nor the model
has one.

### 4. Nothing further is claimed, and the reading is one-sided.

A lamp lit in a frame proves a position exists. A column dark in a frame proves
an off exists. **Neither proves the absence of anything**, and four photographs
of one instrument in one state is what this whole reading rests on. The lists
that gained an off are the ones a frame showed dark — UNISON, DYN COMP, VOICE,
and now the two zones. The rest keep what they have until a frame says
otherwise.
