"""Measure a Nord rocker and the triangles on its face, off the photographs.

    python tools/rocker_check.py

`ROCKER = (11.0, 22.0)` in `compose_panel.py` is one of the last dimensions on
this panel that never came from an instrument — it carries no provenance
comment, unlike `CAP`, `KNOB`, `FADER` and `LADDER` beside it. Ticket 19 makes
it load-bearing: the rocker stops being a stepper cap next to a lamp column and
becomes the part that *carries* the lamps, so its height, its row pitch and the
size of the triangles on its face are all layout numbers now.

**Two units, and the split is the point.** A photograph has no scale, so the
rocker's *body* is measured in units of the standard 24 x 13 mm cap in the same
frame — the anchor `fader_check.py` already validates by its 1.85 aspect, and
the PIANO frame is the one that has such a cap beside a rocker. Everything on
the rocker's *face* is then measured as a fraction of that rocker's own width,
which needs no anchor at all and can therefore be read off all five instances
including the four in a frame with no standard cap in it.

A first pass anchored the LAYER EFFECTS frame on a 17.3 mm knob instead and put
its rockers 21 % under the PIANO frame's. A knob is a truncated cone: its
silhouette is the base and `KNOB` is not, so the anchor was measuring one
diameter and dividing by another. The face fractions are immune to that, and
they are what the layout needs.

**Boxes are recorded, not found.** Same rule as `fader_check.py` and for the
same reason: a detector that mistakes a legend for a part fails silently in
exactly the way the thing being checked did. Each box holds one part and some
panel, and the part's extent inside it comes from a distribution over rows and
columns rather than from a scan line.

**Five rockers, four of them in one frame.** LAYER EFFECTS draws the same part
four times — MOD 1, MOD 2, AMP SIM/EQ and REVERB — and PIANO SELECT is the
fifth. Four instances that disagree with each other would be the first sign the
boxes are wrong; they agree to a few per cent.
"""

import sys
from pathlib import Path

import numpy as np
from PIL import Image

ROOT = Path(__file__).resolve().parents[1]
STAGE4 = ROOT / 'content' / 'reference' / 'stage4'

CAP_LONG, CAP_SHORT = 24.0, 13.0        # the measured cap, from button.py
CAP_ASPECT = (1.70, 2.00)               # what says a cap is the standard one
FILL = 0.5              # a row is the part when this much of the box is it

# (file, what, box). `cap` is the anchor; everything else is a rocker.
PARTS = [
    ('stage4_piano.webp', 'cap', (55, 1030, 190, 1105)),
    ('stage4_piano.webp', 'rocker piano select', (530, 658, 608, 802)),

    ('stage4_layer_effects.webp', 'rocker mod 1', (498, 104, 562, 206)),
    ('stage4_layer_effects.webp', 'rocker mod 2', (497, 299, 561, 401)),
    ('stage4_layer_effects.webp', 'rocker amp sim', (525, 496, 583, 596)),
    ('stage4_layer_effects.webp', 'rocker reverb', (1062, 521, 1121, 623)),
]


def dark_extent(rgb, box, axis):
    """How far the dark part reaches inside its box, along one axis."""
    x0, y0, x1, y1 = box
    patch = rgb[y0:y1, x0:x1]
    lum = patch @ [0.299, 0.587, 0.114]
    lo, hi = np.percentile(lum, 15), np.percentile(lum, 85)
    dark = lum < (lo + hi) * 0.5
    share = dark.mean(axis=1 - axis)
    hit = np.flatnonzero(share >= FILL)
    if len(hit) < 2:
        return None, (0, 0), f'{len(hit)} lines of part in the box'
    return float(hit[-1] - hit[0] + 1), (int(hit[0]), int(hit[-1])), None


def runs(mask):
    """Start and end index of each True run in a 1-D boolean array."""
    idx = np.flatnonzero(mask)
    if not len(idx):
        return []
    breaks = np.flatnonzero(np.diff(idx) > 1)
    starts = np.concatenate(([idx[0]], idx[breaks + 1]))
    ends = np.concatenate((idx[breaks], [idx[-1]]))
    return list(zip(starts.tolist(), ends.tolist()))


