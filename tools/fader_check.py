"""Measure a Nord fader off the photographs, in units of the cap beside it.

    python tools/fader_check.py

`FADER = (9.0, 62.0)` in `compose_panel.py` was a guess, and it is the one
dimension on the panel that never came from an instrument — which is why
`panel.py` refuses to punch the slot and why four faders are still waiting. It
is also the number that sets the PIANO band's height, and therefore the biggest
hole left on the panel, so guessing it and then tuning it against that hole
would be settling a hardware dimension with a layout statistic.

**In cap units, not in millimetres.** A photograph has no scale, and the two
reference frames here differ by 1.7x in pixels per millimetre. What they share
is a cap: the standard Stage cap is this project's measured 24 x 13 mm, and it
is recognisable in a frame by its 1.85 aspect — the wide buttons under
ACOUSTICS read 1.58 and are a different part. So every length is divided by the
cap's own length in the same frame, and what comes out is a ratio that the
frame's exposure, distance and lens cannot touch.

**Boxes are recorded, not found**, for the reason `verify_assets.py` states: a
detector that mistakes a legend for a cap fails silently in exactly the way the
thing being checked did. Each box is generous — it contains the part and some
panel — and the part's extent inside it is measured from a *distribution*: a
row counts as slot when most of the box's width is dark there, so one bright
scratch across the slot cannot move the answer. That rule is this repository's,
paid for five times, and a fader read off a single scan line would be the
sixth.
"""

import sys
from pathlib import Path

import numpy as np
from PIL import Image

ROOT = Path(__file__).resolve().parents[1]
STAGE4 = ROOT / 'content' / 'reference' / 'stage4'

CAP_LONG, CAP_SHORT = 24.0, 13.0        # the measured cap, from button.py
FILL = 0.5              # a row is the part when this much of the box is it
CAP_ASPECT = (1.70, 2.00)               # what says a cap is the standard one

# (file, what, box). One fader and one ladder per frame is enough to read a
# ratio; three in the SYNTH frame because they are there and disagreeing with
# each other is the first thing that would say the boxes are wrong.
PARTS = [
    ('stage4_piano.webp', 'cap',    (55, 1030, 190, 1105)),
    ('stage4_piano.webp', 'slot',   (50, 95, 82, 552)),
    ('stage4_piano.webp', 'ladder', (133, 110, 180, 520)),
    ('stage4_synth.webp', 'cap',    (33, 547, 113, 594)),
    ('stage4_synth.webp', 'slot',   (26, 44, 48, 296)),
    ('stage4_synth.webp', 'ladder', (72, 52, 102, 292)),
    ('stage4_synth.webp', 'slot2',  (128, 44, 150, 296)),
    ('stage4_piano.webp', 'slot2',  (232, 95, 258, 552)),
    ('stage4_piano.webp', 'ladder2', (313, 110, 360, 520)),
    ('stage4_synth.webp', 'ladder2', (163, 52, 193, 292)),
    # The knob is what the layout has to clear, not the slot: it overhangs the
    # cut on both sides, and a cell sized on the slot packs its neighbour into
    # the travel.
    ('stage4_piano.webp', 'knob',   (12, 360, 122, 425)),
    ('stage4_piano.webp', 'knob2',  (198, 288, 300, 350)),
    ('stage4_synth.webp', 'knob',   (6, 138, 74, 178)),
    ('stage4_synth.webp', 'knob2',  (96, 160, 160, 198)),
    ('stage4_synth.webp', 'knob3',  (186, 180, 250, 218)),
]


def dark_extent(rgb, box, axis):
    """How far the dark part reaches inside its box, along one axis.

    The threshold is the box's own histogram rather than a level: a slot is the
    dark half of a box that holds slot and panel, and the panel is the light
    half. Otsu would be the same idea with more arithmetic; the midpoint
    between the two medians is enough when the box was chosen to hold exactly
    two surfaces.
    """
    x0, y0, x1, y1 = box
    patch = rgb[y0:y1, x0:x1]
    lum = patch @ [0.299, 0.587, 0.114]
    lo, hi = np.percentile(lum, 15), np.percentile(lum, 85)
    dark = lum < (lo + hi) * 0.5
    share = dark.mean(axis=1 - axis)
    hit = np.flatnonzero(share >= FILL)
    if len(hit) < 2:
        return None, f'{len(hit)} lines of part in the box'
    return float(hit[-1] - hit[0] + 1), None


