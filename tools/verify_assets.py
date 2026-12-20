"""Put every rendered asset beside the hardware it claims to be.

This exists because the check kept being skipped. A portrait button shipped as a
*disc* for several commits — the stadium degenerated when the height field was
handed its plateau short-side first — and nothing caught it, because no render
of a portrait cap was ever laid next to a photograph of one. Every landscape
comparison in the world would not have found it.

So the comparison is a command rather than a habit. One sheet, every control
class, hardware on the left and the render on the right at the same size.

    python tools/verify_assets.py [out.png]

Boxes are recorded here rather than found, because a detector that mistakes a
legend for a cap fails silently in the same way the thing it is checking did.
Each is a crop of a real part in a named frame, at a stated scale.
"""

import sys
from pathlib import Path

from PIL import Image, ImageDraw

ROOT = Path(__file__).resolve().parents[1]
REFERENCE = ROOT / 'content' / 'reference'
RENDERED = ROOT / 'content' / 'skin' / 'rendered'
SLATE = (71, 76, 84)      # the rendered panel; see tools/panel_check.py

# (label, reference file, crop box, rendered asset, how tall to draw the pair)
# Several angles per element, because one angle answers one question. A face-on
# view shows the highlight and hides the profile; a three-quarter shows the
# profile and foreshortens the plan; a grazing one shows the silhouette and
# little else. Each row below names which of those it is for.
PAIRS = [
    ('cap noir, a plat',
     'NE6D-Organ-Section_1.jpg', (592, 79, 661, 120), 'btn_horz_black.png', 150),
    ('cap noir, trois quarts',
     'Electro6_img3.jpg', (740, 640, 890, 740), 'btn_horz_black.png', 150),
    ('cap pale, trois quarts',
     'Electro6_img3.jpg', (1650, 500, 1790, 600), 'btn_horz_light.png', 150),
    ('cap pale, rasant',
     'Electro6_img3.jpg', (825, 790, 975, 900), 'btn_horz_light.png', 150),
    ('cap rouge, trois quarts',
     'Electro6_piano-section-angle.jpg', (520, 120, 700, 215), 'btn_horz_red.png', 150),
    ('cap portrait, a plat',
     'ns4_fx.jpg', (18, 435, 68, 524), 'btn_vert_black.png', 250),
    ('cap portrait, angle',
     'ns4_synth.jpg', (671, 359, 715, 429), 'btn_vert_black.png', 250),
    ('knob, trois quarts',
     'Electro6_img3.jpg', (596, 200, 764, 356), 'knob_medium@2x.png', 210),
    ('knob, a plat',
     'NE6D-Organ-Section_1.jpg', (128, 40, 200, 112), 'knob_medium@2x.png', 210),
    # The fader cap, and the crop is the Stage 4's because nothing older in the
    # reference set has a fader in it. Its index line is what the pair is for:
    # the render either carries the stripe the hardware does or it does not,
    # and that is visible at a glance where a dimension is not.
    ('fader, a plat',
     'stage4/stage4_piano.webp', (10, 355, 130, 430), 'fader_cap.png', 150),
]


def frame_of(image, asset):
    """One frame of a filmstrip, or the sprite itself."""
    w, h = image.size
    if h >= w * 2 and 'knob' in asset:          # a strip: take its middle frame
        frames = h // w
        mid = frames // 2
        return image.crop((0, mid * w, w, (mid + 1) * w))
    return image


def main():
    out_path = Path(sys.argv[1]) if len(sys.argv) > 1 else ROOT / 'asset_check.png'

    rows, width = [], 0
    for label, ref_name, box, asset, tall in PAIRS:
        ref_path, asset_path = REFERENCE / ref_name, RENDERED / asset
        if not ref_path.exists() or not asset_path.exists():
            print(f'skip {label}: missing {"reference" if not ref_path.exists() else "asset"}')
            continue

        photo = Image.open(ref_path).convert('RGB').crop(box)
        photo = photo.resize((int(tall * photo.width / photo.height), tall), Image.LANCZOS)

        art = frame_of(Image.open(asset_path).convert('RGBA'), asset)
        ground = Image.new('RGBA', art.size, SLATE + (255,))
        ground.alpha_composite(art)
        art = ground.convert('RGB')
        art = art.resize((int(tall * art.width / art.height), tall), Image.LANCZOS)

        rows.append((label, photo, art))
        width = max(width, photo.width + art.width + 40)

    height = sum(r[1].height for r in rows) + 34 * len(rows) + 10
    sheet = Image.new('RGB', (width + 20, height), SLATE)
    d = ImageDraw.Draw(sheet)

    y = 8
    for label, photo, art in rows:
        d.text((12, y), f'{label}      hardware  |  rendu', fill=(238, 242, 246))
        sheet.paste(photo, (10, y + 20))
        sheet.paste(art, (10 + photo.width + 20, y + 20))
        y += photo.height + 34

    sheet.save(out_path)
    print(f'{len(rows)} pairs -> {out_path}')


if __name__ == '__main__':
    main()