def triangles(rgb, box, span_y, span_x):
    """The bright marks on a rocker's face: how many rows, at what pitch, and
    how wide each mark is.

    **Bright against the cap, not against the panel.** The threshold is taken
    inside the cap's own extent, because the slate around it is brighter than
    the black moulding and a global threshold finds the panel rather than the
    triangles. The lit triangle is red and the unlit ones are pale grey, so the
    measure is luminance and not a hue: on this part the lamp *is* the mark.
    """
    x0, y0, x1, y1 = box
    patch = rgb[y0 + span_y[0]:y0 + span_y[1] + 1,
                x0 + span_x[0]:x0 + span_x[1] + 1]
    if patch.size == 0:
        return None
    lum = patch @ [0.299, 0.587, 0.114]
    # **The high end is the lit triangle and it is not the population.** Taking
    # `hi` at the 98th percentile put the threshold above the five unlit marks
    # on every rocker that has a lamp on — four of the five — and the tool
    # found three rows only on the one with no lamp lit. The median is the
    # moulding and the 85th is inside the marks, which are about a third of the
    # face, so the midpoint of those two separates them and the lit one lands
    # far above it either way.
    lo, hi = np.median(lum), np.percentile(lum, 85)
    if hi - lo < 8:
        return None
    bright = lum > (lo + hi) * 0.5

    # **Two rules, because one measure cannot do both jobs.** Coverage finds
    # the rows: a fifth of the width bright is a mark's waist and nothing else
    # on the face reaches it, and it returns three rows on all five rockers.
    # Presence then measures each mark's *height*, because a triangle narrows
    # to a point and a coverage rule throws both of its ends away — that is
    # what returned marks 3.7 mm tall where the crop shows about 5. Presence
    # alone finds five rows on PIANO SELECT, whose lit mark bleeds into the
    # moulding around it, so it is bounded to its own row's half-pitch rather
    # than left to run.
    row_hit = bright.mean(axis=1) > 0.20
    rows = [r for r in runs(row_hit) if r[1] - r[0] >= 2]
    if len(rows) < 2:
        return None

    pitches = [b[0] - a[0] for a, b in zip(rows, rows[1:])]
    pitch = float(np.median(pitches))
    present = bright.sum(axis=1) >= 2
    heights = []
    for r0, r1 in rows:
        mid = (r0 + r1) * 0.5
        top, bottom = r0, r1
        while top > 0 and present[top - 1] and mid - (top - 1) <= pitch * 0.5:
            top -= 1
        while (bottom < len(present) - 1 and present[bottom + 1]
               and (bottom + 1) - mid <= pitch * 0.5):
            bottom += 1
        heights.append(bottom - top + 1)

    # and inside one row, the pair: two marks with a gutter between them
    widths, gaps, margins = [], [], []
    for r0, r1 in rows:
        band = bright[r0:r1 + 1]
        col_hit = band.mean(axis=0) > 0.30
        marks = [m for m in runs(col_hit) if m[1] - m[0] >= 2]
        if len(marks) == 2:
            widths += [m[1] - m[0] + 1 for m in marks]
            gaps.append(marks[1][0] - marks[0][1] - 1)
            margins += [marks[0][0], bright.shape[1] - 1 - marks[1][1]]
        elif len(marks) == 1:
            # one wide run: the pair has merged, which the photographs do show
            widths.append((marks[0][1] - marks[0][0] + 1) * 0.5)
            gaps.append(0.0)
            margins += [marks[0][0], bright.shape[1] - 1 - marks[0][1]]

    # **What the unlit marks are, against the moulding they sit in.** The
    # painter drew them from `ARROW`, a colour typed by eye when they were
    # arrow tips rather than lamps. A lens is not paint: it is a translucent
    # window over an LED that is off, so its level belongs to the same family
    # of readings as the plate — a ratio inside one frame, against a surface
    # in the same light. The lit one is excluded by its own hue.
    px = patch.reshape(-1, 3)
    flat = bright.reshape(-1)
    warm = px[:, 0] > px[:, 1] * 1.35           # the lit mark, and its halo
    marks = px[flat & ~warm]
    body = px[~flat & ~warm]
    lit = px[flat & warm]

    return {'rows': len(rows), 'pitch': float(np.median(pitches)),
            'mark_h': float(np.median(heights)),
            'mark_w': float(np.median(widths)) if widths else None,
            'gap': float(np.median(gaps)) if gaps else None,
            'margin': float(np.median(margins)) if margins else None,
            'mark_rgb': np.median(marks, axis=0) if len(marks) > 20 else None,
            'body_rgb': np.median(body, axis=0) if len(body) > 20 else None,
            'lit_rgb': np.median(lit, axis=0) if len(lit) > 20 else None}


