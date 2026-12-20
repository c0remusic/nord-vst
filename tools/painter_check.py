"""Put the plugin's panel beside the mockup and refuse the disagreements.

    python tools/painter_check.py [plugin.png] [mockup.png]

**One table, three consumers is a claim about the data.** The composer, the
mockup and the plugin all read `panel_openings.json`, and two painters reading
one row can still disagree about what it means: a centre taken for a top-left
puts every cap half its width out, a diameter taken for a radius halves every
knob, and nothing in a build says either. So the plugin renders a sheet
headless (`nordvst_panel_render`) at the mockup's own 4 px/mm and this compares
them.

Three classes, and each is a real way two painters drift:

  * **size** — the two sheets are not the same pixels. Everything else is
    meaningless until this passes, so it is fatal and reported first.
  * **missing** — an opening the punch list carries has ink in one painter and
    bare panel in the other. A control drawn by one and forgotten by the other.
  * **shifted** — an opening whose ink sits at different places in the two.
    Measured as the offset between the two ink centroids inside the opening's
    own box, in millimetres, which is the units the disagreement would be
    argued in.

**What this does not look at**, declared because a checker that says PASS
should say what it did not read:

  * **the silkscreen.** Two font engines are two font engines: PIL renders
    Arial Narrow and JUCE asks the system for a face, and the glyphs will never
    be the same pixels. The composer's reserved ink rectangle is what both are
    held to, and `layout_check.py` is what checks that rectangle clears its
    neighbours. Legends are excluded from every class here.
  * **colour.** Both painters take the palette from `compose_panel.py` through
    a generator, so a colour can only differ if one of them stopped reading it
    — which the ink test would catch as `missing`, not as a shade.
  * **anti-aliasing and corner radii.** The ink test is a threshold against the
    plate; a rounded corner a pixel sharper in one painter moves no centroid.

Calibrated before being believed, by offsetting one sheet against the other:
2 mm produces 154 shifted openings and 0.75 mm produces none, which is the
floor doing what it says. One limit the calibration exposed — **the reported
offset understates a large one**, because a part shifted far enough clips
against its own box and its centroid stops following: a 2 mm shift reads as
1.43 mm on a knob. The class is right, the number in it is a lower bound.
"""

import sys
from pathlib import Path

import numpy as np
from PIL import Image

ROOT = Path(__file__).resolve().parents[1]
DESIGN = ROOT / '.scratch' / 'nord-plugin' / 'design'
DEFAULT_PLUGIN = DESIGN / 'v24-plugin.png'
DEFAULT_MOCKUP = DESIGN / 'v24-layout.png'
OPENINGS = ROOT / 'tools' / 'blender' / 'panel_openings.json'

INK = 26                # how far from the plate a pixel counts as a part
SHIFT_FLOOR = 0.75      # mm: half the panel's own grid, below which nobody can
                        # argue a control is in the wrong place


def ink_mask(rgb, plate):
    return np.abs(rgb - plate).max(axis=2) > INK


def plate_colour(rgb):
    """The most common colour in the sheet is the plate — it is 60 % of it."""
    flat = rgb.reshape(-1, 3).astype(np.int64)
    keys = (flat[:, 0] << 16) | (flat[:, 1] << 8) | flat[:, 2]
    values, counts = np.unique(keys, return_counts=True)
    top = int(values[counts.argmax()])
    return np.array([(top >> 16) & 255, (top >> 8) & 255, top & 255], float)


def centroid(mask):
    ys, xs = np.nonzero(mask)
    if len(xs) == 0:
        return None
    return float(xs.mean()), float(ys.mean())


