"""How a group reads inside itself: legends against what they label, and parts
against each other.

    python tools/align_check.py

**The blind spot `layout_check` declares.** Its `misaligned` compares instances
of a *repeated pattern* across boxes — six effect blocks holding their first
knob at three different x. Inside one block it measures nothing, and its own
docstring says so: *"a group with its own parts scattered across a stretched
plate has no hole and is still wrong"*. That is what a reader sees first and
what nothing here has ever counted.

Three questions, each answered as a distribution rather than a verdict.

**Does a legend line up with the thing it names?** A legend that declares an
owner is either *beside* it — vertically centred on the part, which is how a
lamp's name sits — or *under* it, horizontally centred, which is how a cap's
caption sits. Anything that is neither is floating: it belongs to a control by
the table and to nothing by the eye.

**Do the parts of a block share rows and columns?** Centres are clustered on
each axis at the panel's own grid tolerance. A part in a cluster of one, on
both axes, is a floater — nothing else in its block agrees with it about where
things go.

**Does a block's own title sit over its content?** A title ranged left over a
block whose parts start 20 mm in reads as belonging to the block beside it.

The tolerance is the panel's grid step, not a number picked here: two parts
placed on the same grid line are aligned by construction, and anything that
misses it does so because a packer centred it in a lane rather than aligning
it. Reported at 1.5 mm, which is `GAP`, the measured clearance between two
caps.
"""

import json
import sys
from collections import defaultdict
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
TABLE = ROOT / 'tools' / 'blender' / 'panel_openings.json'

TOL = 1.5               # GAP, the measured gap between two caps
BESIDE = 2.5            # a name beside a part may sit this far off its middle
UNDER = 2.5             # and a caption under one, this far off its centre


def rect_of(item):
    if 'd' in item:
        r = item['d'] * 0.5
        return (item['x'] - r, item['y'] - r, item['x'] + r, item['y'] + r)
    if 'w' in item and item.get('kind') in (
            'knob', 'button', 'lamp', 'display', 'fader', 'ladder', 'rocker'):
        w, h = item['w'] * 0.5, item['h'] * 0.5
        return (item['x'] - w, item['y'] - h, item['x'] + w, item['y'] + h)
    return (item['x'], item['y'], item['x'] + item['w'], item['y'] + item['h'])


def centre(rect):
    return ((rect[0] + rect[2]) * 0.5, (rect[1] + rect[3]) * 0.5)


def cluster(values, tol):
    """Group values that sit within *tol* of each other, and return the size of
    the group each value landed in."""
    order = sorted(range(len(values)), key=lambda i: values[i])
    sizes = [0] * len(values)
    start = 0
    while start < len(order):
        stop = start + 1
        while stop < len(order) and values[order[stop]] - values[order[stop - 1]] <= tol:
            stop += 1
        for i in order[start:stop]:
            sizes[i] = stop - start
        start = stop
    return sizes


def legends_against_owners(data):
    """Every legend that names a part, and how far off it sits.

    **Two classes are exempt and neither is a concession.** A knob's printed
    scale is placed on a *circle*, so 0 and 10 sit far off the body's middle by
    construction — the same exemption `layout_check` grants its declared pairs.
    And a rocker carries six names at three heights: each is meant to be off
    the part's centre, and what would be wrong is the six not agreeing with
    each other, which is the row test below rather than this one.

    Uncalibrated, this check counted both and reported 118 of 184 pairs off.
    """
    parts = {item['id']: item for item in data['openings']}
    ringed = {i['id'] for i in data['openings']
              if i['kind'] == 'knob' and i.get('scale')}
    listed = {i['id'] for i in data['openings'] if i['kind'] == 'rocker'}
    rows = []
    for legend in data.get('silkscreen', []):
        owner = legend.get('owner')
        if not owner or owner not in parts:
            continue
        if owner in ringed or owner in listed:
            continue
        lr = rect_of(dict(legend, kind='silk'))
        pr = rect_of(parts[owner])
        lx, ly = centre(lr)
        px, py = centre(pr)

        beside = abs(ly - py)
        under = abs(lx - px)
        # whichever reading is the better one for this pair
        if beside <= under:
            rows.append(('beside', beside, legend['text'], owner))
        else:
            rows.append(('under', under, legend['text'], owner))
    return rows


