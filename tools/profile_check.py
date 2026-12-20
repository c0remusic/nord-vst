"""Compare a rendered button's tone profile against the photographed one.

Side by side, two images always look alike: the eye grades each against its own
surround and reports agreement. Two scan lines cannot. This prints the mean
luminance across and down the part for both, normalised to the same pixel grid,
and the places where the model is wrong are the places the two columns diverge.

The reference is an Electro 6 organ panel, flat on: the target machine, and
square enough for a profile to mean anything. The Electro 7 piano panel was used
first and is a *different moulding* — its plateau sits in a wider surround — so
matching one part against the other put 1.5 mm into the wrong place.

The box below is fitted rather than eyeballed: a search over origin and width at
the part's own 1.85 ratio, scored on how much darker the block's border is than
the panel just outside it. Sliding a hand-typed box six pixels left had put the
panel inside the crop and lost the right-hand slope entirely.

Every number is the mean of many scan lines. A single line puts the plateau's
foot wherever the JPEG noise happens to fall.

    python tools/profile_check.py <render.png> [--ref-only]
"""

import sys
from pathlib import Path

import numpy as np
from PIL import Image

REFERENCE = (Path(__file__).resolve().parents[1] / 'content' / 'reference'
             / 'NE6D-Organ-Section_1.jpg')
REF_BOX = (596, 83, 657, 116)         # a PERCUSSION cap, left top right bottom


def luminance(image):
    return np.asarray(image.convert('L')).astype(float)


def reference_profiles():
    x0, y0, x1, y1 = REF_BOX
    block = luminance(Image.open(REFERENCE))[y0:y1, x0:x1]
    return profiles(block)


def render_profiles(path, size):
    """The rendered part, cropped to its own silhouette and put on the same grid.

    The alpha channel carries the contact shadow as well as the part, so the
    silhouette is taken at a high threshold: at anything lower the crop grows by
    the shadow's reach and every feature lands a few pixels off.
    """
    image = Image.open(path).convert('RGBA')
    alpha = np.asarray(image).astype(float)[..., 3] / 255.0

    rows = np.where(alpha.max(1) > 0.85)[0]
    cols = np.where(alpha.max(0) > 0.85)[0]

    part = image.crop((cols.min(), rows.min(), cols.max() + 1, rows.max() + 1))
    return profiles(luminance(part.resize(size, Image.LANCZOS)))


def profiles(block):
    height, width = block.shape

    # Averaged over the middle half of the part, so the ends of the stadium do
    # not drag the plateau's own tone down into the profile.
    down = block[:, int(width * 0.3):int(width * 0.7)].mean(1)
    across = block[int(height * 0.33):int(height * 0.67), :].mean(0)
    return across, down


def bar(values, width=64):
    top = max(values.max(), 1.0)
    glyphs = ' .:-=+*#%@'
    return ''.join(glyphs[min(int(v / top * (len(glyphs) - 1)), len(glyphs) - 1)]
                   for v in np.interp(np.linspace(0, len(values) - 1, width),
                                      np.arange(len(values)), values))


def report(name, across, down):
    print(f'--- {name}')
    print(f'  across {bar(across)}')
    print(f'         {" ".join(f"{v:.0f}" for v in across[::4])}')
    print(f'  down   {bar(down, 40)}')
    print(f'         {" ".join(f"{v:.0f}" for v in down[::2])}')


def main():
    ref_across, ref_down = reference_profiles()
    report('photograph', ref_across, ref_down)

    for path in sys.argv[1:]:
        if path.startswith('--'):
            continue
        across, down = render_profiles(path, (len(ref_across), len(ref_down)))
        report(Path(path).name, across, down)

        # Scaled to the same mean before differencing: the render carries the
        # part's own exposure and the photograph carries a studio's, and an
        # absolute difference between them measures the lighting of two rooms
        # rather than the shape of one part.
        for label, mine, theirs in (('across', across, ref_across),
                                    ('down', down, ref_down)):
            scaled = mine * (theirs.mean() / max(mine.mean(), 1e-6))
            print(f'  {label} rms {np.sqrt(((scaled - theirs) ** 2).mean()):.1f}'
                  f'  peak {np.abs(scaled - theirs).max():.0f}'
                  f'  contrast {mine.max() / max(mine.min(), 1e-6):.1f}'
                  f' vs {theirs.max() / max(theirs.min(), 1e-6):.1f}')


if __name__ == '__main__':
    main()
