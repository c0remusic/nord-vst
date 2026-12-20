"""Judge the editor's look at each display scale (editor ticket 01).

    py -3.13 -I tools/editor_scale_check.py <snap dir> [montage.png]

Reads the PNGs `nordvst_editor_bench --snap <dir>` writes: `3195_1.0.png`, the
editor drawn at the rack's own size (every sprite at 1:1), and `<width>_<scale>.png`
for the default and full-screen widths at physical scales 1, 1.5 and 2.

The reference for a render of physical width W is the 1:1 render resampled to W
with Lanczos: what the panel would look like if every part were scaled with care.
Each crop (a knob, a fader cap, a lamp, the SYNTH screen's text, a patch of
background) is compared on two numbers:

- `rms`: the root-mean-square difference to the reference, 0..255;
- `sharp`: the crop's mean gradient magnitude over the reference's. Under 1 the
  render is softer than the reference (blur); over 1 it carries edges the
  reference does not (aliasing, ringing).

What it does not look at: anything outside the five crops, colour shifts the
gradient does not see (rms catches them only in aggregate), and the on-screen
renderer: the renders are JUCE's software renderer, not Direct2D.
"""

import sys
from pathlib import Path

import numpy as np
from PIL import Image

RACK_W = 3195.0

# rack pixel rectangles (x0, y0, x1, y1), from source/plugin/RackLayout.h
CROPS = {
    "knob synth/RATE": (2470.8 - 80, 290.1 - 80, 2470.8 + 80, 290.1 + 80),
    "fader piano/A": (90.6 - 70, 200.0, 90.6 + 70, 530.0),
    "lamp piano/KB ZONE": (154.8 - 30, 1248.4 - 30, 154.8 + 30, 1248.4 + 30),
    "screen synth": (1552.8, 158.8, 2094.0, 437.5),
    "background": (1000.0, 1500.0, 1200.0, 1700.0),
}


def grey(im):
    return np.asarray(im.convert("L"), dtype=np.float64)


def sharpness(a):
    gy, gx = np.gradient(a)
    return float(np.mean(np.hypot(gx, gy)))


def main():
    if len(sys.argv) < 2:
        print(__doc__)
        return 2
    snap = Path(sys.argv[1])
    full = Image.open(snap / "3195_1.0.png").convert("RGB")
    renders = sorted(p for p in snap.glob("*_*.png") if p.name != "3195_1.0.png")
    tiles = []
    print(f"{'render':<14}{'crop':<22}{'rms':>7}{'sharp':>8}")
    for path in renders:
        im = Image.open(path).convert("RGB")
        ref = full.resize(im.size, Image.LANCZOS)
        k = im.width / RACK_W
        for name, (x0, y0, x1, y1) in CROPS.items():
            box = tuple(int(round(v * k)) for v in (x0, y0, x1, y1))
            a, b = im.crop(box), ref.crop(box)
            ga, gb = grey(a), grey(b)
            rms = float(np.sqrt(np.mean((ga - gb) ** 2)))
            ratio = sharpness(ga) / max(sharpness(gb), 1e-9)
            print(f"{path.stem:<14}{name:<22}{rms:7.1f}{ratio:8.2f}")
            tiles.append((path.stem, name, a, b))
    if len(sys.argv) > 2:
        # each crop beside its reference, blown up to one height with nearest, so pixels stay pixels
        h = 160
        rows = []
        for stem, name, a, b in tiles:
            s = h / a.height
            size = (max(1, int(a.width * s)), h)
            row = Image.new("RGB", (2 * size[0] + 8, h), (40, 40, 40))
            row.paste(a.resize(size, Image.NEAREST), (0, 0))
            row.paste(b.resize(size, Image.NEAREST), (size[0] + 8, 0))
            rows.append(row)
        width = max(r.width for r in rows)
        sheet = Image.new("RGB", (width, sum(r.height + 4 for r in rows)), (20, 20, 20))
        y = 0
        for r in rows:
            sheet.paste(r, (0, y))
            y += r.height + 4
        sheet.save(sys.argv[2])
        print(f"montage: {sys.argv[2]} (render left, reference right; {len(rows)} rows)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