def floaters(data):
    """Parts that share no line with anything else in their own block.

    **A column is aligned on an edge, not on a centre.** A 24 mm cap stacked
    under a 3.2 mm lamp and ranged left with it has its centre 10.4 mm away —
    so clustering centres alone called every stepped list a floater even after
    the cap was moved under its list, which is where the hardware puts it. Each
    part offers three lines per axis: its two edges and its middle. Sharing any
    one of them with any other part is alignment.
    """
    boxes = [(b['id'], rect_of(b)) for b in data.get('boxes', [])]
    inside = defaultdict(list)
    for item in data['openings']:
        r = rect_of(item)
        cx, cy = centre(r)
        for bid, br in boxes:
            if br[0] <= cx <= br[2] and br[1] <= cy <= br[3]:
                inside[bid].append((item['id'], r))
                break

    out = []
    for bid, members in sorted(inside.items()):
        if len(members) < 3:
            continue
        # **Like with like.** Six lines per part and a dense block make a
        # coincidence near-certain: a cap's right edge landing within 1.5 mm of
        # some lamp's middle is not alignment, and a test that accepts it
        # reported zero floaters on the layout that had them *and* on the one
        # that fixed them — it could not tell the two apart, which is the only
        # thing a test has to do.
        #
        # A designer aligns a feature to the same feature: lefts with lefts,
        # middles with middles, tops with tops. So each of the six features is
        # clustered separately and a part is aligned when it shares one with at
        # least one other part.
        FEATURES = (('x', 0, lambda r: r[0]), ('x', 1, lambda r: (r[0] + r[2]) * 0.5),
                    ('x', 2, lambda r: r[2]), ('y', 0, lambda r: r[1]),
                    ('y', 1, lambda r: (r[1] + r[3]) * 0.5), ('y', 2, lambda r: r[3]))
        aligned = {mid: False for mid, _ in members}
        for _, _, pick in FEATURES:
            values = [pick(r) for _, r in members]
            for (mid, _), size in zip(members, cluster(values, TOL)):
                if size > 1:
                    aligned[mid] = True
        # **A part can be centred on the *group* and share a line with none of
        # it.** Measured on `stage4_synth.webp`: MASTER-shaped blocks put one
        # knob beside a column of two caps, and the knob's middle lands on the
        # column's combined middle rather than on either cap. This panel's
        # MASTER sits 1.23 mm off that middle and was reported as agreeing with
        # nothing, which is the check reading a figure it does not know as a
        # defect. Clustering cannot see it: a group of two has no third value
        # to cluster with.
        for mid, r in members:
            if aligned[mid]:
                continue
            rest = [o for m, o in members if m != mid]
            for axis in (0, 1):
                lo = min(o[axis] for o in rest)
                hi = max(o[axis + 2] for o in rest)
                mine = (r[axis] + r[axis + 2]) * 0.5
                if abs(mine - (lo + hi) * 0.5) <= TOL:
                    aligned[mid] = True
        for mid, r in members:
            if not aligned[mid]:
                out.append((bid, mid, len(members),
                            miss(mid, r, members, FEATURES)))
    return out


def miss(mid, rect, members, features):
    """How far a floater is from the nearest line it could have shared.

    **This field used to be the constant 0.0**, printed as `nearest line
    0.00 mm` beside every finding: a number that looked measured, read as
    though the part were already on a line, and said nothing about whether the
    fix is a nudge or a re-lay. Same class as `painter_check`'s six-name slice,
    a report stating something it never computed. It is now the smallest
    distance, over the six features, from this part's line to another part's
    *same* line, so 0.4 mm is a nudge and 11 mm is a decision.
    """
    best = float('inf')
    for _, _, pick in features:
        mine = pick(rect)
        for other, orect in members:
            if other == mid:
                continue
            best = min(best, abs(mine - pick(orect)))
    return best if best < float('inf') else 0.0


