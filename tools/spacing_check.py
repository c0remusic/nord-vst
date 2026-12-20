"""Measure a Nord's spacing, padding and positioning off the photographs.

    python tools/spacing_check.py

**Every part on this panel is measured and none of the space between them is.**
`CAP`, `KNOB`, `LAMP`, `FADER`, `LADDER` and `ROCKER` all carry a provenance
comment naming the tool that read them off the references. `GAP`, `SNUG`,
`NEAR`, `BOX_PAD`, `CONTROL_GAP`, `BLOCK_GAP`, `TEXT_GAP` and `LEGEND_GAP` were
typed. They are what decides how much metal sits between two controls, and
therefore what decides the panel's density — which eleven swept levers failed
to move because none of them touched a measured number.

The method is `fader_check.py`'s, unchanged, because it is the one this project
trusts: **in units of a cap in the same frame**, since a photograph has no
scale and two frames differ in pixels per millimetre; boxes **recorded by hand**
rather than detected, since a detector that mistakes a legend for a cap fails in
exactly the way the thing being checked failed; and every length taken from a
**distribution** across the box rather than a scan line.

What each row settles:

    cap to cap        two caps stacked in a column, edge to edge
    lamp to name      a lamp's right edge to its legend's first ink
    title to content  a block title's baseline to the first control under it
    rule to content   a ruled block's frame to the nearest control inside it
    block to block    two blocks side by side, edge to edge

Read against `compose_panel.py`'s own constants at the foot of the run.
"""

import sys
from pathlib import Path

import numpy as np
from PIL import Image

ROOT = Path(__file__).resolve().parents[1]
REF = ROOT / 'content' / 'reference'

CAP_LONG = 24.0                 # the measured cap, from button.py
FILL = 0.5

# (file, what, box, axis) — axis 0 measures down the box, 1 across it.
# Anchors first: each frame needs a standard cap to divide by.
ANCHORS = [
    ('stage4/stage4_piano.webp', (55, 1030, 190, 1105)),
    ('stage4/stage4_layer_effects.webp', (480, 209, 566, 262)),
]

# The gaps, recorded on the two frames whose parts are already boxed elsewhere
# in this repository, so the boxes are checked by an instrument that works.
GAPS = [
    # ACOUSTICS: the three caps stacked down the piano frame
    ('stage4/stage4_piano.webp', 'cap to cap', (411, 262, 570, 400), 0),
    # KB TOUCH's cap under its own list
    ('stage4/stage4_piano.webp', 'cap to cap', (411, 520, 570, 660), 0),
    # a lamp and the name beside it, ACOUSTICS / SOFT REL
    ('stage4/stage4_piano.webp', 'lamp to name', (398, 172, 445, 196), 1),
    ('stage4/stage4_piano.webp', 'lamp to name', (398, 224, 445, 248), 1),
    # MOD 1's rule and the first knob inside it, on the effects frame
    ('stage4/stage4_layer_effects.webp', 'rule to content', (135, 95, 175, 135), 1),
    ('stage4/stage4_layer_effects.webp', 'rule to content', (135, 300, 175, 340), 1),
    # MOD 1's rule to MOD 2's, one block to the next down the same column
    ('stage4/stage4_layer_effects.webp', 'block to block', (300, 275, 340, 300), 0),
]


def dark_runs(rgb, box, axis):
    """Runs of dark and light down or across a box, as a distribution.

    A row counts as part when most of the box is dark there, which is
    `fader_check`'s rule and for its reason: one bright scratch across a slot
    cannot move the answer.
    """
    x0, y0, x1, y1 = box
    patch = rgb[y0:y1, x0:x1]
    lum = patch @ [0.299, 0.587, 0.114]
    lo, hi = np.percentile(lum, 15), np.percentile(lum, 85)
    dark = lum < (lo + hi) * 0.5
    share = dark.mean(axis=1 - axis)
    on = share >= FILL

    runs, start = [], None
    for index, value in enumerate(on):
        if value and start is None:
            start = index
        elif not value and start is not None:
            runs.append((start, index - 1, True))
            start = index
    return on


def gap_between_runs(on):
    """The largest run of *not part* that has part on both sides of it."""
    idx = np.flatnonzero(on)
    if len(idx) < 2:
        return None
    best = None
    run = 0
    for i in range(idx[0], idx[-1] + 1):
        if on[i]:
            if run:
                best = max(best or 0, run)
            run = 0
        else:
            run += 1
    return best


def main():
    scales = {}
    for name, box in ANCHORS:
        path = REF / name
        if not path.exists():
            continue
        rgb = np.asarray(Image.open(path).convert('RGB')).astype(float)
        on = dark_runs(rgb, box, 1)
        hit = np.flatnonzero(on)
        if len(hit) > 1:
            scales[name] = (hit[-1] - hit[0] + 1) / CAP_LONG

    for name, ppm in scales.items():
        print(f'  anchor  {name:38s} {ppm:.3f} px/mm')
    print()

    print(f'  {"what":18s} {"frame":30s} {"px":>5s} {"mm":>7s}')
    found = {}
    for name, what, box, axis in GAPS:
        path = REF / name
        if not path.exists() or name not in scales:
            print(f'  {what:18s} {name:30s} dropped')
            continue
        rgb = np.asarray(Image.open(path).convert('RGB')).astype(float)
        gap = gap_between_runs(dark_runs(rgb, box, axis))
        if gap is None:
            print(f'  {what:18s} {name:30s} no gap between two parts in the box')
            continue
        mm = gap / scales[name]
        found.setdefault(what, []).append(mm)
        print(f'  {what:18s} {name:30s} {gap:5.0f} {mm:7.2f}')

    print()
    print(f'  {"what":18s} {"median mm":>10s}  {"n":>3s}   against the composer')
    sys.path.insert(0, str(ROOT / 'tools'))
    import compose_panel as cp
    MINE = {'cap to cap': ('GAP', cp.GAP),
            'lamp to name': ('TEXT_GAP', cp.TEXT_GAP),
            'rule to content': ('BOX_PAD', cp.BOX_PAD),
            'block to block': ('BLOCK_GAP', cp.BLOCK_GAP)}
    for what, values in found.items():
        name, mine = MINE.get(what, ('', float('nan')))
        median = float(np.median(values))
        print(f'  {what:18s} {median:10.2f}  {len(values):3d}   '
              f'{name} = {mine:.2f}   {"x%.2f" % (mine / median) if median else ""}')

    print()
    print('  what this does not look at: the vertical rhythm inside a lamp')
    print('  column, which is LAMP_PITCH, and the space a legend reserves,')
    print('  which is a font metric rather than a panel measurement.')
    return 0


if __name__ == '__main__':
    sys.exit(main())
