"""Measure the faceplate itself — its tone and its chroma — against the caps.

Until now the panel was a proxy: a plate under the part, there to catch a
contact shadow and never looked at. Rendering the faceplate makes it the surface
the eye lands on, and the repository holds four different answers for its
colour, none of them measured:

    tools/blender/button.py   linear 0.085 0.095 0.105    the plate proxy
    tools/shadow_check.py     90 99 109                   its "unshadowed" value
    tools/verify_assets.py    74 82 91                    its sheet background
    ElectroTheme.h            90 99 109 / 66 74 83        panelTop / panelBase

As a **ratio against the cap beside it**, because that is the one statistic a
press photograph cannot spoil. Exposure differs frame to frame and an absolute
level carries that difference; but a cap's plateau is *parallel to the panel*,
so the two surfaces take the same irradiance whatever the light is doing and
from whatever angle the camera looks — and their ratio is the ratio of their
albedos, which is the number the renderer wants.

In **linear** light, never in sRGB. The ratio of two encoded values is not the
ratio of the quantities they encode; at these levels it is out by a third. That
is the shadow measurement's mistake said in a different coordinate.

Two things this got wrong on the first pass, both worth stating because both
look like measurements while they are running:

  * **the cap's tint is read, not declared.** The boxes were borrowed from
    shadow_check.py, whose third organ cap is a *pale* one — it reads 154 156
    161 — and labelling it black anchored the panel against an albedo thirteen
    times too dark. Nothing in the output looked wrong; two adjacent caps in one
    photograph simply disagreed by nine.
  * **the plate is found by its colour, not by its position.** Sampling a fixed
    band below the part put the red chassis into one frame's plate (175 78 87)
    and another control into six others. A Nord panel is dense; there is no
    direction in which a fixed offset is reliably still panel.

Both cap tints anchor the answer and both are printed, because the black cap
sits where press JPEGs crush their blacks and the pale one does not. The two
agreeing is what says the crush is not driving the result — one anchor could
not tell.

    python tools/panel_check.py [render.png ...]

Hand it a render and it measures the same statistic there, so the two sides are
compared by one instrument rather than by two that agree in principle. Such a
render needs the panel visible rather than composited away:

    blender --background --factory-startup --python tools/blender/button.py \
        -- out.png light opening=1 catcher=0

Boxes are recorded rather than found, for the reason verify_assets.py states: a
detector that mistakes a legend for a cap fails silently in exactly the way the
thing being checked did.
"""

import sys
from pathlib import Path

import numpy as np
from PIL import Image

ROOT = Path(__file__).resolve().parents[1]
REFERENCE = ROOT / 'content' / 'reference'

LONG, SHORT = 24.0, 13.0        # the block's own millimetres, from button.py
PLATEAU = 0.5                   # central fraction of a box that is flat top
KEEP_OUT = 2.5                  # mm round a part where the plate is shadowed
REACH = 12.0                    # mm out from a part to look for clear plate
DARK_CAP, PALE_CAP = 95, 110    # where a plateau's own level says which tint
PLATE_ALBEDO = (0.0853, 0.1082, 0.1425)   # what this instrument already settled

# (file, box, orientation, note). Boxes come from the two instruments that
# already use them — shadow_check.py's, chosen for having clear plate below, and
# verify_assets.py's, chosen for showing the part. The tint each one is comes
# out of the pixels.
CAPS = [
    ('NE6D-Organ-Section_1.jpg',       (596, 83, 657, 116),   'landscape', 'flat on'),
    ('NE6D-Organ-Section_1.jpg',       (668, 83, 729, 116),   'landscape', 'flat on'),
    ('NE6D-Organ-Section_1.jpg',       (740, 83, 801, 116),   'landscape', 'flat on'),
    ('ne7_pianocrop.jpg',              (134, 56, 211, 98),    'landscape', 'flat on'),
    ('Electro6_img3.jpg',              (740, 640, 890, 740),  'landscape', 'three quarter'),
    ('Electro6_img3.jpg',              (1650, 500, 1790, 600), 'landscape', 'three quarter'),
    ('Electro6_img3.jpg',              (825, 790, 975, 900),  'landscape', 'grazing'),
    ('Electro6_piano-section-angle.jpg', (520, 120, 700, 215), 'landscape', 'three quarter'),
    ('ns4_fx.jpg',                     (18, 435, 68, 524),    'portrait',  'flat on'),
    ('ns4_synth.jpg',                  (671, 359, 715, 429),  'portrait',  'angled'),
]


def linear(srgb):
    """sRGB 0..255 to linear light. The whole measurement lives on this."""
    v = np.asarray(srgb, dtype=float) / 255.0
    return np.where(v <= 0.04045, v / 12.92, ((v + 0.055) / 1.055) ** 2.4)


