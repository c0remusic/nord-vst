"""Lift the panel's silkscreen out of the manual's artwork.

The legends are the difference between a punched slate sheet and something that
reads as a Nord. They are also the one thing on the page the artwork is
unarguably authoritative about, for the same reason it is authoritative about
positions and worthless about sizes: a manual redraws a part to be legible, and
transcribes a legend to be correct.

They are **outlines, not text**. Asking the page for its words returns the
OLED's contents and nothing else, so what comes out here is geometry: one SVG
path per drawn glyph, in millimetres, on the same origin as
panel_openings.json — the crop's top left corner, y running down.

The glyph height is a check rather than an output. It measures 1.89 pt, which on
the cap's scale is 2.9 mm of cap height: a real silkscreen. The lamps on the
same page measure 4.8 mm against a part that is 3.2, so the artwork is not
uniformly enlarged — the text is drawn true and the components are not, which is
what a manual does and what makes reading a size off one of them a mistake.

    python tools/extract_legends.py <manual.pdf> <out.svg> [<labels.json>]

The JSON groups glyphs into labels by proximity and gives each one's box, which
is what names a control: a legend belongs to the opening it sits under.
"""

import json
import sys
from pathlib import Path

import pymupdf

from extract_panel import CROP, PANEL_PAGE
from gen_layout import inside_crop, openings

INK = 0.90              # a fill this bright is white silkscreen
GLYPH = 5.0             # points; anything larger is a component, not a letter
GAP = 1.30              # points between glyphs of one word, from their spacing
LINE = 1.10             # points of baseline drift still counted as one line


def ink_paths(page):
    """Every white-filled path small enough to be a letter.

    Round shapes are excluded by their own item type rather than by size: the
    lamps are 3.08 pt circles and sit squarely inside the glyph band, so a size
    rule alone collects 49 of them and the panel comes back spelled with dots.
    """
    found = []

    for drawing in page.get_drawings():
        rect = drawing['rect']
        if not inside_crop(rect):
            continue

        if rect.width <= 0 or rect.height <= 0:
            continue
        if rect.width > GLYPH or rect.height > GLYPH:
            continue

        fill = drawing.get('fill')
        if fill is None or min(fill) < INK:
            continue

        kinds = {item[0] for item in drawing['items']}
        if kinds == {'c'} and abs(rect.width - rect.height) / max(rect.width, rect.height) < 0.05:
            continue

        found.append(drawing)

    return found


def as_path(drawing, origin, scale):
    """One SVG path, in millimetres from the crop's top left.

    Segments are **chained**, and that is the whole of this function. A glyph is
    a closed contour of lines and cubics laid end to end; emitted as one `M` per
    segment they become that many open subpaths, and filling those gives a
    letter made of slivers. The first attempt did exactly that and the panel
    came back spelling PROGRAM as a scatter of arcs — legible enough as
    positions to look like it had worked.

    A new `M` is written only where the pen actually lifts: when a segment does
    not start where the last one ended.
    """
    def point(p):
        return f'{(p.x - origin[0]) / scale:.3f},{(p.y - origin[1]) / scale:.3f}'

    out = []
    here = None

    def moved_to(p):
        nonlocal here
        if here is None or abs(p.x - here.x) > 1e-6 or abs(p.y - here.y) > 1e-6:
            if here is not None:
                out.append('Z')
            out.append(f'M{point(p)}')
        here = p

    for item in drawing['items']:
        kind = item[0]

        if kind == 'l':
            moved_to(item[1])
            out.append(f'L{point(item[2])}')
            here = item[2]
        elif kind == 'c':
            moved_to(item[1])
            out.append(f'C{point(item[2])} {point(item[3])} {point(item[4])}')
            here = item[4]
        elif kind == 're':
            rect = item[1]
            if here is not None:
                out.append('Z')
            out.append(f'M{point(rect.tl)} L{point(rect.tr)} L{point(rect.br)} '
                       f'L{point(rect.bl)} Z')
            here = None
        elif kind == 'qu':
            quad = item[1]
            if here is not None:
                out.append('Z')
            out.append(f'M{point(quad.ul)} L{point(quad.ur)} L{point(quad.lr)} '
                       f'L{point(quad.ll)} Z')
            here = None

    if here is not None:
        out.append('Z')

    return ' '.join(out)


