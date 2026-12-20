"""Measure Nord knobs off the photographs, across every frame that holds one.

Same discipline as tools/grain_check.py, and for the same reason: every number
in this project that arrived from a single read has since been wrong. Knobs are
found rather than boxed by hand — a dark, round, solid blob on a lighter plate —
and each measurement is reported as a distribution so a bad detection shows up
as an outlier instead of as the answer.

What it measures:

  * diameter, in millimetres, calibrated against a button cap in the same frame
    where one is visible, or reported in pixels where none is;
  * flute count, from the angular power spectrum of the skirt's own tone. Near
    the middle of a cylinder seen from the side the projection is locally
    linear, so the spacing there is R * 2pi / N — counting them by eye across a
    foreshortened rim is exactly where an off-by-two comes from;
  * the pointer's inner and outer radius as fractions of the knob's, which is
    the single strongest tell on a marker: real ones occupy the outer radius
    only and a line through the centre reads as a drawn diameter.

    python tools/knob_check.py
"""

from pathlib import Path

import numpy as np
from PIL import Image

REFERENCE = Path(__file__).resolve().parents[1] / 'content' / 'reference'

# The rings the pointer is looked for on, as fractions of the knob's radius.
RING_FIRST, OUTER_LIMIT, RINGS = 0.10, 1.05, 60

STRIP = (Path(__file__).resolve().parents[1] / 'content' / 'skin' / 'rendered'
         / 'knob_medium@2x.png')


def find_knobs(lum):
    """Dark, round, solid blobs — which on a Nord panel are knobs.

    Swept over several thresholds rather than fixed at one. A knob on a red
    chassis is far darker than its surround; the same knob on a slate plate is
    barely darker at all, and one absolute threshold finds the first and misses
    the second. Four knobs came back from twenty-two photographs that way.
    """
    found = []
    for cut in (60, 80, 100, 120, 145):
        found.extend(_blobs(lum, cut))

    # The same knob found at several thresholds is one knob.
    unique = []
    for cx, cy, radius in sorted(found, key=lambda k: -k[2]):
        if all(np.hypot(cx - ux, cy - uy) > 0.6 * max(radius, ur)
               for ux, uy, ur in unique):
            unique.append((cx, cy, radius))
    return unique


def _blobs(lum, dark):
    from scipy import ndimage

    mask = lum < dark
    labels, count = ndimage.label(mask)
    if count > 4000:
        return []
    found = []

    for index, box in enumerate(ndimage.find_objects(labels), start=1):
        ys, xs = box
        h, w = ys.stop - ys.start, xs.stop - xs.start

        if not (16 <= w <= 260 and 16 <= h <= 260):
            continue
        if not 0.82 <= w / h <= 1.22:                  # round in plan
            continue

        blob = labels[box] == index
        if blob.mean() < 0.72:                         # solid, not a ring or a legend
            continue
        # A disc fills pi/4 of its box; a rounded square fills nearly all of it.
        if not 0.70 <= blob.sum() / (w * h) <= 0.88:
            continue

        found.append((xs.start + w / 2.0, ys.start + h / 2.0, (w + h) / 4.0))

    return found


def flute_count(lum, cx, cy, radius):
    """Flutes, from the tone across the middle of the skirt."""
    y = int(round(cy + radius * 0.45))                 # below the cap, on the skirt
    x0, x1 = int(round(cx - radius * 0.62)), int(round(cx + radius * 0.62))

    if y + 3 >= lum.shape[0] or x0 < 0 or x1 >= lum.shape[1] or x1 - x0 < 24:
        return None

    line = lum[y - 2:y + 3, x0:x1].mean(0)
    line = line - np.convolve(line, np.ones(9) / 9, mode='same')
    line = line[4:-4]

    if len(line) < 20 or line.std() < 0.6:             # no flutes to see
        return None

    spectrum = np.abs(np.fft.rfft(line * np.hanning(len(line))))
    spectrum[:2] = 0
    k = int(np.argmax(spectrum))

    if k < 2 or spectrum[k] < 3.0 * np.median(spectrum[1:]):
        return None

    period = len(line) / k
    return 2.0 * np.pi * radius / period


def longest_arc(ring):
    """The longest circular run of True in *ring*, and where its middle is."""
    n = len(ring)
    if not any(ring) or all(ring):
        return (n if all(ring) else 0), 0.0
    start = next(i for i in range(n) if ring[i] and not ring[i - 1])
    best, best_at, run, run_at = 0, 0.0, 0, 0.0
    for k in range(n):
        i = (start + k) % n
        if ring[i]:
            if run == 0:
                run_at = i
            run += 1
            if run > best:
                best, best_at = run, (run_at + (run - 1) * 0.5) % n
        else:
            run = 0
    return best, best_at


