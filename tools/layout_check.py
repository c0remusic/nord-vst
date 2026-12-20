"""Read the composed punch list back and refuse the collisions.

    python tools/layout_check.py [panel_openings.json]

This exists because "it looks right" is how the same four collisions survived
three passes of v23. A legend under its own cap and a cap outside its box are
both invisible at panel scale and both obvious to arithmetic, so the arithmetic
is a command rather than a habit — the same reason `verify_assets.py` exists.

**What it reads is what gets drawn.** The composer emits its silkscreen as ink
rectangles alongside the openings, so the text checked here is the text the
mockup paints, at the same cap height. Checking a control's `label` string
instead would check an intention.

Four classes, and each one is a real bug this panel had:

  * **collision** — two ink rectangles intersect. STORE's legend under STORE's
    own cap; MOD 1's rocker under its own list.
  * **crowded** — they clear each other by less than the panel's own 1.5 mm,
    which is the gap measured between two caps on the hardware. Not fatal, and
    worth seeing before it becomes fatal.
  * **overflow** — a part or a legend outside the box it belongs to, or outside
    its panel, or off the window. The eight program slots hung out of a box
    typed 22 mm tall.
  * **orphan** — a control whose centre is on no panel at all.
  * **misaligned** — instances of a repeated pattern that disagree. Six effect
    blocks of identical size held their first knob at three different x, because
    equalising the frames was mistaken for aligning the contents.
  * **hole** — a rectangle of a section that no ink reaches, big enough for the
    panel's own smallest group to sit in it. This is the class that was missing
    while the other five said PASS: a band packed left at its plates' natural
    widths ends with a quarter of itself bare, and nothing above measures that.
    The threshold is not typed — it is the smallest group actually on the panel,
    so "another group would fit here" is the fault, and a strip too thin to hold
    one is margin.

**What this checker does not look at**, declared because it answered PASS twice
while the user was pointing at real faults:

  * colour, contrast and grain — `panel_check.py` and `grain_check.py`;
  * whether a control belongs on this panel at all — that is
    `docs/effects-spec.md`;
  * how a group reads *inside* itself. `hole` measures bare metal between
    groups; a group with its own parts scattered across a stretched plate has
    no hole and is still wrong.

Exit status is 1 if any collision or overflow is found, so it can gate a render.
A `crowded` alone passes; it prints and does not fail.

Clearances are compared with a 0.1 mm tolerance, because the ink boxes come out
of a rasteriser and two numbers that mean "touching" can differ in the fourth
decimal.
"""

import json
import math
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
DEFAULT = ROOT / 'tools' / 'blender' / 'panel_openings.json'

TOUCH = 1.5             # the measured gap between two caps
EPS = 0.1               # rasteriser noise, not a clearance


def rect_of(item):
    """Every item as (x0, y0, x1, y1). Openings carry centres, boxes corners."""
    kind = item.get('kind')
    if kind == 'knob' or kind == 'lamp':
        r = item['d'] * 0.5
        return (item['x'] - r, item['y'] - r, item['x'] + r, item['y'] + r)
    if kind in ('button', 'rocker', 'fader', 'ladder', 'display'):
        w, h = item['w'] * 0.5, item['h'] * 0.5
        return (item['x'] - w, item['y'] - h, item['x'] + w, item['y'] + h)
    # boxes, panels and silkscreen are already corner rects
    return (item['x'], item['y'], item['x'] + item['w'], item['y'] + item['h'])


def gap_between(a, b):
    """Signed clearance in mm: positive is clear, negative is overlap depth."""
    dx = max(a[0] - b[2], b[0] - a[2])
    dy = max(a[1] - b[3], b[1] - a[3])
    if dx >= 0.0 or dy >= 0.0:
        return max(dx, dy)
    return max(dx, dy)          # both negative — the shallower penetration


def contains(outer, inner, slack=0.0):
    return (inner[0] >= outer[0] - slack and inner[1] >= outer[1] - slack
            and inner[2] <= outer[2] + slack and inner[3] <= outer[3] + slack)


def name_of(item):
    if 'id' in item:
        return item['id']
    return f"“{item['text']}”"