def luminance(lin):
    return float(np.asarray(lin) @ [0.2126, 0.7152, 0.0722])


def plateau_of(rgb, box):
    """The cap's flat top: the middle of the box.

    A percentile would be wrong here, and wrong in the direction that flatters
    the result. The brightest thing on a black cap is not its plateau but the
    hot line on the block's outer roll, so a top decile measures a specular
    highlight and reports the cap several times lighter than its paint.
    """
    x0, y0, x1, y1 = box
    dx = (x1 - x0) * (1.0 - PLATEAU) * 0.5
    dy = (y1 - y0) * (1.0 - PLATEAU) * 0.5
    patch = rgb[int(y0 + dy):int(y1 - dy), int(x0 + dx):int(x1 - dx)]
    return np.median(patch.reshape(-1, 3), axis=0)


def plate_near(rgb, box, px_per_mm):
    """Panel pixels around the part, chosen by colour and by distance.

    The colour rule is grain_check.py's, so the two instruments cannot disagree
    about what a plate is. The distance rule keeps the part's own contact shadow
    out — which is the quantity shadow_check.py measures, and would bias this
    one downwards if it were let in.
    """
    x0, y0, x1, y1 = box
    keep = int(KEEP_OUT * px_per_mm)
    reach = int(REACH * px_per_mm)

    top, bottom = max(0, y0 - reach), min(rgb.shape[0], y1 + reach)
    left, right = max(0, x0 - reach), min(rgb.shape[1], x1 + reach)
    region = rgb[top:bottom, left:right]

    if region.size == 0:
        return None, 'nothing round the part'

    red, green, blue = region[..., 0], region[..., 1], region[..., 2]
    is_plate = ((green > 55) & (green < 105)
                & (np.abs(red - blue) < 22) & (blue > red))

    ys, xs = np.mgrid[top:bottom, left:right]
    near = ((xs > x0 - keep) & (xs < x1 + keep)
            & (ys > y0 - keep) & (ys < y1 + keep))

    picked = region[is_plate & ~near]

    if len(picked) < 200:
        return None, f'only {len(picked)} plate pixels round it'

    lum = picked @ [0.299, 0.587, 0.114]
    spread = float(lum.std() / max(lum.mean(), 1.0))

    if spread > 0.18:
        return None, f'plate pixels are not one surface ({spread:.2f})'

    return np.median(picked, axis=0), None


STAGE4 = ROOT / 'content' / 'reference' / 'stage4'


def surfaces(rgb):
    """The three coplanar surfaces of a Stage panel, found by colour.

    The same rule `plate_near` uses for the slab, and its two neighbours: the
    red body, and the pale plastic of a header tab or a light cap. All three are
    parallel to each other and to the sheet, which is the condition the ratio
    argument needs.
    """
    red, green, blue = rgb[..., 0], rgb[..., 1], rgb[..., 2]
    lum = rgb @ [0.299, 0.587, 0.114]
    return {
        'body': (red > 110) & (red - green > 55) & (red - blue > 55),
        'plate': ((green > 55) & (green < 105)
                  & (np.abs(red - blue) < 22) & (blue > red)),
        # Bright, near-neutral and short of white: the silkscreen is white and
        # thin, the pale plastic is a surface.
        'pale': ((lum > 120) & (lum < 205)
                 & (rgb.max(axis=2) - rgb.min(axis=2) < 26)),
        # **The screen ink**, which is the brightest thing on a Nord panel and
        # is not paper-white. `panel.py` carries it as an unmeasured 0.75 grey
        # and says so; this is the reading that settles its direction, on the
        # same terms as the body and the pale — a ratio inside one surface
        # survives an exposure, a ratio between two does not.
        'ink': ((lum > 205)
                & (rgb.max(axis=2) - rgb.min(axis=2) < 30)),
    }


