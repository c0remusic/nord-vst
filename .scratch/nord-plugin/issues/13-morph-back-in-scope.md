# Is Morph back in scope

Type: grilling
Status: resolved

## Question

Ticket 05 struck Morph from this project: *"morph" appears 102 times in the
Stage 4 manual and 0 times in the Electro 6 manual*, and the target was the
Electro.

**The target moved.** The instrument was revised to a deliberate hybrid on
2026-08-15 — the Stage's effects topology, a full chain per layer — and on
2026-08-17 the user supplied four **Nord Stage 4** panel photographs as the
reference for the whole design. MORPH ASSIGN with WHEEL, A.T. and CTRLPED is on
that program panel, and the red outlines round morph-reachable controls are on
the other three. The panel drawn from those photographs already carries the
three MORPH ASSIGN buttons.

So the ground ticket 05 stood on is gone. That does not put Morph back in —
it means nobody has decided.

What is already known, and it is a lot:

- Ticket 06 measured the model from OpenNord's offset map: **53 morphable
  parameters, 354 stored fields**, every morph an 8-bit signed offset centred on
  127. So the storage shape is settled and does not need re-deriving.
- Ticket 06 also measured Morph at **five times wider** than the map claimed
  when it was first argued about, which is why the cost estimate has to be
  re-taken rather than remembered.
- Ticket 01 struck Morph from the *justification* for building this at all:
  Gig Performer, Cantabile and Live all ship signed-depth multi-parameter
  modulation of hosted plugins. That finding stands whatever is decided here —
  Morph would be a feature of this instrument, never its reason.

The decision, then: does the plugin implement Morph, and if so over which
sources — the Stage has wheel, aftertouch and control pedal, of which a plugin
in a DAW plausibly has all three by MIDI.

If it is out, the three MORPH ASSIGN buttons come off the panel and the red
outlines never get drawn, which is a layout change and wants deciding before the
faceplate is cut.

## Resolved 2026-08-18 — Morph is in, over three sources and over levels only

### It is in

The ground ticket 05 stood on is gone: the reference is the Nord Stage 4, MORPH
ASSIGN is on its program panel, and this panel already draws WHEEL, A.T. and
CTRLPED. The word count that dissolved it — 102 occurrences against 0 — now
argues the other way.

Ticket 01's finding stands and is not contradicted: **Morph is a feature of this
instrument, never its reason.** Gig Performer, Cantabile and Live all ship
signed-depth multi-parameter modulation. That was an argument about
justification and this project's justification is that it is personal.

### Three sources, and the MIDI each is

WHEEL is **CC 1**, A.T. is **channel pressure**, CTRLPED is **CC 11**. The first
two are what they are; CC 11 is expression rather than CC 4's foot controller
because expression is what a control pedal sends by default on every board this
would be played from, and nothing here can measure which a Nord expects.
Declared.

### Levels only

An offset on a cap is a step and on a list is a jump; neither is a morph. The
red outlines on the Stage photographs ring knobs.

### Depth is program state, not a parameter

Set by holding MORPH ASSIGN and moving the control, which is the hardware's own
gesture — and three sources over this panel's level controls would otherwise put
a few hundred entries in a host's parameter list, nearly all of them zero.
Ticket 06 had already measured the storage shape: an 8-bit offset centred on
127, which is a signed depth by another name, so `depth` here is that
normalised to -1 .. 1.

Sources **add**, which is what makes a wheel and a pedal usable together, and
the sum **clamps** because a control has ends.

### What is built and tested

- `nordvst::panel::morphed` is the whole rule, unit-tested: no depth is no
  change whatever the source does, no source is no change whatever the depth is,
  a positive depth at full source reaches base plus depth, a negative one goes
  the other way, two sources add, and the sum clamps at both ends rather than
  wrapping.
- End to end: a depth on `master.level`, CC 1 at 0 and at 127, and the note is
  half as loud again at the top. Calibrated by making `morphedValue` ignore its
  depths, which fails with `got 0.018963 against 0.018963`.
- The sources are read **inside** the block their message arrived in, so a
  Morph moves where the gesture is rather than at the next block boundary.

### What is not built

The MORPH ASSIGN caps do not yet *assign* anything — there is no held-cap
gesture in the editor, so depths are reachable from `setMorphDepth` and from a
loaded program and from nowhere else on the panel. The model, the storage and
the audio path are all in place behind them.
