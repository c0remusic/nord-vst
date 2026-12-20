"""What a rendered sprite actually draws, against the opening it is blitted into.

    python tools/sprite_check.py

**The blind spot `painter_check` has by construction.** That tool asks whether
there is ink inside an opening's rectangle and whether the plugin and the
mockup agree about where it is. Both are true of a part drawn at four fifths of
its size, centred: the ink is in the rectangle, and both painters put it in the
same place. CLAUDE.md already names this — *"il demande de l'encre dans le
rectangle et non le sprite atteint-il le bord"* — and nothing measured it.

A rendered sprite is not a picture of the part alone. The camera frames it with
room around it, and the frame also carries what belongs *outside* the moulding:
the sheet's cut edge, the chamfer, and the contact shadow on alpha. The painter
blits the whole frame into the opening's rectangle, so everything the camera
left around the part lands **inside** the hole and the part shrinks by that
margin.

    opaque box in frame   what the panel draws for a 24 mm opening
    100 %                 24.0 mm
     82 %                 19.7 mm

**The alpha box is the part, and it can be corrected for.** The parts here have
hard silhouettes: a cap's edge crosses alpha 1 to 255 inside a pixel, so every
threshold from 16 to 250 puts the box within two pixels of the same place, and
outside it the frame is transparent rather than dark. `PanelSkin` measures each
sprite's box once at load and `drawFitted` scales the destination so **the part**
lands on the opening — the margin then falls outside, which is where a contact
shadow belongs.

**That fix was first written, judged a regression, and reverted on a misread.**
The skinned render showed the rocker's sprite apparently covering the legends
on both sides of it. It was not covering anything: the *sheet* was stale — it
bakes its silkscreen, it had been rendered before the layout changed, and it
was drawing the previous layout under a correctly placed part. Hence the sheet
check below, which is three lines and closes that whole class.

So this tool no longer fails on the margin, which is a property of the sprites
and is compensated at blit time. What it still fails on is a sheet that does
not match the table beside it.

**The threshold is alpha over 200, and it is chosen rather than measured.**
Alpha carries three things: the part is opaque, its contact shadow is partial,
and the empty frame is zero. Any threshold splits part from shadow somewhere
inside the shadow's own falloff, so the number moves — the caps read 91 % of
their frame at alpha over 16 and 82 % at over 200, and the difference is the
shadow. 200 keeps the soft edge out while a hard-edged moulding stays whole.
The table prints two thresholds so the reader can see the spread rather than
trust one line.

Exit status is 1 when the rendered sheet does not match the table beside it, so
it can gate a render like the other instruments do. The per-class margin is
reported and not failed on: the painter corrects for it.
"""

import hashlib
import json
import sys
from pathlib import Path

import numpy as np
from PIL import Image

ROOT = Path(__file__).resolve().parents[1]
SKIN = ROOT / 'content' / 'skin' / 'rendered'
TABLE = ROOT / 'tools' / 'blender' / 'panel_openings.json'

SOLID = 200             # alpha over this is the part rather than its shadow
SOFT = 16               # and over this is the part plus everything it casts

# Which sprite each class of opening is blitted with, and the opening whose
# millimetres to report it against. Recorded rather than discovered: a sprite
# named for a part is not proof the painter reaches for it, and this table is
# what `PanelPainter.cpp` actually does.
SPRITES = [
    ('button landscape', 'btn_horz_black.png', 'button', False),
    ('button portrait', 'btn_vert_black.png', 'button', True),
    ('rocker', 'rocker_black.png', 'rocker', True),
    ('lamp round', 'led_red_off.png', 'lamp', False),
    # The fader's sprite is the **cap that travels**, 16.6 x 10.0 mm, and not
    # the 4.5 mm slot the punch list carries: the two are separate numbers on
    # purpose, so the opening is the wrong thing to measure this one against.
    ('fader cap', 'fader_cap.png', 'fader cap', False),
    ('mark lit', 'mark_l_on.png', 'mark', False),
]


def extent(path, alpha):
    """The sprite's solid box, as a share of its frame and as an offset.

    Returns ``(fx, fy, cx, cy)``: the part's width and height over the frame's,
    and where its centre sits in the frame, 0.5 being the middle. The offset is
    not decoration — a contact shadow falls on one side, so a part framed with
    room for it is not centred in its own sprite and a painter that only
    rescales would slide it.
    """
    a = np.asarray(Image.open(path).convert('RGBA'))
    solid = a[:, :, 3] > alpha
    if not solid.any():
        return None
    ys, xs = np.where(solid)
    w, h = xs.max() - xs.min() + 1, ys.max() - ys.min() + 1
    return (w / a.shape[1], h / a.shape[0],
            (xs.min() + xs.max() + 1) * 0.5 / a.shape[1],
            (ys.min() + ys.max() + 1) * 0.5 / a.shape[0])