def body_and_pale():
    """What the four Stage 4 photographs will and will not settle.

    **They settle the chroma and not the level**, and the arithmetic says so
    rather than a judgement: taken as a ratio against the slab beside it — the
    statistic that works for a cap — the red body comes out at an albedo above
    1.0 on all four frames, and the pale plastic likewise. An albedo above 1 is
    not a colour, it is the measurement telling you its own assumption failed.
    Which assumption is clear enough: the ratio holds for two surfaces that
    share an irradiance *and* a gloss, and a matte slab beside glossy red
    plastic under a key light shares only the first.

    A colour's **direction** survives that, because it is a ratio inside one
    surface rather than between two. So the direction is what this reads, and
    the level stays where it was — which is still by eye, and still says so.
    """
    rows = []
    for path in sorted(STAGE4.glob('*.webp')):
        rgb = np.asarray(Image.open(path).convert('RGB')).astype(float)
        found = surfaces(rgb)
        if found['plate'].sum() < 800:
            continue
        plate = np.median(rgb[found['plate']], axis=0)
        for what in ('body', 'pale', 'ink'):
            if found[what].sum() < 800:
                continue
            got = np.median(rgb[found[what]], axis=0)
            lin_got, lin_plate = linear(got), linear(plate)
            rows.append({'file': path.name, 'what': what, 'srgb': got,
                         'n': int(found[what].sum()),
                         # Normalised on the **largest** channel, not on
                         # green. Nord's red has almost no green in it, so
                         # dividing by green amplified the noise in the one
                         # channel that has none: the same colour came out at
                         # R 44.7 on one frame and 67.7 on another, a spread of
                         # 23 on four photographs of one panel. On red it is
                         # 0.015 and 0.028.
                         'chroma': lin_got / max(lin_got.max(), 1e-6),
                         'ratio': lin_got / np.maximum(lin_plate, 1e-6)})
    return rows