def load(path):
    data = json.loads(Path(path).read_text(encoding='utf-8'))
    parts = []
    for item in data['openings']:
        # **An opening can declare an owner too, and until ticket 19 none did.**
        # The silkscreen has always carried one; openings were handed `None`
        # because every declared pair happened to be expressible as a prefix —
        # `piano.select.grand` under `piano.select`. Two lamps on one rocker's
        # face are not: neither id is a prefix of the other, they are 1.8 mm
        # apart on an 11.4 mm cap on purpose, and without the owner they read
        # as fourteen crowdings.
        parts.append((name_of(item), item['kind'], rect_of(item),
                      item.get('owner')))
    for item in data.get('silkscreen', []):
        parts.append((name_of(item), 'silk', rect_of(item), item.get('owner')))
    boxes = [(item['id'], rect_of(item)) for item in data.get('boxes', [])]
    panels = [(item['id'], rect_of(item)) for item in data.get('panels', [])]
    return data, parts, boxes, panels


def owner(rect, groups):
    """The group whose rect contains this one's centre, if any."""
    cx, cy = (rect[0] + rect[2]) * 0.5, (rect[1] + rect[3]) * 0.5
    for id, r in groups:
        if r[0] <= cx <= r[2] and r[1] <= cy <= r[3]:
            return id, r
    return None


# ---------------------------------------------------------------------------
# Bare metal
# ---------------------------------------------------------------------------

CELL = TOUCH            # the search grid is the panel's own grid


def occupancy(panel, rects):
    """Mark every cell of a section that any ink rectangle reaches."""
    x0, y0, x1, y1 = panel
    nx = max(1, int(round((x1 - x0) / CELL)))
    ny = max(1, int(round((y1 - y0) / CELL)))
    grid = [[False] * nx for _ in range(ny)]
    for r in rects:
        cx, cy = (r[0] + r[2]) * 0.5, (r[1] + r[3]) * 0.5
        if not (x0 <= cx <= x1 and y0 <= cy <= y1):
            continue
        a = max(0, int((r[0] - x0) / CELL))
        b = min(nx, int(math.ceil((r[2] - x0) / CELL)))
        c = max(0, int((r[1] - y0) / CELL))
        d = min(ny, int(math.ceil((r[3] - y0) / CELL)))
        for row in grid[c:d]:
            for i in range(a, b):
                row[i] = True
    return grid


def largest_empty(grid):
    """The biggest rectangle of unmarked cells, as (area, x, y, w, h) in cells.

    Histogram of free heights per column, scanned row by row with the usual
    stack — O(rows x cols), which is milliseconds on a 640 x 125 grid and the
    reason this can run inside the gate rather than beside it.
    """
    ny, nx = len(grid), len(grid[0])
    heights = [0] * nx
    best = (0, 0, 0, 0, 0)
    for y in range(ny):
        row = grid[y]
        for i in range(nx):
            heights[i] = 0 if row[i] else heights[i] + 1
        stack = []
        for i in range(nx + 1):
            h = heights[i] if i < nx else 0
            start = i
            while stack and stack[-1][1] >= h:
                s, sh = stack.pop()
                area = sh * (i - s)
                if area > best[0]:
                    best = (area, s, y - sh + 1, i - s, sh)
                start = s
            stack.append((start, h))
    return best


def bare(panel, rects, floor_w, floor_h, limit=4):
    """The section's holes, biggest first, each blanked before the next.

    Greedy rather than exhaustive: the second hole is the biggest one left once
    the first is filled, which is the order they would actually be worked in.
    """
    grid = occupancy(panel, rects)
    found = []
    for _ in range(limit):
        area, cx, cy, cw, ch = largest_empty(grid)
        w, h = cw * CELL, ch * CELL
        if area == 0 or w < floor_w - EPS or h < floor_h - EPS:
            break
        found.append((w * h, panel[0] + cx * CELL, panel[1] + cy * CELL, w, h))
        for row in grid[cy:cy + ch]:
            for i in range(cx, cx + cw):
                row[i] = True
    return found


