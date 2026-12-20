"""Put a drawn control on top of the photograph of the part, in transparency.

Judging a drawn control beside a photograph fails in a way that is easy to miss:
the eye compares them against whatever surrounds each one. The drawn portrait
cap looked far too dark next to its photograph and measured *brighter* — the
render sits on pale panel and the crop sits on dark slate.

Superimposing removes that. Four panels: the photograph, the drawing, the two at
half weight, and their difference amplified. The blend says whether the shapes
register; the difference says where they do not, and it is unforgiving about a
lip a pixel out or a corner radius that is nearly right.

    python tools/overlay_check.py <photo> x,y,w,h <drawn.png> [out.png]

The drawn image is expected at an integer multiple of the crop. `tools/ui_check`
wrote those until 2026-08-19, when the hand-drawn vocabulary it rendered was
removed; anything that can write a part at a stated multiple of panel size does
as well, and `nordvst_panel_render` at a large `px/mm` is the one here.
"""

import sys
from pathlib import Path

from PIL import Image, ImageChops

GAP = 16
BACKDROP = (30, 30, 34)


def main():
    if len(sys.argv) < 4:
        raise SystemExit(__doc__)

    photo_path, box, drawn_path = sys.argv[1], sys.argv[2], sys.argv[3]
    out = Path(sys.argv[4]) if len(sys.argv) > 4 else Path('overlay.png')

    x, y, w, h = (int(v) for v in box.split(','))

    drawn = Image.open(drawn_path).convert('RGB')
    photo = (Image.open(photo_path).convert('RGB')
             .crop((x, y, x + w, y + h))
             .resize(drawn.size, Image.LANCZOS))

    blend = Image.blend(photo, drawn, 0.5)
    # Times three, because the differences that matter here are a handful of
    # counts and invisible at unity.
    diff = ImageChops.difference(photo, drawn).point(lambda v: min(255, v * 3))

    panels = (photo, drawn, blend, diff)
    sheet = Image.new('RGB',
                      (drawn.width * 4 + GAP * 3, drawn.height), BACKDROP)

    for i, panel in enumerate(panels):
        sheet.paste(panel, (i * (drawn.width + GAP), 0))

    sheet.save(out)
    print(f'{out}: photo | drawn | blend | difference x3')


if __name__ == '__main__':
    main()