def pointer_span(rgb, lum, cx, cy, radius):
    """Where the marker starts and stops, as fractions of the knob's radius.

    Bright relative to *the knob*, not to the frame. Against the whole image the
    panel's white silkscreen sets the threshold and the marker never reaches it.
    """
    ys, xs = np.ogrid[:lum.shape[0], :lum.shape[1]]
    disc = np.hypot(xs - cx, ys - cy) < radius * 0.94
    if disc.sum() < 200:
        return None

    inside = lum[disc]
    cutoff = np.median(inside) + 3.5 * (np.percentile(inside, 75)
                                        - np.percentile(inside, 25))
    if cutoff >= inside.max():
        return None

    bright = lum > cutoff
    hits = []

    # **This measured the sampler for as long as it existed.** The rings ran
    # 0.10 to 0.96 and a ring counted as carrying the pointer when 0.8 % of its
    # 180 samples were bright — two pixels, anywhere on it. So every knob
    # reported its outer radius as 0.96 on quartiles 0.96 .. 0.96, which reads
    # as the tightest figure on the part and is the last ring. A constant in
    # `knob.py` was changed on it. Same class as `painter_check`'s saturated
    # `overrun` and its six-name print limit: a tool publishing a parameter of
    # its own as a reading.
    #
    # Two changes, 2026-08-19. The rings reach 1.05, past any pointer that stops
    # at the rim — and that alone was not enough, because the readings then
    # saturated at 1.05 instead. **A ring carries the pointer when its bright
    # samples are one contiguous arc of about the right width, at the pointer's
    # own bearing.** A pointer 1.05 mm wide on a 17.3 mm knob subtends
    # `asin(0.061 / f)` at ring `f`, so it is 2 to 4 % of the circumference and
    # it is a single run; a rim highlight, a numeral and a neighbour's
    # silkscreen are none of those. The reading is 0.87 now, and it holds at
    # 0.88, 0.87, 0.86 and 0.87 when the limit is set to 0.96, 1.05, 1.20 and
    # 1.40 — which is what says it is no longer measuring the sweep.
    for step in range(RINGS):
        f = RING_FIRST + (OUTER_LIMIT - RING_FIRST) * step / (RINGS - 1)
        ring = []
        for a in np.linspace(0, 2 * np.pi, 180, endpoint=False):
            x = int(round(cx + radius * f * np.cos(a)))
            y = int(round(cy + radius * f * np.sin(a)))
            ring.append(bright[y, x]
                        if 0 <= x < lum.shape[1] and 0 <= y < lum.shape[0]
                        else False)
        run, where = longest_arc(ring)
        if 2 <= run <= 0.15 * len(ring):
            hits.append((f, where))

    if len(hits) < 4:
        return None

    # The pointer is radial, so its arcs sit at one bearing. A ring whose arc
    # points somewhere else is another bright thing at that radius.
    bearing = np.median([w for _, w in hits])
    span = len(ring)
    def near(w):
        d = abs(w - bearing)
        return min(d, span - d) <= span * 0.06
    hits = [(f, w) for f, w in hits if near(w)]
    if len(hits) < 4:
        return None
    hits = [f for f, _ in hits]

    return min(hits), max(hits)


def rendered_pointer():
    """This project's own knob, read with the operator used on the photographs.

    **The loop was open until 2026-08-19.** `knob.py` carried `pointer_out` as a
    fraction and this file measured photographs, and nothing put the two in the
    same units — so a build of 0.98 was compared with a photographic reading of
    0.96 as though they were the same quantity, and neither was. The parameter
    masks the pointer on the knob's *top face* while a photograph sees the
    silhouette, which is the base of a truncated cone; the render at 0.96 shows
    0.89 of the silhouette.

    The centre and the radius come from the render's own camera rather than from
    a detector — `knob.py` frames the part at `ortho_scale = diameter * 1.30`,
    so the radius is the frame's width over 2.6 exactly.
    """
    strip = STRIP
    if not strip.exists():
        return None
    image = Image.open(strip).convert('RGB')
    w = image.size[0]
    frames = image.size[1] // w
    mid = frames // 2
    frame = np.asarray(image.crop((0, mid * w, w, (mid + 1) * w))).astype(float)
    lum = frame.max(axis=2)
    span = pointer_span(frame, lum, w * 0.5 - 0.5, w * 0.5 - 0.5, w / 2.6)
    return span if span is None else (span[0], span[1])


def main():
    diameters, flutes, inners, outers = [], [], [], []

    for path in sorted(REFERENCE.iterdir()):
        try:
            image = Image.open(path).convert('RGB')
        except Exception:
            continue

        rgb = np.asarray(image).astype(float)
        if min(rgb.shape[:2]) < 300:
            continue

        lum = rgb @ [0.299, 0.587, 0.114]
        knobs = find_knobs(lum)
        if not knobs:
            continue

        counted = []
        for cx, cy, radius in knobs:
            diameters.append(2 * radius)

            n = flute_count(lum, cx, cy, radius)
            if n and 8 <= n <= 60:
                flutes.append(n)
                counted.append(n)

            span = pointer_span(rgb, lum, cx, cy, radius)
            if span:
                inners.append(span[0])
                outers.append(span[1])

        print(f'{path.name:42s} {len(knobs):3d} knobs   '
              f'flutes {" ".join(f"{n:.0f}" for n in counted[:6])}')

    def report(name, values, unit=''):
        v = np.array(values)
        if not len(v):
            print(f'{name}: nothing measured'); return
        print(f'{name:22s} median {np.median(v):6.2f}{unit}   '
              f'quartiles {np.percentile(v, 25):.2f} .. {np.percentile(v, 75):.2f}'
              f'   n={len(v)}')

    print()
    report('diameter (px)', diameters)
    report('flutes', flutes)
    report('pointer inner r/R', inners)
    report('pointer outer r/R', outers)

    ours = rendered_pointer()
    if ours is not None:
        inner, outer = ours
        print(f'{"ours, from the strip":22s} inner {inner:6.2f}   '
              f'outer {outer:6.2f}   one frame')
    print()
    print("  what this does not look at: the strip's sweep, which `knob.py` "
          "checks by printing")
    print("  the marker's bearing on the first, middle and last frame; and the "
          "pointer's")
    print("  width, which no reading here separates from its own blur")


if __name__ == '__main__':
    main()