def check(path):
    data, parts, boxes, panels = load(path)
    window = (0.0, 0.0, data['panel_mm'][0], data['panel_mm'][1])

    collisions, crowded, overflow, orphans = [], [], [], []
    band_names = {name for name, _ in panels}

    # A ladder belongs to its fader, a lamp to the rocker it marks, and every
    # numeral of a printed scale to the knob it rings. A declared pair is placed
    # by one function and is exempt from both tests, not only from TOUCH: this
    # checker compares axis-aligned rectangles and a knob's ring is placed on a
    # *circle*, so the 0 and the 10 at the bottom of a 24.4 mm knob's arc sit
    # outside the body and inside its bounding square. Real on the square, false
    # on the part. They are placed against
    # each other on purpose, so a declared pair is exempt from TOUCH — never
    # from overlapping. The knob's ring clears its own body by 0.17 mm, which is
    # the hardware and not a mistake, and 135 of those would have buried the one
    # crowding that mattered.
    def related(a, b, ao, bo):
        if ao and (ao == b or ao == bo):
            return True
        if bo and bo == a:
            return True
        return a.startswith(b + '.') or b.startswith(a + '.')

    for i in range(len(parts)):
        ai, ak, ar, ao = parts[i]
        for j in range(i + 1, len(parts)):
            bi, bk, br, bo = parts[j]
            kin = related(ai, bi, ao, bo)
            clear = gap_between(ar, br)
            if clear < -EPS and not kin:
                collisions.append((clear, ai, ak, bi, bk))
            elif clear < TOUCH - EPS and not kin:
                crowded.append((clear, ai, ak, bi, bk))

    # A section reproduced from art is a home too: the controls played over it
    # (compose_panel.effects_controls) sit on the art, not on a composed band.
    # It is a home only — its ink is the art's, which no rectangle here sees, so
    # it is left out of the hole search below.
    art = [(item['id'], rect_of(item)) for item in data.get('artpanels', [])]
    for id, kind, rect, _ in parts:
        home = owner(rect, panels) or owner(rect, art)
        if home is None:
            orphans.append((id, kind))
            continue
        box = owner(rect, boxes)
        # A group's title straddles its own top rule on purpose — that is what
        # makes the rule read as interrupted rather than as a line with a word
        # near it. Legal for that title and for no other ink.
        if box is not None and kind == 'silk' and id.strip('“”') == box[0]:
            continue
        # A band's own name is not inside any block — it names the row of them.
        # It shares a left margin with the first plate, which is deliberate, and
        # a containment test that owns it by centre reads that as an overflow.
        if kind == 'silk' and id.strip('“”') in band_names:
            continue
        if box is not None and not contains(box[1], rect, EPS):
            overflow.append((id, kind, f'out of box {box[0]}'))
        elif not contains(home[1], rect, EPS):
            overflow.append((id, kind, f'out of panel {home[0]}'))

    # **Repeated patterns must agree.** Six effect blocks, four stepped plates,
    # two layer strips: wherever the same kind of control carries the same id
    # suffix inside boxes of the same size, it is one pattern instanced several
    # times and every instance must place it identically.
    #
    # This class exists because equal frames were mistaken for equal contents.
    # `uniform` squared up the boxes and the innards stayed centred, so a
    # longer legend pushed its own row wider and the difference went into the
    # margins: six identical blocks held their first knob at three different x,
    # their rocker across 5.4 mm, and their rows drifting 0.4 mm in y because
    # AMP SIM / EQ has a slash in its title and MOD 1 does not. Every one of
    # those is invisible at a glance and obvious to arithmetic.
    families = {}
    seats = {}
    homed = []
    for item in data['openings']:
        rect = rect_of(item)
        box = owner(rect, boxes)
        if box is None:
            continue
        homed.append((item, box))
    for item, box in homed:
        peers = sorted((i for i, b in homed
                        if b[0] == box[0] and i['kind'] == item['kind']),
                       key=lambda i: (round(i['y'], 1), round(i['x'], 1)))
        seat = peers.index(item)
        # Two segments, not one: `delay.tempo.lamp` and `fx1.on.lamp` are both
        # `.lamp` and are not the same role — one marks a tap button, the other
        # an ON cap — and comparing their x reported 138 mm of disagreement
        # between two things that were never meant to line up.
        suffix = '.'.join(item['id'].split('.')[-2:])
        # The index among this box's controls of the same kind, because a
        # suffix alone is not a role: COMP's AMOUNT is its only knob and MOD 1's
        # is its second, and comparing their x said 32.7 mm of disagreement
        # about two controls that are not the same slot at all.
        key = (suffix, item['kind'], seat,
               round(box[1][2] - box[1][0], 1), round(box[1][3] - box[1][1], 1))
        families.setdefault(key, []).append(
            (item['id'], round(item['x'] - box[1][0], 2),
             round(item['y'] - box[1][1], 2)))

    misaligned = []
    for (suffix, kind, seat, bw, bh), members in sorted(families.items()):
        if len(members) < 3:
            continue
        offsets = {(m[1], m[2]) for m in members}
        if len(offsets) > 1:
            spread = max(o[0] for o in offsets) - min(o[0] for o in offsets)
            spread = max(spread, max(o[1] for o in offsets)
                         - min(o[1] for o in offsets))
            misaligned.append((spread, suffix, kind, len(members),
                               sorted(m[0] for m in members)[:4]))

    for id, rect in boxes:
        home = owner(rect, panels)
        if home is None or not contains(home[1], rect, EPS):
            overflow.append((id, 'box', 'out of its panel'))
    for id, rect in panels:
        if not contains(window, rect, EPS):
            overflow.append((id, 'panel', 'off the window'))

    # **Bare metal.** The floor is the smallest group the panel actually has,
    # so the test reads "another group would fit in this gap" rather than a
    # number someone picked. The header strip is skipped: a band's name sits at
    # its left and the rest of that line is title bar, not layout.
    groups = [(r[2] - r[0], r[3] - r[1]) for _, r in boxes]
    floor_w = min(g[0] for g in groups) if groups else 24.0
    floor_h = min(g[1] for g in groups) if groups else 13.0
    ink = [rect for _, _, rect, _ in parts]
    holes = []
    for id, rect in panels:
        # Below the band's own name: its title line is a title bar by design,
        # and counting the empty right of it reported an 873 mm hole on the one
        # band whose layout is finished.
        # The band's own name, not every legend that happens to read the
        # same: `PROGRAM` is also a knob's legend and `PIANO` is three caps'.
        # Topmost match inside this panel, so a cap's label cannot clip the
        # search to nothing — which it did, and the checker then found one hole
        # on a panel that has six.
        head = [r[3] for n, k, r, _ in parts
                if k == 'silk' and n.strip('“”') == id
                and rect[0] <= (r[0] + r[2]) * 0.5 <= rect[2]
                and rect[1] <= (r[1] + r[3]) * 0.5 <= rect[3]]
        top = min(head) if head else rect[1]
        rect = (rect[0], top, rect[2], rect[3])
        for area, x, y, w, h in bare(rect, ink, floor_w, floor_h):
            holes.append((area / ((rect[2] - rect[0]) * (rect[3] - rect[1])),
                          id, x - rect[0], y - rect[1], w, h))

    return (parts, collisions, crowded, overflow, orphans, misaligned, holes,
            (floor_w, floor_h))