def titles(data):
    """A block's title against the leftmost thing inside the block.

    **Matched by position, not by text.** Two bands carry a UNISON and a
    KB ZONE each, so pairing a title to a block by its words compared PIANO's
    title with SYNTH's content and reported it 594 mm out. A title belongs to
    the block whose rectangle contains it.
    """
    # **Keyed by the rectangle, not by the id.** A block's id is its title, and
    # two bands carry a UNISON, a KB ZONE, an OCTAVE and a LAYER each — so a
    # dictionary keyed on the id holds one of the two and every consumer that
    # indexes that way silently reads the wrong block. Measured with ids as
    # keys, those four titles reported 450 to 588 mm out: the width of the
    # panel, which is what comparing PIANO's title against SYNTH's content
    # gives.
    boxes = list(enumerate(rect_of(b) for b in data.get('boxes', [])))
    names = [b['id'] for b in data.get('boxes', [])]
    # **The content's left edge is where its *ink* starts, not its bodies.** A
    # knob is 17.3 mm of body inside a cell that also reserves the printed 0..10
    # ring, and the ring's first numeral sits left of the body — so measuring
    # bodies alone reported the six knob-led blocks 5.7 mm out when their title
    # is in fact over their leftmost ink.
    #
    # **The numerals became ticks, and the ticks are not in the table.** The
    # ring is geometry each renderer draws from the knob's `scale` flag, so a
    # ringed knob's leftmost ink is its leftmost tick. MASTER's title sits on
    # it and was reported 2.20 mm out against the body. The ticks come from the
    # composer's own generator rather than being retyped here.
    import compose_panel as cp
    lefts = {}
    def note(index, left):
        lefts[index] = min(lefts.get(index, left), left)
    for item in data['openings']:
        cx, cy = centre(rect_of(item))
        left = rect_of(item)[0]
        if item['kind'] == 'knob' and item.get('scale'):
            left = min(left, *(min(t[0], t[2])
                               for t in cp.dial_ticks(cx, cy, item['d'])))
        for index, br in boxes:
            if br[0] <= cx <= br[2] and br[1] <= cy <= br[3]:
                note(index, left)
                break
    owners = {i['id'] for i in data['openings']}
    for legend in data.get('silkscreen', []):
        if legend.get('owner') not in owners:
            continue
        lx = legend['x'] + legend['w'] * 0.5
        ly = legend['y'] + legend['h'] * 0.5
        for index, br in boxes:
            if br[0] <= lx <= br[2] and br[1] <= ly <= br[3]:
                note(index, legend['x'])
                break
    rows = []
    for legend in data.get('silkscreen', []):
        # **A title has no owner, and a caption does.** Matching on the text
        # alone made STORE's own cap the title of the STORE block — the cap is
        # named for the block it sits in, so two legends read `STORE` inside
        # that rectangle and the caption's 3.12 mm inset was reported as a
        # ragged title for a session. This is the same fix as the position
        # match above, one level deeper: text is not an identity.
        if legend.get('owner'):
            continue
        for index, br in boxes:
            if legend['text'] != names[index]:
                continue
            if not (br[0] - TOL <= legend['x'] <= br[2]
                    and br[1] - TOL <= legend['y'] <= br[3]):
                continue
            if index in lefts:
                rows.append((abs(legend['x'] - lefts[index]), names[index]))
            break
    return rows


def main():
    if not TABLE.exists():
        raise SystemExit(f'no table at {TABLE}')
    data = json.loads(TABLE.read_text(encoding='utf-8'))

    pairs = legends_against_owners(data)
    off = [p for p in pairs if (p[1] > BESIDE if p[0] == 'beside' else p[1] > UNDER)]
    print(f'  legend to its part   {len(pairs)} pairs, '
          f'{len(off)} off by more than {BESIDE:.1f} mm')
    for how, gap, text, owner in sorted(off, reverse=True, key=lambda p: p[1])[:12]:
        print(f'       {gap:6.2f} mm  {how:6s} {text:16s} {owner}')

    drift = floaters(data)
    print(f'  floating parts       {len(drift)}   '
          f'(agree with nothing in their block on either axis)')
    for bid, mid, n, gap in drift[:14]:
        print(f'       {bid:18s} {mid:30s} of {n}, nearest line {gap:5.2f} mm '
              f'away')

    heads = titles(data)
    ragged = [t for t in heads if t[0] > TOL]
    print(f'  title over content   {len(heads)} blocks, {len(ragged)} ranged '
          f'off their own content by more than {TOL:.1f} mm')
    for gap, bid in sorted(ragged, reverse=True)[:12]:
        print(f'       {gap:6.2f} mm  {bid}')

    print()
    bad = len(off) + len(drift) + len(ragged)
    print(f'  {bad} findings')
    print('  what this does not look at: whether a control belongs on the panel,'
          ' colour, and\n  the space *between* blocks — that is layout_check\'s'
          ' hole.')
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main())
