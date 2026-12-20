"""Stack a knob's rendered frames into the filmstrip the painter blits.

    python tools/stack_frames.py

`tools/blender/knob.py` writes 99 square frames into
`content/skin/rendered/frames/`. The painter loads one PNG, `knob_medium.png`,
with those frames laid end to end down a single column, and `@2x` beside it.
Nothing in this repository turned the first into the second: the strip was
assembled by hand in one session and every later run of `knob.py` wrote frames
that nobody stacked, so the asset on disk and the model that produced it could
part without any command noticing. Found on 2026-08-19, when the pointer's
radius was corrected and the strip had to be rebuilt.

**The strip is written at the frame's own size and downsampled once.** The
frames are 192 px, which is the `@2x` asset outright; `knob_medium.png` is that
column resized by half in one operation rather than 99 separate resizes, so
every frame lands on the same pixel grid. Resizing frame by frame is how a strip
acquires a highlight that jitters between frames while each frame on its own
looks right.

Only rotation needs a strip at all — a knob's highlight has to stay anchored to
the key light while the part turns, which no single sprite can do. Buttons and
lamps are state sprites and the fader translates one image.
"""

import sys
from pathlib import Path

from PIL import Image

ROOT = Path(__file__).resolve().parents[1]
SKIN = ROOT / 'content' / 'skin' / 'rendered'
FRAMES = SKIN / 'frames'
STRIP = SKIN / 'knob_medium.png'
STRIP_2X = SKIN / 'knob_medium@2x.png'


def frames():
    found = sorted(FRAMES.glob('knob_*.png'))
    if not found:
        raise SystemExit(f'no frames in {FRAMES} — run tools/blender/knob.py')
    return found


def main():
    paths = frames()
    images = [Image.open(p).convert('RGBA') for p in paths]
    w, h = images[0].size
    if w != h:
        raise SystemExit(f'a frame is {w} x {h}; the strip assumes square')
    odd = [p.name for p, im in zip(paths, images) if im.size != (w, h)]
    if odd:
        raise SystemExit(f'frames disagree about size: {", ".join(odd[:4])}')

    strip = Image.new('RGBA', (w, h * len(images)))
    for index, image in enumerate(images):
        strip.paste(image, (0, index * h))
    strip.save(STRIP_2X)

    half = strip.resize((w // 2, (h * len(images)) // 2), Image.LANCZOS)
    half.save(STRIP)

    print(f'  {len(images)} frames of {w} x {h}')
    print(f'  -> {STRIP_2X}  {strip.size[0]} x {strip.size[1]}')
    print(f'  -> {STRIP}  {half.size[0]} x {half.size[1]}')
    print('  what this does not look at: whether the frames are the sweep they '
          'claim —\n  `knob.py` prints a marker angle for the first, middle and '
          'last, and that is\n  the check for it')
    return 0


if __name__ == '__main__':
    sys.exit(main())
