---
name: panel-gate
description: Run the panel's full verification chain and report the measured state. Use before believing any change to the panel, and before presenting a version.
disable-model-invocation: true
---

# Panel gate

One command for the chain that keeps the four consumers of the panel table honest.
It lived in a design state file and was retyped by hand, which is how step 5 — the
one that compares the plugin's own render against the mockup — got skipped.

## The chain, in order

```bash
python tools/compose_panel.py && python tools/layout_check.py && python tools/emit_mockup.py && python tools/emit_layout.py
```

```bash
build/nordvst_panel_render_artefacts/Release/nordvst_panel_render.exe .scratch/nord-plugin/design/v24-plugin.png 4.0
```

```bash
build/nordvst_panel_render_artefacts/Release/nordvst_panel_render.exe --skin .scratch/nord-plugin/design/v24-skinned.png 4.0
```

```bash
python tools/painter_check.py && python tools/painter_check.py --table .scratch/nord-plugin/design/v24-skinned.png
```

```bash
python tools/sprite_check.py && python tools/align_check.py && python tools/spacing_check.py && python tools/tone_check.py
```

**Both render paths, and the second one was missing until 2026-08-19.** The
editor paints twice over: with a skin it blits the rendered sprites, without one
it draws every part as flat shapes. `painter_check` compares the *flat* render
against the mockup, because the mockup draws too — so the path the gate examined
every run was the fallback, and a defect living only in the skinned path was
invisible to it. The state document recorded that `--table` checked the skinned
sheet; the chain here never rendered one, so it was checking the flat sheet
twice. The skinned render is what a person sees, and `--table` asks the question
that survives a different painter: every opening must have ink in its rectangle.

`--mode=base|filled` on `compose_panel.py` chooses what is on the panel;
`filled` is the default and `base` is a variant kept beside the design docs.
Run both modes before presenting a version — `layout_check` is expected to be
clean in each, and a mode that only passes in `filled` is a packing that
happens to fit rather than one that holds.

**The base check takes a path, or it checks nothing.** `--mode=base` writes its
table beside the design docs — `v25-var-density-base.json` — and `layout_check`
with no argument reads the cutter's `panel_openings.json`, which base does not
touch. So `compose --mode=base && layout_check` re-verifies the *filled* table
under a base heading, silently, and it did exactly that on 2026-08-19: the base
variant carried a hole the bare chain never saw. The base leg is:

```bash
python tools/compose_panel.py --mode=base && python tools/layout_check.py .scratch/nord-plugin/design/v25-var-density-base.json && python tools/compose_panel.py
```

(the trailing `compose_panel.py` restores the filled table the rest of the
chain reads.)

**Two, not three.** `tight` was named here until 2026-08-19 and was never a
mode: the switch reads `FILLED = mode == 'filled'`, so anything unrecognised
composed `base` under another name and wrote a byte-identical variant beside
it. The gate ran three modes and checked two. `compose_panel.py` refuses an
unknown mode now, which is what makes this line trustworthy.

Steps 2 and 4 are the pair that keeps the plugin honest: `painter_check.py`
compares the plugin's own render with the mockup and refuses `missing` and
`shifted` openings. It is calibrated at 2 mm (154 failures) and 0.75 mm (none).

Step 5 is colour and it is a **report, not a gate**: `tone_check.py` prints what
the reference photographs do to a level before it can be read off them, and
nothing in it can pass or fail.

## What to report, every time

Never "the gate passes". Report the table:

| | |
|---|---|
| panel | mm, and its aspect |
| window at 1x | px, and px/mm |
| controls | total openings, broken down by kind |
| silkscreen | piece count |
| checks | collision · crowded · overflow · misaligned · orphan, per mode |
| hole | worst section, as a percentage — the hardware's worst is 4 % |
| ink per section | against the hardware's 31–45 % |

The last two rows are the ones that move. A panel can pass every check and still
be three to four times emptier than the instrument it reproduces.

## Then judge at the scale of the fault

The gate passing is not the design being right.

**A panel is not judged whole.** At around 2000 px wide, half the faults sit below
the threshold of attention. Crop each section at render scale from
`tools/blender/panel_openings.json` and look at those. Seven rounds of corrections
in this project went to defects that were obvious in one second at crop scale and
invisible in the overview.

## And say what the gate did not look at

A PASS is a statement about the predicates that ran, not about the panel. State
which ones did not:

- `painter_check --table` asks whether there is ink inside each opening's rectangle.
  It does **not** ask whether the sprite reaches the rectangle's border, so a
  control that is centred and too small passes while rendering with a ring of body
  colour around it. That was true of 56 buttons, 78 lamps and 4 ladders until
  ticket 20; `sprite_check` reports the per-class margin now and `drawFitted`
  scales each sprite by its own alpha box.
- `painter_check`'s `overrun` class is **saturated and is not a finding**: 131 to
  156 of the 173 readings sit on its 6 mm search band, so it is measuring the
  distance to a neighbour rather than how far a part's own ink reaches. It prints
  that count first for a reason — the six names under it were once read as six
  defects.
- `align_check` measures how a group reads inside itself. It says nothing about
  whether a control belongs on the panel, about colour, or about the space
  *between* blocks, which is `layout_check`'s `hole`.
- Nothing in the chain looks at a **level**. `tone_check` reports one and refuses
  to gate on it, because the reference photographs are not a linear record: three
  bright surfaces read 1.33 to 1.38 of what this project renders and the black cap
  reads 0.32.
- `layout_check` enumerates ink rectangles. It has previously enumerated a set that
  excluded the lamps and the silkscreen and reported zero of everything.

When a check's blind spot matters for the change being gated, hand it to the
`check-auditor` subagent rather than guessing at it.