def against_table(path):
    """One rendered sheet against the punch list, not against the other painter.

    **This is the mode the rendered parts need**, and the reason is measured
    rather than argued: comparing the skinned sheet with the drawn one reports
    18 shifted openings, every one a knob, at 1.0 to 1.4 mm. That is not a
    placement fault — it is the **contact shadow**. A rendered knob carries one
    and a drawn circle does not, so the ink centroid moves down and right by
    about a millimetre and the class fires on a difference it was never asked
    about. Raising the ink threshold makes it worse, not better: at 70 the
    drawn panel's own pale parts drop out and 78 openings disagree.

    So the skinned sheet is checked against the table it was drawn from. Two
    classes, and neither depends on how a part is drawn:

      * **empty** — an opening the table carries with no ink in its rectangle.
      * **overrun** — how far ink reaches outside an opening's rectangle. On this
        panel it **saturates**: every reading comes back as the search band's
        own width, because a panel this dense has another part inside 6 mm of
        almost every opening. Printed and not read, the same as the ladder's
        cell count in `fader_check.py`.
    """
    import json

    image = Image.open(path).convert('RGB')
    rgb = np.asarray(image).astype(float)
    mask = ink_mask(rgb, plate_colour(rgb))
    data = json.loads(OPENINGS.read_text(encoding='utf-8'))
    per_mm = image.size[0] / data['panel_mm'][0]

    print(f'  {path.name}  {image.size[0]} x {image.size[1]}  against '
          f'{len(data["openings"])} openings')

    empty, overrun = [], []
    for item in data['openings']:
        w = item.get('d', item.get('w', 0.0))
        h = item.get('d', item.get('h', 0.0))
        pad = int(6 * per_mm)
        x0 = int((item['x'] - w * 0.5) * per_mm)
        x1 = int((item['x'] + w * 0.5) * per_mm)
        y0 = int((item['y'] - h * 0.5) * per_mm)
        y1 = int((item['y'] + h * 0.5) * per_mm)
        inside = mask[y0:y1, x0:x1]
        if not inside.any():
            empty.append((item['id'], item['kind']))
            continue
        # How far the part's own ink reaches past its rectangle, looked for in
        # a band round it rather than over the whole sheet: a neighbour's ink
        # is not this part's overrun.
        wide = mask[max(0, y0 - pad):y1 + pad, max(0, x0 - pad):x1 + pad]
        ys, xs = np.nonzero(wide)
        if len(xs) == 0:
            continue
        out = max(0.0,
                  max(xs.max() - (x1 - max(0, x0 - pad)),
                      ys.max() - (y1 - max(0, y0 - pad)))) / per_mm
        overrun.append((out, item['id'], item['kind']))

    print(f'  empty     x{len(empty)}')
    for id, kind in empty[:12]:
        print(f'      {kind:8s} {id}')

    overrun.sort(reverse=True)
    reach = np.array([o for o, _, _ in overrun]) if overrun else np.zeros(1)
    band = 6.0 - 1.0 / per_mm      # a reading one pixel short of the band's
                                   # edge has already reached it
    stuck = int((reach >= band).sum())
    print(f'  overrun   median {np.median(reach):.2f} mm, '
          f'90th {np.percentile(reach, 90):.2f}, worst {reach.max():.2f}')
    print(f'            {stuck} of {len(reach)} readings saturate the 6.0 mm '
          f'search band')
    # **The list below is a print limit, not a count.** It was read as one —
    # "six openings overrun at 5.75 mm" stood in the state document as an
    # undiagnosed defect, when 156 of 173 readings were sitting on the band's
    # own edge and the six named were an arbitrary slice of the tie. The count
    # above is printed first for that reason, and the earlier caveat only fired
    # when *every* reading tied, which is a stricter condition than the trap.
    for out, id, kind in overrun[:6]:
        print(f'      {out:6.2f} mm  {kind:8s} {id}')
    if stuck:
        print('  a saturated reading is measuring the neighbours and not the')
        print("  shadow — printed and not read, like the ladder's cell count.")
        print('  A panel this dense has another part inside 6 mm of almost')
        print('  every opening.')

    print('  PASS' if not empty else f'  FAIL — {len(empty)} to close')
    return 0 if not empty else 1


def main():
    import json

    args = sys.argv[1:]
    if '--table' in args:
        args.remove('--table')
        return against_table(Path(args[0]) if args else DEFAULT_PLUGIN)
    plugin_path = Path(args[0]) if args else DEFAULT_PLUGIN
    mockup_path = Path(args[1]) if len(args) > 1 else DEFAULT_MOCKUP

    for path in (plugin_path, mockup_path):
        if not path.exists():
            print(f'  missing {path}')
            print('  build nordvst_panel_render and run compose_panel.py')
            return 2

    a = Image.open(plugin_path).convert('RGB')
    b = Image.open(mockup_path).convert('RGB')
    print(f'  plugin {a.size[0]} x {a.size[1]}   mockup {b.size[0]} x '
          f'{b.size[1]}')
    if a.size != b.size:
        print('  size      x1')
        print(f'      the two sheets are not the same pixels — {a.size} '
              f'against {b.size}.')
        print('      Re-render both from the same panel before reading '
              'anything below.')
        print('  FAIL — 1 to close')
        return 1
    print('  size      x0')

    ra = np.asarray(a).astype(float)
    rb = np.asarray(b).astype(float)
    ma = ink_mask(ra, plate_colour(ra))
    mb = ink_mask(rb, plate_colour(rb))

    data = json.loads(OPENINGS.read_text(encoding='utf-8'))
    per_mm = a.size[0] / data['panel_mm'][0]

    missing, shifted = [], []
    for item in data['openings']:
        w = item.get('d', item.get('w', 0.0))
        h = item.get('d', item.get('h', 0.0))
        x0 = int((item['x'] - w * 0.5) * per_mm) - 2
        x1 = int((item['x'] + w * 0.5) * per_mm) + 2
        y0 = int((item['y'] - h * 0.5) * per_mm) - 2
        y1 = int((item['y'] + h * 0.5) * per_mm) + 2
        sa, sb = ma[y0:y1, x0:x1], mb[y0:y1, x0:x1]
        ca, cb = centroid(sa), centroid(sb)
        if (ca is None) != (cb is None):
            missing.append((item['id'], item['kind'],
                            'the mockup' if ca is None else 'the plugin'))
            continue
        if ca is None:
            missing.append((item['id'], item['kind'], 'both'))
            continue
        off = np.hypot(ca[0] - cb[0], ca[1] - cb[1]) / per_mm
        if off > SHIFT_FLOOR:
            shifted.append((off, item['id'], item['kind']))

    print(f'  missing   x{len(missing)}')
    for id, kind, who in missing[:12]:
        print(f'      {kind:8s} {id:28s} nothing drawn by {who}')

    shifted.sort(reverse=True)
    print(f'  shifted   x{len(shifted)}   (over {SHIFT_FLOOR} mm, half the '
          f'panel grid)')
    for off, id, kind in shifted[:12]:
        print(f'      {off:6.2f} mm  {kind:8s} {id}')

    both = int((ma & mb).sum())
    either = int((ma | mb).sum())
    print(f'\n  ink agreement {both / max(either, 1) * 100:5.1f} %'
          f'   over the whole sheet, silkscreen included — two font engines'
          f' put a ceiling on this')

    bad = len(missing) + len(shifted)
    print('  PASS' if bad == 0 else f'  FAIL — {bad} to close')
    return 0 if bad == 0 else 1


if __name__ == '__main__':
    sys.exit(main())