def measure_render(path):
    """The same ratio on a render, where the plate needs no finding.

    Nothing on a rendered frame is a legend or a neighbouring control, so the
    corners are panel by construction — but they are still sampled rather than
    assumed opaque, because a frame rendered with the panel composited away
    (`catcher=1`, which is what every shipped asset uses) has transparent
    corners and would otherwise be measured as a very dark plate.
    """
    image = Image.open(path).convert('RGBA')
    rgba = np.asarray(image).astype(float)
    h, w = rgba.shape[:2]
    side = max(8, min(h, w) // 8)

    corners = [rgba[:side, :side], rgba[:side, -side:],
               rgba[-side:, :side], rgba[-side:, -side:]]
    solid = [c.reshape(-1, 4) for c in corners]
    solid = np.concatenate([s[s[:, 3] > 250] for s in solid]) if solid else []

    if len(solid) < 200:
        return None, 'corners are transparent — rendered with catcher=1?'

    plate = np.median(solid[:, :3], axis=0)

    dy, dx = int(h * (1.0 - PLATEAU) * 0.5), int(w * (1.0 - PLATEAU) * 0.5)
    cap = np.median(rgba[dy:h - dy, dx:w - dx, :3].reshape(-1, 3), axis=0)

    plate_lin, cap_lin = linear(plate), linear(cap)
    return {'plate': plate, 'cap': cap,
            'ratio': luminance(plate_lin) / max(luminance(cap_lin), 1e-6),
            'chroma': plate_lin / max(plate_lin[1], 1e-6)}, None


def main():
    rows, dropped = [], []

    for name, box, orientation, note in CAPS:
        path = REFERENCE / name
        if not path.exists():
            dropped.append((name, note, 'photograph missing'))
            continue

        rgb = np.asarray(Image.open(path).convert('RGB')).astype(float)
        width_mm = LONG if orientation == 'landscape' else SHORT
        px_per_mm = (box[2] - box[0]) / width_mm

        plate, why = plate_near(rgb, box, px_per_mm)
        if plate is None:
            dropped.append((name, note, why))
            continue

        cap = plateau_of(rgb, box)
        level = float(cap.mean())

        if level < DARK_CAP:
            tint = 'black'
        elif level > PALE_CAP:
            tint = 'light'
        else:
            dropped.append((name, note, f'cap plateau at {level:.0f} is neither tint'))
            continue

        cap_lin, plate_lin = linear(cap), linear(plate)
        ratio = luminance(plate_lin) / max(luminance(cap_lin), 1e-6)
        chroma = plate_lin / max(plate_lin[1], 1e-6)

        rows.append({'name': name, 'note': note, 'tint': tint, 'ratio': ratio,
                     'chroma': chroma, 'plate': plate, 'cap': cap})

    print(f'{"photograph":34s} {"view":14s} {"cap 8-bit":>13s} {"tint":>6s} '
          f'{"plate 8-bit":>13s} {"plate/cap":>10s} {"R:G:B":>17s}')
    for r in rows:
        c, p, q = r['cap'], r['plate'], r['chroma']
        print(f'{r["name"][:33]:34s} {r["note"]:14s} '
              f'{c[0]:4.0f} {c[1]:4.0f} {c[2]:4.0f} {r["tint"]:>6s} '
              f'{p[0]:4.0f} {p[1]:4.0f} {p[2]:4.0f} {r["ratio"]:10.2f} '
              f'{q[0]:6.3f} {q[1]:4.2f} {q[2]:5.3f}')

    for name, note, why in dropped:
        print(f'{name[:33]:34s} {note:14s}   dropped: {why}')

    if not rows:
        print('\nnothing measured')
        return

    print(f'\n{len(rows)} boxes, {len({r["name"] for r in rows})} photographs')

    anchors = {}
    for tint in ('black', 'light'):
        got = [r['ratio'] for r in rows if r['tint'] == tint]
        if got:
            anchors[tint] = float(np.median(got))
            print(f'  plate / {tint:5s} cap   median {anchors[tint]:6.2f}'
                  f'   quartiles {np.percentile(got, 25):.2f} .. '
                  f'{np.percentile(got, 75):.2f}   ({len(got)})')

    chroma = np.array([r['chroma'] for r in rows])
    print(f'  plate chroma R:G:B   median {np.median(chroma[:, 0]):.3f} 1.000 '
          f'{np.median(chroma[:, 2]):.3f}'
          f'   quartiles R {np.percentile(chroma[:, 0], 25):.3f} .. '
          f'{np.percentile(chroma[:, 0], 75):.3f}, '
          f'B {np.percentile(chroma[:, 2], 25):.3f} .. '
          f'{np.percentile(chroma[:, 2], 75):.3f}')

    # What the renderer wants. The caps' albedos are set and verified in
    # button.py, so the panel's follows from the measured ratio — one number
    # rather than the four the repository holds today.
    print('\n  panel albedo implied, linear, from each anchor:')
    med = np.median(chroma, axis=0)

    for tint, cap_albedo in (('black', 0.024), ('light', 0.330)):
        if tint not in anchors:
            continue
        rgb = cap_albedo * anchors[tint] * med / med[1]
        print(f'    from the {tint:5s} cap ({cap_albedo:.3f})   '
              f'{rgb[0]:.4f} {rgb[1]:.4f} {rgb[2]:.4f}')

    if len(anchors) == 2:
        spread = max(anchors.values()) / min(anchors.values())
        verdict = ('neither anchor is being dragged' if spread < 1.3 else
                   'a black cap reflects far more room than its albedo, so the '
                   'pale one is the reading to keep')
        print(f'\n  the two anchors disagree by x{spread:.2f} — {verdict}.')

    rows = body_and_pale()
    if rows:
        print('')
        print('  the body and the pale, on the four Stage 4 photographs')
        print(f'    {"photograph":28s} {"surface":8s} {"8-bit":>13s} '
              f'{"chroma R:G:B":>19s} {"albedo x plate":>15s}')
        for r in rows:
            g, c, q = r['srgb'], r['chroma'], r['ratio']
            print(f'    {r["file"][:27]:28s} {r["what"]:8s} '
                  f'{g[0]:4.0f} {g[1]:4.0f} {g[2]:4.0f} '
                  f'{c[0]:6.3f} {c[1]:5.3f} {c[2]:6.3f} '
                  f'{np.max(q * np.array(PLATE_ALBEDO)):14.2f}')
        for what in ('body', 'pale', 'ink'):
            got = np.array([r['chroma'] for r in rows if r['what'] == what])
            if not len(got):
                continue
            med = np.median(got, axis=0)
            print(f'    {what:8s} chroma median {med[0]:.3f} {med[1]:.3f}'
                  f' {med[2]:.3f}'
                  f'   spread R {got[:, 0].max() - got[:, 0].min():.3f}'
                  f'  G {got[:, 1].max() - got[:, 1].min():.3f}'
                  f'  B {got[:, 2].max() - got[:, 2].min():.3f}')
        worst = max(np.max(r['ratio'] * np.array(PLATE_ALBEDO)) for r in rows)
        print(f'    the last column is the albedo the ratio implies, and it'
              f' reaches {worst:.2f} — every pale reading is over 1.0 and the'
              ' body sits at 0.9 to 1.1,')
        print('    which is a paint reflecting all the light that falls on it.'
              ' These frames give the direction')
        print('    of both colours and not their level.')

    for path in sys.argv[1:]:
        got, why = measure_render(Path(path))
        print(f'\n  {Path(path).name}')

        if got is None:
            print(f'    {why}')
            continue

        c, p, q = got['cap'], got['plate'], got['chroma']
        print(f'    cap {c[0]:.0f} {c[1]:.0f} {c[2]:.0f}   '
              f'plate {p[0]:.0f} {p[1]:.0f} {p[2]:.0f}   '
              f'plate/cap {got["ratio"]:.2f}   '
              f'R:G:B {q[0]:.3f} {q[1]:.2f} {q[2]:.3f}')

        # Against the pale cap, which is the anchor the hardware side keeps.
        if 'light' in anchors:
            off = got['ratio'] / anchors['light']
            print(f'    against the hardware\'s {anchors["light"]:.2f}: '
                  f'x{off:.2f} — the render\'s panel is '
                  f'{"too light" if off > 1.0 else "too dark"} by that factor')


if __name__ == '__main__':
    main()
