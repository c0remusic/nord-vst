# Split and zone scope

Type: grilling
Status: resolved

## Question

What does a plugin need of the keyboard split model, given it has no keyboard?

The hardware's shape: the Electro has **KBD Split with six positions** and a
per-section **KBD Zone** (Lo / Up) pair; the Stage runs zones per layer with its
own split points. Both exist because one physical keyboard has to be shared
between engines that sound at once.

A plugin receives MIDI, and the host may already be splitting it — most DAWs
can filter a track's note range before it reaches an instrument. So the split
here is either a convenience that saves reaching for the host's tools, or it is
the thing that makes a two-layer program self-contained.

Where it lands changes the panel. `v24-layout.png` currently draws a **SPLIT**
button on the program panel and nothing else — no split point, no zone
indicators, no per-layer range. If splits are real, each engine panel needs a
zone control and the program panel needs a split point; if they are not, the
button comes off.

Resolve:

1. Does a program carry its own split, or is that the host's job?
2. If it carries one: how many points, and are they per-program or global?
3. Per-layer zones, or only a single split between two layers?
4. Does a layer keep a transpose of its own, separate from the octave shift
   already on each engine panel?

Small question, and it is only asked now because the panel has to draw the
answer either way.

## Resolved 2026-08-18 — the split is in, minimal, and it is the one thing a host cannot do here

Taken because the ticket's own framing answers it. It asks whether the split is
"a convenience that saves reaching for the host's tools, or the thing that makes
a two-layer program self-contained". **It is the second, and the reason is
structural rather than preferential:** two sections inside one plugin instance
receive one MIDI stream. A host can filter what reaches the instance; it cannot
divide what happens inside it. Filtering upstream means two instances and two
programs, which is exactly what a program being self-contained exists to
prevent.

### The four questions

1. **A program carries its own split.** One toggle, `split.on`, already on the
   panel.
2. **Two split points, so three zones**, because the panel already draws three
   names — LO, MID, HI. Per program, not global: a program is the unit the user
   recalls, and a global split would survive a program change and surprise.
   The points are **F3 (53) and C5 (72)**, and they are **chosen, not
   measured** — nothing in this repository knows where a Nord puts them. Each
   point belongs to the zone above it, which is what naming a split point after
   a key implies.
3. **Per section, not per layer.** A layer is a sound stacked on another; a zone
   is which part of the keyboard a *section* answers to. Per-layer zones are the
   Stage's model for three layers and buy nothing at two.
4. **No transpose beyond the octave shift already on each section.** Nothing on
   the panel draws one and no ticket asks for one.

### What is built and tested

- `KB ZONE` is on **both** engines now. It was on PIANO alone, which cannot
  express a split: one section owning a part of the keyboard says nothing about
  where the other one plays.
- Every zone gained the off position that means the whole keyboard, and it is
  the default, so a program is unsplit until someone splits it.
- `nordvst::panel::inZone` is the whole of the rule, unit-tested including the
  property that matters — the three zones **tile** the keyboard, checked over
  all 128 notes.
- The processor gates note-ons by SYNTH's zone when SPLIT is on, tested at the
  audio seam: with SPLIT off the zone does not gate, a note inside its zone
  sounds, a note outside it does not. Calibrated by disabling the wiring, which
  fails "and a note outside it does not".
- **Note-offs are never gated.** A note-off outside the zone has nothing to
  stop; one inside it must always arrive, or moving the split while a key is
  held would strand a voice sounding for ever.

### What is declared and not done

**PIANO's zone is inert.** The engine under this processor is the Sample player
and there is no piano engine to gate — ticket 10. The control is declared,
tested as a parameter, and reaches nothing.

### One consequence outside this ticket

Adding a control to SYNTH made the equal half-and-half split of the engine band
visibly wrong: the packer raises a section's column limit until its columns fit
the width, so the fuller engine grew *taller* and the band took the taller of
the two — two holes became six, the worst 21 % of PIANO. **The engines now
split the band in proportion to what each packed**, clamped so neither falls
under a third. The panel came back to 978 x 422 mm with two holes, smaller than
before the control was added.
