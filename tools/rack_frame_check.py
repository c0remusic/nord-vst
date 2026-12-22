"""How far each button of the rack stands from the middle of its red frame.

The rack's background (content/rack/background.jpg, the Blender rack of .scratch/stage4-3d) has the buttons and
their red frames in it. A frame is a ring of red paint that a button's black cap sits in; on the Stage 4 the cap
stands in its middle. For each frame this prints the cap's offset from the frame's middle, dx right and dy down,
in rack pixels and in mm, and fails when one is over 1 px.

    py -3.13 -X utf8 -I tools/rack_frame_check.py [image.jpg|png]

The cap is the frame's neutral dark: its drop shadow falls on red paint and reads red-brown, so it is left out.
mm: the rack is drawn at half its blocks' size, and rack.py's MARGIN of 56 block pixels is "about 4 mm", so
7 rack px to the mm. What it does not look at: a button with no red frame, and a frame whose cap is lit.
"""
import sys
from pathlib import Path

import numpy as np
from PIL import Image
from scipy import ndimage

ROOT = Path(__file__).resolve().parent.parent
PX_PER_MM = 56 / 4 / 2   # .scratch/stage4-3d/mod1/rack.py MARGIN = 56 block px, "about 4 mm"; the rack at half
LIMIT = 1.0
FRAMES = 9   # the rack's framed buttons, all in SYNTH (2026-12-21): one lost to the detector fails, as one more does


def frames(rgb):
    """(box, dx, dy) for every red frame with a dark cap inside, in reading order."""
    r, g, b = (rgb[..., i].astype(int) for i in range(3))
    red = (r > 150) & (g < 90) & (b < 90)
    # a cap can cut its frame's thin side in two: pieces of red 6 px apart are one frame
    labels, _ = ndimage.label(ndimage.binary_dilation(red, iterations=3))
    labels[~red] = 0
    cap = (np.maximum(np.maximum(r, g), b) < 45) & (abs(r - g) < 12) & (abs(g - b) < 14)
    found = []
    for i, sl in enumerate(ndimage.find_objects(labels)):
        h, w = sl[0].stop - sl[0].start, sl[1].stop - sl[1].start
        if not (40 < w < 260 and 40 < h < 340):
            continue
        if (labels[sl] == i + 1).sum() > 0.6 * w * h:   # red with nothing on it: a tag, a red cap
            continue
        ys, xs = np.nonzero(cap[sl])                    # the frame is the red's box, the cap the dark in it
        if len(xs) < 0.3 * w * h:
            continue
        dx = (xs.min() + xs.max()) / 2 - (w - 1) / 2
        dy = (ys.min() + ys.max()) / 2 - (h - 1) / 2
        found.append(((sl[1].start, sl[0].start, sl[1].stop - 1, sl[0].stop - 1), dx, dy))
    return sorted(found, key=lambda f: (f[0][1] // 100, f[0][0]))


def main():
    path = Path(sys.argv[1]) if len(sys.argv) > 1 else ROOT / 'content' / 'rack' / 'background.jpg'
    rgb = np.asarray(Image.open(path).convert('RGB'))
    found = frames(rgb)
    print(f'{path.name}: {len(found)} red frames with a cap')
    print('  frame (x0, y0, x1, y1)        dx px   dy px   dx mm   dy mm')
    worst = 0.0
    for box, dx, dy in found:
        worst = max(worst, abs(dx), abs(dy))
        flag = '' if max(abs(dx), abs(dy)) <= LIMIT else '  OFF'
        print(f'  {str(box):28} {dx:+6.1f}  {dy:+6.1f}  {dx / PX_PER_MM:+6.2f}  {dy / PX_PER_MM:+6.2f}{flag}')
    ok = len(found) == FRAMES and worst <= LIMIT
    print(f'{"PASS" if ok else "FAIL"}: {len(found)} of {FRAMES} frames, worst {worst:.1f} px ({worst / PX_PER_MM:.2f} mm), limit {LIMIT} px')
    return 0 if ok else 1


if __name__ == '__main__':
    sys.exit(main())
