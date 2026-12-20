"""Compare the button's contact shadow against the hardware's.

As a ratio, and at fixed *millimetres*, because neither side survives being
sampled any other way. A ratio survives the two exposures being different, which
an absolute level does not; and a distance in pixels means 1.6 mm on a
photograph where the cap spans 61 px and 0.4 mm on a 224 px render, so the first
attempt at this compared the shadow's foot on one side with its far tail on the
other and reported the render twice too dark on that alone.

Sampled just outside the block on the side the shadow falls, against the same
plate well away from it.

    python tools/shadow_check.py
"""

from pathlib import Path

import numpy as np
from PIL import Image

ROOT = Path(__file__).resolve().parents[1]
REFERENCE = ROOT / 'content' / 'reference'
RENDERED = ROOT / 'content' / 'skin' / 'rendered'
# The plate a sprite is composited over: the panel as the renderer produces it,
# read off a frame with the panel left visible, by tools/panel_check.py. It was
# 90 99 109 here and 74 82 91 in verify_assets.py, neither measured and neither
# the same — so two instruments were laying the same sprite on two different
# panels. What makes this one right is not the number but where it comes from:
# the render, which is what the plugin will be blitting onto.
SLATE = (71, 76, 84)

NEAR = (0.4, 1.6)      # millimetres from the block's edge
FAR = (4.0, 7.0)

# (file, box) with the box on a cap whose plate is clear below it
CAPS = [('NE6D-Organ-Section_1.jpg', (596, 83, 657, 116)),
        ('NE6D-Organ-Section_1.jpg', (668, 83, 729, 116)),
        ('NE6D-Organ-Section_1.jpg', (740, 83, 801, 116)),
        ('ne7_pianocrop.jpg', (134, 56, 211, 98))]


def ratio(grey, box, px_per_mm):
    """Plate just under the block, over plate well away from it."""
    x0, y0, x1, y1 = box
    width = x1 - x0
    left, right = x0 + width // 4, x0 + 3 * width // 4

    def band(lo, hi):
        rows = [grey[y1 + d, left:right]
                for d in range(int(lo * px_per_mm) + 1, int(hi * px_per_mm) + 2)
                if y1 + d < grey.shape[0]]
        return np.median(np.concatenate(rows)) if rows else None

    near, far = band(*NEAR), band(*FAR)
    if near is None or far is None or far <= 0:
        return None
    return float(near / far)


def main():
    print(f'sampled {NEAR[0]}-{NEAR[1]} mm out, against {FAR[0]}-{FAR[1]} mm\n')

    hardware = []
    for name, box in CAPS:
        grey = np.asarray(Image.open(REFERENCE / name).convert('L')).astype(float)
        px_per_mm = (box[2] - box[0]) / 24.0
        got = ratio(grey, box, px_per_mm)
        if got:
            hardware.append(got)
            print(f'  {name:34s} {got:.2f}   ({px_per_mm:.1f} px/mm)')

    print(f'hardware median {np.median(hardware):.2f}\n')

    # The render gets its "away" value from the panel colour itself rather than
    # from a far band, because the sprite is framed tight and has none. That is
    # exact rather than a workaround: the plate behind the sprite *is* the slate,
    # so the unshadowed level is known without measuring it.
    #
    # Measuring it as a far band inside the sprite gave a ratio that got *darker*
    # as the world brightened, which is backwards — what was being measured there
    # was how the shadow catcher encodes into alpha, not the shadow.
    away = float(np.array(SLATE) @ [0.299, 0.587, 0.114])

    image = Image.open(RENDERED / 'btn_horz_black.png').convert('RGBA')
    a = np.asarray(image).astype(float)
    alpha = a[..., 3:4] / 255.0
    plate = np.full_like(a[..., :3], SLATE)
    grey = (a[..., :3] * alpha + plate * (1 - alpha)) @ [0.299, 0.587, 0.114]

    rows = np.where(alpha[..., 0].max(1) > 0.9)[0]
    cols = np.where(alpha[..., 0].max(0) > 0.9)[0]
    x0, y0, x1, y1 = cols.min(), rows.min(), cols.max(), rows.max()
    px_per_mm = (x1 - x0) / 24.0
    left, right = x0 + (x1 - x0) // 4, x0 + 3 * (x1 - x0) // 4

    rows_near = [grey[y1 + d, left:right]
                 for d in range(int(NEAR[0] * px_per_mm) + 1, int(NEAR[1] * px_per_mm) + 2)
                 if y1 + d < grey.shape[0]]
    near = float(np.median(np.concatenate(rows_near)))

    print(f'  render  {px_per_mm:.1f} px/mm, plate taken as the panel slate ({away:.0f})')
    print(f'  render  {near / away:.2f}')


if __name__ == '__main__':
    main()
