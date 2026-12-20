"""Trace a skin bitmap into a clean SVG.

The button art in discoDSP Discovery's skin is drawn from Nord hardware —
Discovery is a Nord Lead emulation — and it is the best-shaded button available
without a photographic light rig. What it is not is scalable: five fixed sizes
per state, in an 8-bit palette, dithered. A column down the middle of one reads
193, 171, 140, 187, 150, 84, 176 where the eye sees a smooth bevel.

So this copies it rather than redrawing it: de-dither, quantise into bands of
equal tone, trace the boundary of each band, and write the bands out as filled
paths. The result is the same picture with the dither gone and no resolution
ceiling, in a file that can be read.

    python tools/trace_button.py <skin dir> <out dir>
    python tools/trace_button.py --photo <image> <out dir> <name> x,y,w,h [--neutral]

The second form traces a button out of a *photograph* of a panel instead, which
is the better source when there is one: it is the real moulding under real
light, rather than someone's drawing of it. It needs the crop box of the part,
takes the silhouette from a rounded rectangle because a photograph has no alpha
to take it from, and supersamples first — a button is forty pixels tall in a
press photo and the bands need somewhere to land.

Marching squares is written out here rather than imported: scikit-image is not
installed and this is sixty lines of it.
"""

import sys
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFilter
from scipy import ndimage

# The middle of a button is a straight extrusion, so the renderer nine-slices
# it: the two ends keep their geometry and the middle stretches. These are
# fractions of the short side, and they have to clear the rounded end plus the
# frame around it.
END_FRACTION = 0.55

BANDS = 14          # tones kept; below ten the bevel posterises visibly
SIMPLIFY = 0.30     # px, Douglas-Peucker tolerance
SMOOTH = 0.4        # px, only what a median filter leaves behind


def marching_squares(mask):
    """Boundaries of a boolean mask, as closed loops of (x, y) in pixel units.

    A pixel is a square, so the loops run along pixel edges rather than through
    centres — that keeps a flat edge flat instead of turning it into a staircase
    of half-pixel steps.
    """
    h, w = mask.shape
    # Edges of the mask: horizontal ones where the pixel above differs from the
    # pixel below, vertical ones likewise.
    segments = {}

    def add(a, b):
        segments.setdefault(a, []).append(b)

    for y in range(h + 1):
        for x in range(w):
            above = mask[y - 1, x] if y > 0 else False
            below = mask[y, x] if y < h else False
            if above != below:
                # Wind so the filled side is on the left.
                if below:
                    add((x, y), (x + 1, y))
                else:
                    add((x + 1, y), (x, y))

    for y in range(h):
        for x in range(w + 1):
            left = mask[y, x - 1] if x > 0 else False
            right = mask[y, x] if x < w else False
            if left != right:
                if left:
                    add((x, y), (x, y + 1))
                else:
                    add((x, y + 1), (x, y))

    loops = []
    while segments:
        start = next(iter(segments))
        loop = [start]
        node = start
        while True:
            nxt = segments.get(node)
            if not nxt:
                break
            step = nxt.pop()
            if not nxt:
                del segments[node]
            loop.append(step)
            node = step
            if node == start:
                break
        if len(loop) > 3:
            loops.append(loop)

    return loops


def simplify(points, tolerance):
    """Douglas-Peucker on a closed loop."""
    if len(points) < 3:
        return points

    pts = np.asarray(points, dtype=float)

    def recurse(lo, hi):
        if hi <= lo + 1:
            return []
        a, b = pts[lo], pts[hi]
        ab = b - a
        norm = np.hypot(*ab)
        rel = pts[lo + 1:hi] - a
        if norm < 1e-9:
            d = np.hypot(rel[:, 0], rel[:, 1])
        else:
            # Perpendicular distance to the chord. numpy dropped the 2-D cross
            # product, so this is it written out.
            d = np.abs(ab[0] * rel[:, 1] - ab[1] * rel[:, 0]) / norm
        k = int(np.argmax(d))
        if d[k] <= tolerance:
            return []
        k += lo + 1
        return recurse(lo, k) + [k] + recurse(k, hi)

    keep = [0] + recurse(0, len(pts) - 1) + [len(pts) - 1]
    return [tuple(pts[i]) for i in keep]


def rounded_mask(size, radius):
    """Alpha for a rounded rectangle, anti-aliased by supersampling."""
    w, h = size
    big = Image.new('L', (w * 4, h * 4), 0)
    ImageDraw.Draw(big).rounded_rectangle([0, 0, w * 4 - 1, h * 4 - 1],
                                          radius=radius * 4, fill=255)
    return big.resize((w, h), Image.LANCZOS)


def from_photo(path, out, name, box, upscale=6, radius=0.09, neutral=False):
    """Trace one button out of a photograph of a panel."""
    x, y, w, h = box
    crop = Image.open(path).convert('RGB').crop((x, y, x + w, y + h))

    # Neutral: the moulding is black or grey plastic, so any hue in the trace
    # came from something next to it. A JPEG bleeds a few pixels, and a cap
    # photographed inside one of Nord's red group outlines picked the red up in
    # its darkest bands — traced fills of #1a0c0a and #2b1615 on a part that is
    # neutral in the hand. Dropping chroma before banding is truer to the part
    # than cropping tighter, which would cost the black line round it.
    if neutral:
        crop = crop.convert('L').convert('RGB')
    crop = crop.resize((w * upscale, h * upscale), Image.LANCZOS)

    # A photograph has no alpha, so the silhouette is the shape the part is
    # known to be. Without it the corners of the crop trace as panel-coloured
    # bands wrapped round the button.
    part = crop.copy()
    # Off the short side, not the height: a portrait cap is twenty-seven pixels
    # across and fifty tall, and a radius taken from the long side rounds its
    # corners away.
    part.putalpha(rounded_mask(crop.size, radius * min(w, h) * upscale))

    scratch = Path(out) / f'{name}.crop.png'
    scratch.parent.mkdir(parents=True, exist_ok=True)
    part.save(scratch)

    # Tolerances scale with the supersampling, or they mean something different
    # here than they do on a bitmap traced at its own size.
    trace(scratch, out, name,
          tolerance=SIMPLIFY * upscale,
          median=5,
          min_area=upscale * upscale)
    scratch.unlink()