def openings():
    if not TABLE.exists():
        return {}
    data = json.loads(TABLE.read_text(encoding='utf-8'))
    sizes = {}
    for item in data['openings']:
        kind = item['kind']
        if kind == 'lamp':
            w = h = item['d']
        elif 'w' in item:
            w, h = item['w'], item['h']
        else:
            continue
        sizes.setdefault((kind, h > w), (w, h))
    # Two parts whose sprite is not their opening, stated rather than looked up
    sizes[('fader cap', False)] = (16.6, 10.0)
    sizes[('mark', False)] = (11.4 * 0.256, 11.4 * 0.432)
    return sizes


def sheet_is_current():
    """Whether the rendered sheet was made from the table beside it.

    **The sheet carries baked silkscreen**, so it goes stale on any change to
    the composition and nothing said so: it was rendered from a 978 x 458 mm
    panel and the table had moved to 996 x 445.5, which put every legend where
    it used to be. The skinned render then showed the *previous* layout — six
    names in one column, under the rocker that had replaced them — while the
    flat render, the mockup and `painter_check` all agreed with each other and
    passed, because none of them looks at the sheet.

    A pixel count cannot prove a sheet is current, but a mismatched aspect
    proves it is not, and that is the whole class of failure that was silent.
    """
    path = SKIN / 'panel.png'
    if not path.exists() or not TABLE.exists():
        return None
    data = json.loads(TABLE.read_text(encoding='utf-8'))
    w_mm, h_mm = data['panel_mm']
    w_px, h_px = Image.open(path).size
    want, got = w_mm / h_mm, w_px / h_px
    ok = abs(got - want) <= 0.005 * want

    # **The aspect cannot see a change that keeps the panel's size**, and one
    # arrived: section tabs and a reversed list moved no millimetre of the
    # sheet, so a render from before them passed as current and drew the
    # previous layout again. The renderer writes a digest of the table it read;
    # comparing it catches every change, including the ones that fit.
    sidecar = path.with_suffix('.json')
    digest = None
    if sidecar.exists():
        digest = json.loads(sidecar.read_text(encoding='utf-8')).get('table')
    live = hashlib.sha256(TABLE.read_bytes()).hexdigest()
    stale_promise = (sidecar.exists()
                     and sidecar.stat().st_mtime > path.stat().st_mtime + 1.0)
    if digest is None:
        ok = False
    elif digest != live:
        ok = False
    elif stale_promise:
        # **A sidecar younger than the sheet it vouches for has not been
        # earned.** The renderer wrote it before rendering for one version, so
        # for the twenty-five minutes a sheet takes, the digest named the table
        # while the PNG on disk was the previous one — and this check said PASS
        # over it, which is the exact failure the digest was added to prevent,
        # entered from the other end. Caught 2026-08-19, during such a render.
        ok = False
    return (ok, got, want, (w_px, h_px), digest, live, stale_promise)


def main():
    if not SKIN.is_dir():
        raise SystemExit(f'no rendered skin at {SKIN}')
    sizes = openings()

    print(f'  {"class":18s} {"frame":>10s} {"part / frame":>14s} '
          f'{"with shadow":>13s} {"centre":>13s} {"opening":>12s} '
          f'{"drawn":>13s}')
    worst = 1.0
    for name, file, kind, turned in SPRITES:
        path = SKIN / file
        if not path.exists():
            print(f'  {name:18s} missing: {file}')
            continue
        hard = extent(path, SOLID)
        soft = extent(path, SOFT)
        frame = Image.open(path).size

        mm = sizes.get((kind, turned)) if kind else None
        drawn = (f'{mm[0] * hard[0]:5.2f} x {mm[1] * hard[1]:<5.2f}'
                 if mm else ' ' * 13)
        want = f'{mm[0]:5.2f} x {mm[1]:<5.2f}' if mm else ' ' * 12
        worst = min(worst, hard[0], hard[1])

        print(f'  {name:18s} {frame[0]:4d}x{frame[1]:<5d} '
              f'{hard[0]:6.1%} {hard[1]:5.1%} {soft[0]:6.1%} {soft[1]:5.1%} '
              f'{hard[2]:6.3f} {hard[3]:5.3f} {want:>12s} {drawn:>13s}')

    sheet = sheet_is_current()
    print()
    if sheet is None:
        print('  no sheet rendered, so nothing to check it against')
    else:
        ok, got, want, size, digest, live, stale_promise = sheet
        print(f'  sheet {size[0]}x{size[1]} px, aspect {got:.3f} against the '
              f"table's {want:.3f}   {'current' if ok else 'STALE'}")
        if digest is None:
            print('  no sidecar beside the sheet: it was rendered before the '
                  'digest existed, so nothing can say which table it read')
        elif digest != live:
            print(f'  table digest {digest[:12]} against the live '
                  f'{live[:12]} — the sheet was made from another table')
        elif stale_promise:
            print('  the sidecar is younger than the sheet it vouches for, so '
                  'it was written by a render')
            print('  that had not finished — or had not started')
        if not ok:
            print('  the sheet carries baked silkscreen: a stale one draws the '
                  'previous layout')

    print(f'  the worst class fills {worst:.1%} of its frame, and '
          f'`drawFitted` scales each sprite by its own box')
    if sheet is not None and not sheet[0]:
        print('  FAIL — the rendered sheet does not match the table beside it')
        return 1
    print('  PASS')
    return 0


if __name__ == '__main__':
    sys.exit(main())
