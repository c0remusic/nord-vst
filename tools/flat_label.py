"""Label the flat-art detections with parameter ids.

`flat_trace.py` finds every control on the Stage 4 flat vector art as an
anonymous blob (knob/rocker/led). This attaches a parameter id to each blob so
the traced positions can be injected into `compose_panel.py`.

Method — the one the 14 knobs were verified with (14/14 on an overlay), here
saved and generalised to every kind. For each control class, take the openings
of that class from the current layout (`panel_openings.json`, mm) and the flat
blobs of that class (`flat_trace.json`, art px), normalise **each set to its own
bounding box**, and match by `linear_sum_assignment`. Bbox-normalisation is what
makes it work: the current packed arrangement is not a scaled copy of the
hardware (a rigid fit on the knobs leaves a 60 px residual), but the *topology*
matches, so a per-set normalise cancels the absolute offset and the assignment
lands on relative position.

A count mismatch is measured, not hidden. Knobs are 14 == 14. Rockers are 21 in
the mm truth (5 rocker + 16 button) against 22 art blobs. Lamps are 48 against 32
(the manual diagram is simpler than the panel, and ~7 art lamps are the FX-FOCUS
chassis column the LE rect excludes — ticket 05). The Hungarian matches the
smaller set; every leftover is reported on both sides.

    py -3.13 tools/flat_label.py

Writes into `.scratch/stage4-3d/`:
  * flat_labels.json          — {id: {nx, ny, kind, cost}} in flat-art frame,
                                for every LE opening that matched a blob.
  * flat_labels_overlay.png   — every matched id drawn on the art at its blob,
                                to confirm before any position is trusted.
"""

import json
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFont
from scipy.optimize import linear_sum_assignment

ROOT = Path(__file__).resolve().parent.parent
SCRATCH = ROOT / '.scratch' / 'stage4-3d'
OPENINGS = ROOT / 'tools' / 'blender' / 'panel_openings.json'
TRACE = SCRATCH / 'flat_trace.json'
ART = ROOT / 'content' / 'reference' / 'stage4' / 'flat_layer_effects.png'

# openings kind -> the flat_trace kind that renders it
KIND_GROUPS = (('knob', ['knob'], 'knob'),
               ('rocker', ['rocker', 'button'], 'rocker'),
               ('led', ['lamp'], 'led'))

# **Lamps ride their parent; only anchors are injected.** Measured 2026-08-21
# against the manual flat art and `stage4_layer_effects.webp` (they agree): every
# lamp on this section is a dependent mark, not a free point. The type-selector
# triangles ride their rocker (`c_rocker`, `shape=tri-*`); the column lamps
# (MST CLK, FILTER, PING PONG, ACTIVE / FAST, BRIGHT / DARK) ride their block; and
# each ON / VARIATION rides its paddle. So a lamp's position follows its anchor's
# calque placement plus the block's measured internal geometry — it is never traced
# on its own. Matching 53 lamps as free points against the 32 dots the diagram
# draws was the wrong frame: the 21 it left "unmatched" were the dependents that
# have no independent position to trace. The matcher still counts lamps for the
# report (a count mismatch stays visible), but only these kinds are written as the
# injection input.
INJECT_KINDS = {'knob', 'rocker', 'button'}

# **The FX FOCUS column rides the chassis, not a blob.** Same measured principle,
# one level out: `flat_trace` only reads holes cut in the grey block cards, and the
# focus column (FX FOCUS, PIANO / SAMPLE group caps, LAYER FX OFF) sits on the red
# chassis to their left, which is not a card. So those controls have no blob of
# their own — under the global assignment they grab whichever spare block hole is
# nearest (`fx.sample.group` landed at nx=0.47, dead centre, cost 0.41), which is
# noise. Their placement comes from `chassis()` + the composed focus column, so
# they are excluded from the injection input like the lamps they sit among.
CHASSIS_PREFIX = 'fx'


