"""Trace control and block positions out of the Stage 4 flat vector artwork.

The panel rework (`.scratch/stage4-3d/`) traces control positions from the
manual's flat vector art instead of computing them bottom-up. "Trace" here is an
instrument, not an eyeball: the flat art is a clean vector render, so a control
is a hole in its block's grey card, and the card is a large grey component. This
reads both off by connected components and classifies each hole by shape.

    py -3.13 tools/flat_trace.py <flat_art.png> [out_dir]

Writes, into out_dir (default alongside the art):
  * flat_trace.json     — blocks (grey cards) and controls (holes), in px and
                          normalised-to-art coordinates, classified knob/rocker/
                          led/other.
  * flat_trace_overlay.png — the detections drawn over the art, to confirm the
                          instrument before any number it prints is trusted.

Calibrate the overlay first. A verdict from an uncalibrated detector is worth
nothing (repo CLAUDE.md: étalonner le test avant de croire un verdict).
"""

import json
import sys
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw
from scipy import ndimage

# --- colour bands, measured on flat_layer_effects.png -----------------------
# red body (170,43,43); block-grey card L~82; rockers near-black L~50; knob disc
# a mid grey darker than the card; white pointers/text L~245.
CARD_L = (70, 100)        # grey card body
CARD_CHROMA = 16          # |R-G|,|G-B| below this is "grey"
DARK_MAX = 90             # a hole this dark on mean is a rocker/black paddle
KNOB_AREA = (1500, 4000)  # px^2 at this art scale; LEDs and boxed labels killed here
KNOB_CHROMA = 22          # a knob disc is neutral; a coloured LED dot is not
ROCKER_AREA = (300, 6000)
LED_AREA = (60, 300)      # indicator dots: below a rocker, above a text speck
LED_CHROMA = 38           # an LED is a coloured dot; grey text of the same size is not
ROCKER_L_MAX = 165        # excludes white boxed silkscreen labels
ROCKER_CHROMA = 30        # excludes red boxed labels (TO ROTARY)
MIN_BLOCK_AREA = 6000     # a block card is a large grey component


def grey_mask(im):
    r, g, b = im[..., 0], im[..., 1], im[..., 2]
    chroma = (np.abs(r - g) < CARD_CHROMA) & (np.abs(g - b) < CARD_CHROMA) & (
        np.abs(r - b) < CARD_CHROMA)
    return chroma & (r >= CARD_L[0]) & (r < CARD_L[1])


def circularity(area, bbox_h, bbox_w):
    """1.0 for a filled circle inscribed in its bbox; lower for rects/lines."""
    if bbox_h == 0 or bbox_w == 0:
        return 0.0
    disc = np.pi * (min(bbox_h, bbox_w) / 2.0) ** 2
    return area / disc if disc else 0.0