def main():
    path = Path(sys.argv[1]) if len(sys.argv) > 1 else DEFAULT
    (parts, collisions, crowded, overflow, orphans, misaligned, holes,
     floor) = check(path)

    print(f'  {len(parts)} ink rectangles from {path.name}')

    for label, rows in (('collision', collisions), ('crowded', crowded)):
        rows.sort(key=lambda r: r[0])
        print(f'  {label:9} x{len(rows)}')
        for clear, ai, ak, bi, bk in rows[:12]:
            print(f'      {clear:+7.2f} mm  {ak:7} {ai:28} vs {bk:7} {bi}')
        if len(rows) > 12:
            print(f'      … {len(rows) - 12} more')

    print(f'  overflow  x{len(overflow)}')
    for id, kind, why in overflow[:12]:
        print(f'      {kind:7} {id:28} {why}')
    if len(overflow) > 12:
        print(f'      … {len(overflow) - 12} more')

    misaligned.sort(reverse=True)
    print(f'  misaligned x{len(misaligned)}')
    for spread, suffix, kind, n, who in misaligned[:8]:
        print(f'      {spread:6.2f} mm  {kind:7} .{suffix:12} x{n}  {", ".join(who)}')

    holes.sort(reverse=True)
    print(f'  hole      x{len(holes)}   '
          f'(a group fits from {floor[0]:.0f} x {floor[1]:.0f} mm)')
    for share, band, x, y, w, h in holes[:8]:
        print(f'      {share * 100:5.1f} % of {band:14} {w:6.1f} x {h:5.1f} mm'
              f'  at ({x:6.1f},{y:6.1f})')

    print(f'  orphan    x{len(orphans)}')
    for id, kind in orphans[:12]:
        print(f'      {kind:7} {id}')

    bad = len(collisions) + len(overflow) + len(orphans) + len(misaligned)
    print('  ' + ('PASS' if bad == 0 else f'FAIL — {bad} to close'))
    return 1 if bad else 0


if __name__ == '__main__':
    raise SystemExit(main())