def labels(drawings):
    """Glyphs grouped into words, by the spacing the page itself uses.

    Two glyphs belong to one label when they share a line and the gap between
    them is under a letter's width. Nothing here reads what the label says —
    the shapes are outlines and there is no text to recover — so a label is a
    box, and what names it is the control it sits against.
    """
    boxes = sorted((d['rect'] for d in drawings), key=lambda r: (round(r.y0, 1), r.x0))
    groups = []

    for rect in boxes:
        for group in groups:
            same_line = abs(group['y0'] - rect.y0) < LINE
            near = rect.x0 - group['x1'] < GAP and rect.x0 >= group['x0'] - GAP
            if same_line and near:
                group['x1'] = max(group['x1'], rect.x1)
                group['y0'] = min(group['y0'], rect.y0)
                group['y1'] = max(group['y1'], rect.y1)
                group['n'] += 1
                break
        else:
            groups.append({'x0': rect.x0, 'x1': rect.x1,
                           'y0': rect.y0, 'y1': rect.y1, 'n': 1})

    return groups


def main(pdf_path, svg_path, json_path=None):
    document = pymupdf.open(pdf_path)
    page = document[PANEL_PAGE]

    # The same scale the openings are on, taken from the same place, so the ink
    # and the holes cannot drift apart.
    scale = openings(page)['scale_pt_per_mm']
    origin = (CROP.x0, CROP.y0)
    width, height = CROP.width / scale, CROP.height / scale

    drawings = ink_paths(page)
    paths = [as_path(d, origin, scale) for d in drawings]
    paths = [p for p in paths if p]

    # A registration rectangle on the viewBox, and it is load-bearing rather
    # than decorative. Anything importing this file has to know where the ink
    # sits on the panel, and the ink's own bounding box does not say: its
    # leftmost glyph is not the panel's left edge, and its extent is not the
    # panel's width. Scaling and placing by that box stretches the legends to
    # fit the plate and slides them into the corner — 1.2 mm out, which is
    # enough to put a legend on the wrong side of a gap and little enough to
    # look like a rendering difference.
    svg = [f'<svg xmlns="http://www.w3.org/2000/svg" width="{width:.3f}mm" '
           f'height="{height:.3f}mm" viewBox="0 0 {width:.3f} {height:.3f}">',
           '<g id="registration" fill="none" stroke="none">',
           f'  <path d="M0,0 L{width:.3f},0 L{width:.3f},{height:.3f} '
           f'L0,{height:.3f} Z"/>',
           '</g>',
           '<g fill="#ffffff" stroke="none">']
    svg += [f'  <path d="{d}"/>' for d in paths]
    svg += ['</g>', '</svg>', '']

    Path(svg_path).write_text('\n'.join(svg), encoding='utf-8')

    heights = sorted(d['rect'].height for d in drawings)
    median = heights[len(heights) // 2]
    print(f'  {len(paths)} ink paths, glyph height median {median:.2f} pt '
          f'= {median / scale:.2f} mm')
    print(f'  -> {svg_path}')

    if json_path is None:
        return

    groups = labels(drawings)
    found = [{'x': (g['x0'] - origin[0]) / scale,
              'y': (g['y0'] - origin[1]) / scale,
              'w': (g['x1'] - g['x0']) / scale,
              'h': (g['y1'] - g['y0']) / scale,
              'glyphs': g['n']} for g in groups]

    Path(json_path).write_text(json.dumps(
        {'note': 'silkscreen label boxes in mm, same origin as '
                 'panel_openings.json; the artwork carries outlines, not text, '
                 'so a label is a box and the control beside it is its name',
         'panel_mm': [width, height],
         'labels': found}, indent=2), encoding='utf-8')

    print(f'  {len(found)} labels, {sum(g["n"] for g in groups)} glyphs')
    print(f'  -> {json_path}')


if __name__ == '__main__':
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    main(*sys.argv[1:4])