def main():
    rows, dropped, anchors = [], [], {}
    for name, what, box in PARTS:
        path = STAGE4 / name
        if not path.exists():
            dropped.append((name, what, 'photograph missing'))
            continue
        rgb = np.asarray(Image.open(path).convert('RGB')).astype(float)
        long, span_y, why = dark_extent(rgb, box, axis=0)
        across, span_x, why2 = dark_extent(rgb, box, axis=1)
        if long is None or across is None:
            dropped.append((name, what, why or why2))
            continue

        if what == 'cap':
            aspect = across / max(long, 1e-6)
            if not CAP_ASPECT[0] <= aspect <= CAP_ASPECT[1]:
                dropped.append((name, what,
                                f'aspect {aspect:.2f} is not the standard cap'))
                continue
            anchors[name] = (across / CAP_LONG, f'cap, {across:.0f} px / 24 mm')
            continue

        rows.append({'file': name, 'what': what, 'w': across, 'h': long,
                     'tri': triangles(rgb, box, span_y, span_x)})

    if not rows:
        raise SystemExit('no rocker measured')

    for name, (scale, how) in anchors.items():
        print(f'  anchor  {name:28s} {how}   {scale:.3f} px/mm')
    print()

    # the body, in millimetres, and only where the frame carries an anchor
    print('  the body, against the cap in the same frame')
    print(f'  {"part":20s} {"w mm":>7s} {"h mm":>7s} {"h/w":>6s}')
    body = {'w': [], 'h': []}
    for r in rows:
        if r['file'] not in anchors:
            continue
        s = anchors[r['file']][0]
        w, h = r['w'] / s, r['h'] / s
        body['w'].append(w)
        body['h'].append(h)
        print(f'  {r["what"]:20s} {w:7.2f} {h:7.2f} {h / w:6.2f}')
    unanchored = sorted({r['file'] for r in rows} - set(anchors))
    for name in unanchored:
        print(f'  no standard cap in {name}: its rockers give shape, not size')
    print()

    # the face, as fractions of the rocker's own width — no anchor needed
    print('  the face, in units of the rocker it is on')
    print(f'  {"part":20s} {"rows":>5s} {"pitch/h":>8s} {"mark w/w":>9s} '
          f'{"mark h/w":>9s} {"gap/w":>7s} {"margin/w":>9s}')
    face = {k: [] for k in ('pitch', 'mark_w', 'mark_h', 'gap', 'margin')}
    for r in rows:
        t = r['tri']
        if not t:
            dropped.append((r['file'], r['what'], 'no marks found on the face'))
            continue
        share = {'pitch': t['pitch'] / r['h']}
        for key in ('mark_w', 'mark_h', 'gap', 'margin'):
            if t.get(key) is not None:
                share[key] = t[key] / r['w']
        for key, value in share.items():
            face[key].append(value)

        def col(key, width=9):
            return f'{share[key]:{width}.3f}' if key in share else ' ' * width

        print(f'  {r["what"]:20s} {t["rows"]:5d} {col("pitch", 8)} '
              f'{col("mark_w")} {col("mark_h")} {col("gap", 7)} '
              f'{col("margin")}')

    print()
    print(f'  {"":20s} {"median":>8s} {"quartiles":>19s} {"n":>4s}')
    for key in ('w', 'h'):
        v = np.array(body[key], dtype=float)
        if len(v):
            q1, q3 = np.percentile(v, 25), np.percentile(v, 75)
            print(f'  {"body " + key + " mm":20s} {np.median(v):8.2f} '
                  f'{q1:8.2f} .. {q3:8.2f} {len(v):4d}')
    for key in ('pitch', 'mark_w', 'mark_h', 'gap', 'margin'):
        v = np.array(face[key], dtype=float)
        if not len(v):
            continue
        q1, q3 = np.percentile(v, 25), np.percentile(v, 75)
        print(f'  {"face " + key:20s} {np.median(v):8.3f} '
              f'{q1:8.3f} .. {q3:8.3f} {len(v):4d}')

    # the colours, as ratios against the moulding in the same frame
    print()
    print('  the marks, against the moulding they sit in')
    print(f'  {"part":20s} {"unlit rgb":>18s} {"moulding":>18s} '
          f'{"unlit/moulding":>16s} {"lit rgb":>18s}')
    ratios = []
    for r in rows:
        t = r['tri'] or {}
        m, b, l = t.get('mark_rgb'), t.get('body_rgb'), t.get('lit_rgb')
        if m is None or b is None:
            continue
        # **In linear light, because a ratio in sRGB is not a ratio.** The two
        # surfaces differ by a factor of five in 8-bit and by twenty in the
        # light that made the photograph, and it is the second one that carries
        # onto a moulding of a different darkness.
        def lin(v):
            v = np.asarray(v) / 255.0
            return np.where(v <= 0.04045, v / 12.92, ((v + 0.055) / 1.055) ** 2.4)
        ratio = float(np.mean(lin(m)) / max(np.mean(lin(b)), 1e-9))
        ratios.append((ratio, m, b))
        def rgb(v):
            return 'none' if v is None else \
                f'{v[0]:5.0f}{v[1]:5.0f}{v[2]:5.0f}'
        print(f'  {r["what"]:20s} {rgb(m):>18s} {rgb(b):>18s} '
              f'{ratio:16.2f} {rgb(l):>18s}')
    if ratios:
        v = np.array([r for r, _, _ in ratios])
        print(f'  {"unlit / moulding":20s} median {np.median(v):.2f}   '
              f'quartiles {np.percentile(v, 25):.2f} .. '
              f'{np.percentile(v, 75):.2f}   n {len(v)}')
        marks = np.array([m for _, m, _ in ratios])
        chroma = marks / np.max(marks, axis=1, keepdims=True)
        print(f'  {"unlit chroma":20s} '
              f'{np.median(chroma, axis=0)[0]:.3f} '
              f'{np.median(chroma, axis=0)[1]:.3f} '
              f'{np.median(chroma, axis=0)[2]:.3f}')

    # and the same fractions carried onto the measured body, which is the form
    # the composer needs: a width, a height and marks sized from them
    if body['w'] and face['mark_w']:
        bw, bh = float(np.median(body['w'])), float(np.median(body['h']))
        print()
        print(f'  what this gives the composer, at {bw:.2f} x {bh:.2f} mm:')
        print(f'    row pitch   {np.median(face["pitch"]) * bh:6.2f} mm')
        print(f'    mark        {np.median(face["mark_w"]) * bw:6.2f} x '
              f'{np.median(face["mark_h"]) * bw:.2f} mm')
        print(f'    gap         {np.median(face["gap"]) * bw:6.2f} mm')
        print(f'    margin      {np.median(face["margin"]) * bw:6.2f} mm')

    for name, what, why in dropped:
        print(f'  dropped  {name} {what}: {why}')

    return 0


if __name__ == '__main__':
    sys.exit(main())