def opening_center(o):
    """mm center. **Every control stores its centre** — `compose_panel.py` says so
    at the top ("Positions are centres for every control"), and the painter draws a
    button from `x - w/2` to `x + w/2`. The earlier `x + w/2` here treated a paddle's
    centre as a top-left and shifted every button and rocker by its own half-size
    before the match — a per-control offset that does not cancel in the bbox-norm, so
    it was the source of the `mod1.on` and delay-rocker "mismatches". Knobs were
    untouched (no w/h), which is why they alone read dead-centre."""
    return o['x'], o['y']


def bbox_norm(pts):
    """Normalise an (n,2) array to its own bounding box -> [0,1]^2."""
    lo = pts.min(axis=0)
    span = np.maximum(pts.max(axis=0) - lo, 1e-6)
    return (pts - lo) / span


def main():
    openings = json.loads(OPENINGS.read_text())
    trace = json.loads(TRACE.read_text())

    LE = next(p for p in openings['panels'] if p['id'] == 'LAYER EFFECTS')
    x0, y0 = LE['x'], LE['y']
    x1, y1 = LE['x'] + LE['w'], LE['y'] + LE['h']

    def in_le(o):
        cx, cy = opening_center(o)
        return x0 <= cx <= x1 and y0 <= cy <= y1

    W, H = trace['art_px']
    blobs = trace['controls']
    labels = {}
    report = {}

    for flat_kind, op_kinds, blob_kind in KIND_GROUPS:
        ops = [o for o in openings['openings']
               if o['kind'] in op_kinds and in_le(o)]
        cand = [c for c in blobs if c['kind'] == blob_kind]
        n, m = len(ops), len(cand)
        report[flat_kind] = {'openings': n, 'blobs_on_art': m,
                             'matched': 0, 'openings_unmatched': n,
                             'blobs_unmatched': m}
        if not (n and m):
            continue
        op_pts = np.array([opening_center(o) for o in ops])
        bl_pts = np.array([[c['cx_px'], c['cy_px']] for c in cand])
        op_n = bbox_norm(op_pts)
        bl_n = bbox_norm(bl_pts)
        cost = np.hypot(op_n[:, None, 0] - bl_n[None, :, 0],
                        op_n[:, None, 1] - bl_n[None, :, 1])
        ri, ci = linear_sum_assignment(cost)
        for i, j in zip(ri, ci):
            o, c = ops[i], cand[j]
            if o['kind'] not in INJECT_KINDS:
                continue          # a lamp rides its parent; it is not injected
            if o['id'].split('.', 1)[0] == CHASSIS_PREFIX:
                continue          # the focus column rides the chassis, not a blob
            labels[o['id']] = {'nx': c['nx'], 'ny': c['ny'], 'kind': o['kind'],
                               'cost': round(float(cost[i, j]), 3)}
        report[flat_kind].update(
            matched=len(ri),
            openings_unmatched=n - len(ri),
            blobs_unmatched=m - len(ci))

    costs = [v['cost'] for v in labels.values()]
    out = {'art': trace['art'], 'art_px': [W, H],
           'matched_total': len(labels),
           'cost_mean': round(float(np.mean(costs)), 3) if costs else None,
           'cost_max': round(float(np.max(costs)), 3) if costs else None,
           'match': report, 'labels': labels}
    (SCRATCH / 'flat_labels.json').write_text(json.dumps(out, indent=1))

    art = Image.open(ART).convert('RGB')
    d = ImageDraw.Draw(art)
    try:
        font = ImageFont.truetype('arial.ttf', 10)
    except OSError:
        font = ImageFont.load_default()
    colour = {'knob': (0, 220, 0), 'rocker': (60, 120, 255),
              'button': (60, 120, 255), 'lamp': (255, 140, 0)}
    for pid, lab in labels.items():
        cx, cy = lab['nx'] * W, lab['ny'] * H
        c = colour[lab['kind']]
        d.ellipse([cx - 3, cy - 3, cx + 3, cy + 3], outline=c, width=2)
        short = pid.split('.', 1)[-1]
        d.text((cx + 4, cy - 5), short, fill=c, font=font)
    art.save(SCRATCH / 'flat_labels_overlay.png')

    print(json.dumps({k: out[k] for k in
                      ('matched_total', 'cost_mean', 'cost_max', 'match')}, indent=1))
    print('wrote flat_labels.json and flat_labels_overlay.png')


if __name__ == '__main__':
    main()
