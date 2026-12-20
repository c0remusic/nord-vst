"""Fit the drawn button's geometry to a photograph of the part.

Reading edges off a render does not work well enough to settle this. The trench,
the cap's lit lip and its shoulder all throw a gradient, an edge finder picks
whichever is strongest at that row, and the same part measures 18.1 px wide at
one height and 20.1 at another. Levels are worse: a threshold walks towards the
light, because the lit side of a trench is shallower than the shaded side.

So this compares the whole image instead, and lets a search move the geometry.
It drives `ui-check --part`, which is the renderer the plugin itself uses — a
second implementation in Python would be a different thing to fit.

    python tools/fit_button.py <exe> <photo> x,y,w,h <portrait|landscape> [rounds]

What it optimises against is mostly *structure*: the score is three parts
gradient agreement to one part level agreement. Levels are already measured and
belong to the tone tables; what is unsettled here is where the edges fall, and a
plain difference of brightness would let the search trade a correct edge for a
slightly better match on a flat face, which is the wrong bargain.
"""

import subprocess
import sys
import tempfile
from pathlib import Path

import numpy as np
from PIL import Image

# What may move, and how far from its starting value. The bounds are wide enough
# to hold a real correction and tight enough that the search cannot walk into a
# geometry that is not a button any more.
PARAMS = {
    'capX':       (0.06, 0.40),
    'capY':       (0.06, 0.40),
    'wellX':      (0.04, 0.34),
    'wellY':      (0.04, 0.34),
    'housingRad': (0.03, 0.20),
    'outerLine':  (0.02, 0.10),
    'shoulder':   (0.02, 0.12),
}

# The trench has to stay outside the cap or the part turns inside out.
def legal(p):
    return p['wellX'] < p['capX'] - 0.01 and p['wellY'] < p['capY'] - 0.01


def render(exe, kind, size, params, out):
    args = [str(exe), '--part', kind, str(size[0]), str(size[1]), str(out)]
    args += [f'{k}={v:.4f}' for k, v in params.items()]
    done = subprocess.run(args, check=True, capture_output=True, text=True)
    return (np.asarray(Image.open(out).convert('L'), dtype=float),
            dict(kv.split('=') for kv in done.stdout.split()[1:]))


def interior_mask(shape, keep=0.10):
    """Weights that ignore the border of the crop.

    A crop of a part on a panel contains the panel, and on the Stage 4 synth
    panel it contains one of Nord's red group outlines a pixel outside the
    button. Those edges are not the part's and the search will happily distort
    the part to line up with them — left unmasked it squared off the frame's
    corners, because a square frame's corner sits nearer that outline.
    """
    h, w = shape
    my = np.ones(h); mx = np.ones(w)
    my[:int(h * keep)] = 0; my[int(h * (1 - keep)):] = 0
    mx[:int(w * keep)] = 0; mx[int(w * (1 - keep)):] = 0
    return np.outer(my, mx)


def score(target, drawn, mask):
    """Lower is better. Alignment of edges, not similarity of brightness.

    A difference of gradients was the first thing tried and it is the wrong
    question: it rewards *having* an edge as much as having it in the right
    place, and it lets the search trade a correct outline for a better match on
    a flat face. Run against the portrait cap it grew the cap until it burst out
    of its own trench, and scored that better than the truth.

    Correlation asks only whether the two sets of edges land together. It does
    not care how strong they are, which is what leaves the tone tables free to
    stay as measured.
    """
    def grad(a):
        gy, gx = np.gradient(a)
        g = np.hypot(gx, gy) * mask
        g -= g.mean()
        n = np.sqrt((g * g).sum())
        return g / n if n > 0 else g

    alignment = float((grad(target) * grad(drawn)).sum())   # 1.0 is perfect
    level = (np.abs(target - drawn) * mask).mean() / 255.0
    return (1.0 - alignment) + level * 0.15


def main():
    if len(sys.argv) < 5:
        raise SystemExit(__doc__)

    exe, photo_path, box, kind = sys.argv[1:5]
    rounds = int(sys.argv[5]) if len(sys.argv) > 5 else 6

    x, y, w, h = (int(v) for v in box.split(','))
    scale = 8
    size = (w * scale, h * scale)

    target = np.asarray(
        Image.open(photo_path).convert('L')
             .crop((x, y, x + w, y + h))
             .resize(size, Image.LANCZOS), dtype=float)

    with tempfile.TemporaryDirectory() as tmp:
        out = Path(tmp) / 'fit.png'

        # Start from the renderer's own defaults, which it prints — rather than
        # from a copy of the table kept here, which would drift the first time
        # one of them changed in the C++.
        mask = interior_mask(target.shape)
        image, reported = render(exe, kind, size, {}, out)
        best = {k: float(reported[k]) for k in PARAMS}
        best_score = score(target, image, mask)
        print(f'  start {best_score:8.3f}   ' + fmt(best))

        step = 0.030
        for round_no in range(rounds):
            improved = False

            for key, (lo, hi) in PARAMS.items():
                for delta in (+step, -step):
                    trial = dict(best)
                    trial[key] = min(hi, max(lo, trial[key] + delta))

                    if not legal(trial) or trial[key] == best[key]:
                        continue

                    s = score(target, render(exe, kind, size, trial, out)[0], mask)
                    if s < best_score - 1e-4:
                        best, best_score, improved = trial, s, True

            print(f'  round {round_no + 1} step {step:.3f} '
                  f'  {best_score:8.3f}   ' + fmt(best))

            if not improved:
                step /= 2.0
                if step < 0.002:
                    break

    print('\n  ' + ', '.join(f'{k} {v:.3f}' for k, v in best.items()))


def fmt(p):
    return ' '.join(f'{k}={v:.3f}' for k, v in p.items())


if __name__ == '__main__':
    main()

# What this was worth, run against the portrait cap on 2026-08-16.
#
# It did not beat the measurements. Left to itself it traded the trench away —
# down to a third of a pixel against the pixel and a half the photograph shows —
# because merging two edges into one lines up better with a JPEG's soft
# boundary than two correct edges do. And it pulled the cap's length away from a
# value that already matched the part row for row.
#
# What it did find is a bug, which is worth the harness on its own: the trench
# was drawn with a corner radius of half its *height*, correct on a part lying
# down and impossible on one standing up. That single line was why the portrait
# button had read as an egg through four rounds of tuning its insets.
#
# So: use it to hunt for what is wrong, not to decide what is right. And mask
# the border of the crop, or it will fit the panel behind the part.