def trace(path, out, name, tolerance=SIMPLIFY, median=3, min_area=0):
    src = Image.open(path).convert('RGBA')
    w, h = src.size

    # De-dither with a median, which removes the alternation without moving the
    # edges — the palette fakes tones its eight-bit table does not hold by
    # checkerboarding two it does, and quantising that directly traces the
    # checkerboard. A blur would do it too and did, at the cost of smearing the
    # bevel into a haze and pulling the surround into the outer line; what is
    # left here is half a pixel, enough to settle the median's own steps.
    rgb = src.convert('RGB').filter(ImageFilter.MedianFilter(median))
    rgb = rgb.filter(ImageFilter.GaussianBlur(SMOOTH))

    arr = np.asarray(rgb, dtype=float)
    alpha = np.asarray(src.split()[-1], dtype=float) / 255.0
    luma = arr @ (0.299, 0.587, 0.114)

    inside = alpha > 0.5
    if not inside.any():
        raise SystemExit(f'{path}: nothing opaque')

    # Bands of equal population rather than equal value: the art spends most of
    # its pixels in the dark cap and would otherwise get two tones for it and
    # twelve for the bevel.
    values = luma[inside]
    edges = np.quantile(values, np.linspace(0.0, 1.0, BANDS + 1))
    edges = np.unique(np.round(edges, 3))

    paths = []
    for i in range(len(edges) - 1):
        lo = edges[i]
        # Every band paints everything above its floor, and the lighter bands
        # paint over it. Stacking that way means no seams: adjacent fills
        # overlap by a whole band instead of meeting on a shared edge.
        mask = inside & (luma >= lo)
        mask = ndimage.binary_closing(mask, np.ones((2, 2)))

        # Speckle. A photograph's grain and its JPEG blocks put single pixels on
        # the wrong side of a band edge, and each one costs a closed loop in the
        # file — the first traced photograph came out at 394 kB, nearly all of
        # it islands smaller than a source pixel.
        if min_area > 0:
            labels, count = ndimage.label(mask)
            if count:
                keep = np.zeros(count + 1, dtype=bool)
                sizes = ndimage.sum_labels(mask, labels, range(1, count + 1))
                keep[1:] = sizes >= min_area
                mask = keep[labels]

        if mask.sum() < 4:
            continue

        # The fill is the colour of *this* band, not of everything the mask
        # covers. Averaging the cumulative mask mixes every lighter tone into
        # every darker one, which greys a monochrome part and drags the hue off
        # a coloured one — the lit cap came out olive that way.
        hi = edges[i + 1]
        band = inside & (luma >= lo) & (luma < hi if i + 2 < len(edges) else luma <= hi)
        colour = arr[band].mean(axis=0) if band.any() else arr[mask].mean(axis=0)
        fill = '#%02x%02x%02x' % tuple(int(round(c)) for c in colour)

        d = []
        for loop in marching_squares(mask):
            pts = simplify(loop, tolerance)
            if len(pts) < 3:
                continue
            d.append('M ' + ' L '.join(f'{x:.2f} {y:.2f}' for x, y in pts) + ' Z')

        if d:
            paths.append((fill, ' '.join(d)))

    end = round(min(w, h) * END_FRACTION, 2)

    svg = [
        f'<svg xmlns="http://www.w3.org/2000/svg" width="{w}" height="{h}" '
        f'viewBox="0 0 {w} {h}" shape-rendering="geometricPrecision">',
        f'  <!-- Traced from {Path(path).name} by tools/trace_button.py. -->',
        f'  <!-- nine-slice end inset: {end} -->',
    ]
    for fill, d in paths:
        svg.append(f'  <path fill="{fill}" fill-rule="nonzero" d="{d}"/>')
    svg.append('</svg>')

    out_path = Path(out) / f'{name}.svg'
    out_path.write_text('\n'.join(svg), encoding='utf-8')
    print(f'{out_path.name}: {len(paths)} bands, {out_path.stat().st_size // 1024} kB')


def main():
    if len(sys.argv) > 1 and sys.argv[1] == '--photo':
        if len(sys.argv) < 6:
            raise SystemExit(__doc__)
        image, out, name = Path(sys.argv[2]), Path(sys.argv[3]), sys.argv[4]
        box = tuple(int(v) for v in sys.argv[5].split(','))
        out.mkdir(parents=True, exist_ok=True)
        from_photo(image, out, name, box, neutral='--neutral' in sys.argv)
        return

    if len(sys.argv) < 3:
        raise SystemExit(__doc__)

    skin, out = Path(sys.argv[1]), Path(sys.argv[2])
    out.mkdir(parents=True, exist_ok=True)

    # The largest of each ladder: tracing a small one and scaling up keeps its
    # staircases, and there is no cost to tracing the big one.
    for orientation in ('horz', 'vert'):
        for state in ('normal', 'pressed', 'blue'):
            src = skin / f'btn_{orientation}_{state}_40x.png'
            if src.exists():
                trace(src, out, f'btn_{orientation}_{state}')


if __name__ == '__main__':
    main()