def segments(rgb, box):
    """How many cells a ladder is cut into, counted rather than assumed.

    The composer draws 11. A ladder's cells alternate lit-or-dark plastic with
    the dark gap between them, so the count is the number of runs along its
    length — read on the median row profile, not on one column.
    """
    x0, y0, x1, y1 = box
    lum = (rgb[y0:y1, x0:x1] @ [0.299, 0.587, 0.114]).mean(axis=1)
    lo, hi = np.percentile(lum, 10), np.percentile(lum, 90)
    if hi - lo < 12:
        return None
    on = lum > (lo + hi) * 0.5
    return int(np.count_nonzero(on[1:] & ~on[:-1]) + int(on[0]))


def cell_pitch(rgb, box):
    """A ladder's cell pitch, by autocorrelation rather than by counting runs.

    Counting runs failed and said so: 4, 7 and 9 on ladders of one length, two
    of them the same part in one frame, because a ladder half lit merges its
    cells into one bright run. **A pitch survives that** — lit or unlit, the
    cells repeat at the same spacing, and the repeat is what the correlation
    finds.

    Returns cells per unit length, so the caller can turn it into a count with
    the length it already measured.
    """
    x0, y0, x1, y1 = box
    lum = (rgb[y0:y1, x0:x1] @ [0.299, 0.587, 0.114]).mean(axis=1)
    lum = lum - lum.mean()
    if len(lum) < 12 or lum.std() < 1.0:
        return None
    corr = np.correlate(lum, lum, mode='full')[len(lum) - 1:]
    # The first peak after the zero lag is the pitch. Skip the shoulder: a
    # correlation falls away from lag 0 before it rises to the first repeat.
    start = 3
    while start < len(corr) - 1 and corr[start] > corr[start + 1]:
        start += 1
    if start >= len(corr) - 2:
        return None
    lag = start + int(np.argmax(corr[start:min(len(corr), len(lum) // 2)]))
    return None if lag < 4 else float(lag)


def index_line(rgb, box):
    """Where the white index stripe sits down the cap, 0 at its top edge.

    **It is what a fader is read by** and this panel draws no such line, so it
    is measured rather than placed: a cap with no index is a cap whose position
    cannot be seen. The stripe is the brightest row inside the cap, and a row
    rather than a pixel — a specular fleck on the moulding is one pixel bright
    and the line is bright across the whole width.
    """
    x0, y0, x1, y1 = box
    patch = rgb[y0:y1, x0:x1]
    lum = (patch @ [0.299, 0.587, 0.114]).mean(axis=1)
    if len(lum) < 4:
        return None
    top = int(np.argmax(lum))
    if lum[top] < np.median(lum) * 1.35:
        return None                     # no line bright enough to be one
    # **A reading on the box's own edge is the box, not the cap.** One of the
    # five came back at exactly 1.000 — the brightest row was the last one,
    # which is the lit ladder showing under the crop rather than an index line
    # at the very bottom of a cap. A stripe has panel on both sides of it.
    if top <= 1 or top >= len(lum) - 2:
        return None
    row = (patch[top] @ [0.299, 0.587, 0.114])
    return top / float(len(lum) - 1), stripe_width(row)


def stripe_width(row, loose=0.45):
    """How much of the cap the stripe crosses, as an equivalent width.

    **A level threshold cannot measure a blurred edge**, and this measured one
    for as long as it existed: the span was the count of samples above
    `(max + median) / 2`, which reported 0.42 on one cap and 0.15 on the same
    cap when the cut moved, and 0.08 on another — a figure that was published as
    *0.40 of its width, 0.08 .. 0.44* and is a threshold walking down the
    stripe's own ramp rather than five caps disagreeing. The record already said
    the width was "not stable enough to set a number from" without naming why.

    Equivalent width has no threshold in it: the area the stripe adds over the
    cap's own surface, divided by its peak. For any single-peaked profile that
    is the width of the rectangle with the same area and height, and it does not
    care where the edge is called. The background is the median of the samples
    *outside* the stripe, found first at a loose cut — which is the only
    parameter left, and the reading moves 0.411 to 0.403 as that cut runs 0.30
    to 0.75, where the old estimator moved by a factor of three.
    """
    span = row.max() - np.median(row)
    if span <= 0:
        return None
    mask = row > np.median(row) + loose * span
    if mask.all() or not mask.any():
        return None
    lift = np.clip(row - np.median(row[~mask]), 0.0, None)
    if lift.max() <= 0:
        return None
    return float(lift.sum() / lift.max() / len(row))


def outliers(values, far=1.8):
    """Readings that sit *far* from the median of the others.

    **A median is not a defence against one bad crop when there are four.** The
    index line's position published as 0.264 over four caps is the midpoint of
    0.189, 0.231, 0.297 and 0.531 — three in the cap's upper third and one near
    its middle, which is a highlight found instead of a line. Drop it and the
    three give 0.231. The width has the same shape: 0.409, 0.432, 0.473 and
    0.149. Naming them is the tool's job; deciding what they are means opening
    the crop, which is a person's.
    """
    values = list(values)
    if len(values) < 4:
        return []
    odd = []
    for v in values:
        rest = [u for u in values if u is not v]
        mid = np.median(rest)
        if mid > 0 and (v > mid * far or v < mid / far):
            odd.append(v)
    return odd


def rendered_stripe():
    """This project's own fader cap, read with the operator used on the caps.

    The loop was open: the stripe was measured on the photographs and placed on
    the part, and nothing read the part back. Its brightest row is found the
    same way, inside the sprite's own alpha box.
    """
    path = (ROOT / 'content' / 'skin' / 'rendered' / 'fader_cap.png')
    if not path.exists():
        return None, False
    a = np.asarray(Image.open(path).convert('RGBA')).astype(float)
    ys, xs = np.nonzero(a[:, :, 3] > 200)
    if not len(xs):
        return None, False
    patch = a[ys.min():ys.max() + 1, xs.min():xs.max() + 1, :3]
    lum = patch @ [0.299, 0.587, 0.114]
    row = lum[int(np.argmax(lum.mean(axis=1)))]
    # **Report the stability, not only the value.** The estimator holds on the
    # photographs — 0.411 to 0.403 as the loose cut runs 0.30 to 0.75 — and on
    # this render it runs 0.60 to 0.18, because the rendered stripe sits on a
    # shelf of its own: dark edge, mid shelf, bright plateau, mid shelf, dark
    # edge. Equivalent width is defined for one peak over one background, and
    # what the swing says is that the part has two. A number printed beside the
    # hardware's would compare things that are not the same shape.
    seen = [stripe_width(row, cut) for cut in (0.30, 0.45, 0.60, 0.75)]
    seen = [v for v in seen if v is not None]
    if not seen:
        return None, False
    holds = (max(seen) - min(seen)) <= 0.05 * max(seen)
    return stripe_width(row), holds


def main():
    rows, dropped = [], []
    for name, what, box in PARTS:
        path = STAGE4 / name
        if not path.exists():
            dropped.append((name, what, 'photograph missing'))
            continue
        rgb = np.asarray(Image.open(path).convert('RGB')).astype(float)
        long, why = dark_extent(rgb, box, axis=0)
        across, why2 = dark_extent(rgb, box, axis=1)
        if long is None or across is None:
            dropped.append((name, what, why or why2))
            continue
        rows.append({'file': name, 'what': what, 'long': long,
                     'across': across,
                     'cells': segments(rgb, box) if 'ladder' in what else None,
                     'pitch': cell_pitch(rgb, box) if 'ladder' in what else None,
                     'index': index_line(rgb, box) if 'knob' in what else None})

    caps = {}
    for r in rows:
        if r['what'] != 'cap':
            continue
        aspect = r['across'] / max(r['long'], 1e-6)
        if not CAP_ASPECT[0] <= aspect <= CAP_ASPECT[1]:
            dropped.append((r['file'], 'cap',
                            f'aspect {aspect:.2f} is not the standard cap'))
            continue
        caps[r['file']] = r['across']

    print(f'{"photograph":26s} {"part":8s} {"px":>10s} {"in caps":>9s} '
          f'{"mm at 24 mm cap":>16s} {"across":>9s}')
    got = {}
    for r in rows:
        if r['file'] not in caps:
            continue
        cap = caps[r['file']]
        px = r['across'] if r['what'] == 'cap' else r['long']
        in_caps = px / cap
        mm = in_caps * CAP_LONG
        got.setdefault(r['what'].rstrip('2'), []).append(mm)
        wide = (r['long'] if r['what'] == 'cap' else r['across']) / cap
        cells = '' if r['cells'] is None else f'   {r["cells"]} cells'
        print(f'{r["file"][:25]:26s} {r["what"]:8s} {px:10.0f} {in_caps:9.3f} '
              f'{mm:16.1f} {wide * CAP_LONG:9.1f}{cells}')
        got.setdefault(r['what'].rstrip('2') + ' across',
                       []).append(wide * CAP_LONG)
        if r['what'] == 'cap':
            print(f'{"":26s} {"":8s} {r["long"]:10.0f} '
                  f'{r["long"] / cap:9.3f} {r["long"] / cap * CAP_LONG:16.1f}'
                  f'   the cap across its short side, against {CAP_SHORT:.0f}')

    for name, what, why in dropped:
        print(f'{name[:25]:26s} {what:8s}   dropped: {why}')

    print()
    for what, mm in sorted(got.items()):
        if what == 'cap':
            continue
        arr = np.array(mm)
        print(f'  {what:7s} median {np.median(arr):6.1f} mm   '
              f'{arr.min():.1f} .. {arr.max():.1f} over {len(arr)} readings')

    marks = [r['index'][0] for r in rows if r['index'] is not None]
    spans = [r['index'][1] for r in rows if r['index'] is not None]
    if marks:
        arr = np.array(marks)
        print('')
        print(f'  the index line sits {np.median(arr):.3f} down its own '
              f'*box*   {arr.min():.3f} .. {arr.max():.3f} over '
              f'{len(arr)} caps')
        print('  — and a box is not a cap: one of these holds the slot above '
              'and clips the cap')
        print('    below, so its 0.531 is 0.348 measured against the cap it '
              'actually contains.')
        print('    Two ways of finding the cap inside its box were tried and '
              'both fail: the dark')
        print('    extent swallows the contact shadow under an angled cap, and '
              'the widest dark')
        print('    run finds that shadow rather than the cap. Re-frame the '
              'boxes, or read a')
        print('    frame taken straight on — the caps here sit at different '
              'angles and the')
        print('    stripe is on a face that foreshortens, so the silhouette is '
              'not the quantity')
        print('    `fader.py` builds from.')
        wide = np.array(spans)
        print(f'  and crosses {np.median(wide):.2f} of its width   '
              f'{wide.min():.2f} .. {wide.max():.2f}')
        ours, hold = rendered_stripe()
        if ours is not None and hold:
            print(f'  ours crosses {ours:.2f}, by the same operator')
        elif ours is not None:
            print(f"  ours reads {ours:.2f} and does not hold: the render's "
                  "profile is not single-peaked,")
            print('  so an equivalent width is not defined on it — the stripe '
                  'sits on a shelf of')
            print("  its own, where the hardware's runs straight into the "
                  "cap's surface")
        # Position is left out: its spread is framing and projection, named
        # above, not one bad crop. Width is a single quantity read the same way
        # on every cap, so an outlier there is a crop to open.
        for label, values in (('width', wide),):
            odd = outliers(values)
            if odd:
                rest = [v for v in values if v not in odd]
                print(f'  the {label} readings are '
                      + '  '.join(f'{v:.3f}' for v in sorted(values))
                      + f' — {len(rest)} of {len(values)} agree and the median')
                print(f'  above is carried by the rest: without '
                      + ', '.join(f'{v:.3f}' for v in odd)
                      + f' it is {np.median(rest):.3f}. Read those crops before '
                        'taking either number.')

    pitches = [(r['long'] / r['pitch']) for r in rows
               if r.get('pitch') and r['long']]
    if pitches:
        arr = np.array(pitches)
        print('')
        print(f'  the ladder repeats {np.median(arr):.1f} times over its own '
              f'length   {arr.min():.1f} .. {arr.max():.1f} over '
              f'{len(arr)} ladders')

    counts = sorted({r['cells'] for r in rows if r['cells']})
    if len(counts) > 1:
        print(f'\n  the cell counts disagree — {counts} on ladders of one '
              'length, two of them the same part in one frame. A ladder half '
              'lit')
        print('  merges its cells into one run, so that column is printed and '
              'not read.')

    print('\n  compose_panel.py now carries FADER = (4.5, 70.5), FADER_KNOB = '
          '(16.6, 10.0), LADDER = (8.7, 71.7),')
    print('  and tools/blender/panel.py cuts the slot. What is still not '
          'measured: the knob\'s travel against')
    print('  the slot\'s length, and how far it overhangs each end.')
    return 0


if __name__ == '__main__':
    sys.exit(main())