def main():
    if len(sys.argv) < 2:
        raise SystemExit(__doc__)
    art_path = Path(sys.argv[1])
    out_dir = Path(sys.argv[2]) if len(sys.argv) > 2 else art_path.parent
    out_dir.mkdir(parents=True, exist_ok=True)

    art = Image.open(art_path).convert('RGB')
    im = np.asarray(art).astype(int)
    H, W, _ = im.shape

    card = grey_mask(im)
    # blocks: separate cards by their red seams. Open to break 1px antialias
    # bridges, label the raw mask, keep large components. A per-block filled mask
    # gives the holes without merging neighbours across the red.
    card_open = ndimage.binary_opening(card, iterations=1)
    lab, n = ndimage.label(card_open)
    blocks = []
    block_ids = []
    for i in range(1, n + 1):
        ys, xs = np.where(lab == i)
        if xs.size < MIN_BLOCK_AREA:
            continue
        x0, x1, y0, y1 = xs.min(), xs.max(), ys.min(), ys.max()
        blocks.append({'px': [int(x0), int(y0), int(x1 - x0), int(y1 - y0)],
                       'area': int(xs.size), '_mask_id': i})
        block_ids.append(i)

    # controls = holes inside each block card, found per-block so a control is
    # only ever attributed to the card that encloses it.
    holes = np.zeros_like(card, dtype=bool)
    for i in block_ids:
        comp = lab == i
        filled = ndimage.binary_fill_holes(comp)
        holes |= filled & ~comp
    hlab, hn = ndimage.label(holes)
    controls = []
    for i in range(1, hn + 1):
        ys, xs = np.where(hlab == i)
        area = xs.size
        if area < LED_AREA[0]:      # below the smallest indicator is antialias/text speck
            continue
        x0, x1, y0, y1 = xs.min(), xs.max(), ys.min(), ys.max()
        bw, bh = x1 - x0 + 1, y1 - y0 + 1
        cx, cy = float(xs.mean()), float(ys.mean())
        px_rgb = im[ys, xs]
        mean_l = float(px_rgb.mean())
        chroma = float((px_rgb.max(axis=1) - px_rgb.min(axis=1)).mean())
        circ = circularity(area, bh, bw)
        aspect = bw / bh if bh else 0
        fill = area / (bw * bh)     # filled control ~0.6-0.95; text stroke ~0.2-0.5
        kind = 'other'
        if (KNOB_AREA[0] <= area <= KNOB_AREA[1] and 0.7 <= aspect <= 1.45
                and circ >= 0.72 and chroma <= KNOB_CHROMA):
            kind = 'knob'
        elif (ROCKER_AREA[0] <= area <= ROCKER_AREA[1] and fill >= 0.6
                and 0.2 <= aspect <= 5.0 and mean_l <= ROCKER_L_MAX
                and chroma <= ROCKER_CHROMA):
            # a filled rounded rect that is neutral and not white: a dark paddle
            # or a grey bevelled pill. Excludes the white boxed silkscreen labels
            # (A-WAH, LP FILTER, SENS…) by lightness and the red ones (TO ROTARY)
            # by chroma.
            kind = 'rocker'
        elif LED_AREA[0] <= area <= LED_AREA[1] and chroma >= LED_CHROMA:
            # an indicator dot is coloured (green/red/yellow); grey text specks of
            # the same size are not.
            kind = 'led'
        controls.append({
            'kind': kind, 'cx_px': round(cx, 1), 'cy_px': round(cy, 1),
            'px': [int(x0), int(y0), int(bw), int(bh)], 'area': int(area),
            'mean_l': round(mean_l, 1), 'chroma': round(chroma, 1),
            'circ': round(circ, 2), 'aspect': round(aspect, 2),
            'fill': round(fill, 2),
            'nx': round(cx / W, 4), 'ny': round(cy / H, 4)})

    data = {'art': art_path.name, 'art_px': [W, H],
            'blocks': [{k: v for k, v in b.items() if not k.startswith('_')}
                       for b in blocks],
            'controls': controls,
            'counts': {'blocks': len(blocks),
                       'knob': sum(c['kind'] == 'knob' for c in controls),
                       'rocker': sum(c['kind'] == 'rocker' for c in controls),
                       'led': sum(c['kind'] == 'led' for c in controls),
                       'other': sum(c['kind'] == 'other' for c in controls)}}
    (out_dir / 'flat_trace.json').write_text(json.dumps(data, indent=1))

    # overlay for calibration
    ov = art.convert('RGB').copy()
    d = ImageDraw.Draw(ov)
    for b in blocks:
        x, y, w, h = b['px']
        d.rectangle([x, y, x + w, y + h], outline=(255, 210, 0), width=2)
    colours = {'knob': (0, 220, 0), 'rocker': (60, 120, 255), 'led': (255, 170, 0),
               'other': (255, 0, 200)}
    for c in controls:
        x, y, w, h = c['px']
        d.rectangle([x, y, x + w, y + h], outline=colours[c['kind']], width=2)
        if c['kind'] == 'knob':
            d.ellipse([c['cx_px'] - 3, c['cy_px'] - 3, c['cx_px'] + 3, c['cy_px'] + 3],
                      fill=(0, 220, 0))
    ov.save(out_dir / 'flat_trace_overlay.png')

    print(json.dumps(data['counts'], indent=1))
    print('wrote', out_dir / 'flat_trace.json', 'and flat_trace_overlay.png')


if __name__ == '__main__':
    main()
