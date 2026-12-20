"""What the photographs do to a level before it can be read off them.

    python tools/tone_check.py

Every colour on this panel that is not the plate was set by reading a surface
off a Nord photograph and fitting a rendered material until the render matched.
One surface at a time, each against its own crop. This asks the question that
procedure never asks: **is the photograph a linear record of the panel?**

It is not, and the answer was not subtle. Five surfaces in a single frame, one
exposure, one operator — the median of the part's core, its middle 55 %, so no
edge, no contact shadow and no highlight is in the reading. When this file was
written it read:

    surface      render          photograph      photo / render
    body red     154  26  32     213  28  38     1.38
    red cap      159  61  56     216  51  33     1.36
    pale cap     117 117 119     151 155 158     1.33
    plate         73  78  85      40  66  80     0.94
    black cap     59  59  59      17  19  17     0.32

The three bright surfaces agreeing to within four per cent is what said the
operator was sound. Then the plate at 0.94 and the black cap at 0.32.

**That was read as a contrast curve and it was an exposure error plus a
specular, which is why it looked like one.** Bright surfaces uniformly 1.36 under
and the black 3x over is exactly the signature a shadow-crushing curve leaves,
and it is also what two independent faults leave when one scales everything and
the other only touches a near-black albedo. The rig's three lamps were 2.1x dark
and `spec` was 0.50 — four times the diffuse return of a 2.4 % black. With the
lamps scaled and the specular at 0.02, **every row reads 0.99 to 1.01** and only
one albedo moved: the black, from 0.024, which was the single tint on the panel
set by an argument rather than a reading.

The lesson survives the diagnosis being wrong. A five-point table across one
frame is what made both faults visible at once; fitting materials one surface at
a time is what let them coexist for as long as they did, each surface's error
absorbed into its own albedo.

**The other half of the diagnosis stands, and is what made the old fit wrong.**
The panel's colour targets came from mixed frames read with mixed operators.
`button.py` recorded the red cap at 164 / 65 / 53, measured over three crops so a
stray highlight could not set it; the only Stage 4 frame carrying a red cap gives
216 / 51 / 33 at the plateau's core, 218 / 51 / 34 at three quarters,
216 / 52 / 36 over the whole part and 212 / 47 / 32 over the whole box including
chassis. **No crop of that frame produces the recorded number.** Fitting to it
was fitting to a value the reference does not contain, which is how a tint can be
calibrated and wrong at once. One frame, one operator, every surface — that is
the whole method here.

**Chroma came with the levels**, which is worth recording because this file
listed it as the axis it does not look at. The plate rendered 73 78 85 against a
photographed 40 66 80, far less saturated; re-solved through the render at the
corrected exposure it gives 42 67 81. `panel_check` owns that question and now
agrees with this one.

The boxes are recorded rather than found, the same rule as `rocker_check.py` and
`fader_check.py`: a detector that mistakes a legend for a part fails silently in
the way the thing being checked already did.
"""

import sys
from pathlib import Path

import numpy as np
from PIL import Image
from scipy import ndimage

ROOT = Path(__file__).resolve().parents[1]
STAGE4 = ROOT / 'content' / 'reference' / 'stage4'
SKIN = ROOT / 'content' / 'skin' / 'rendered'

CORE = 0.55                     # the fraction of a part's box its core is

# **Several frames, not one.** This file was written against a single frame and
# said so as though it were a virtue: one exposure, one operator, no frame-to-
# frame drift to explain away. That is the repository's oldest rule broken with
# a reason attached — *deduce nothing from one file* — and it cost a black cap
# albedo solved to three decimals on one photograph's shadows. The exposure
# argument was real and the answer to it is not one frame: it is every frame
# read the same way, with the spread printed beside the median, so a reading
# that only one photograph supports is visible as one.
#
# Each box holds one part and some panel, in that frame's own pixels. `light`
# picks the bright component inside the box and `dark` the dark one. The plate
# is not boxed at all — it is the modal colour of the frame once the red chassis
# is excluded, which needs no box and works on every frame.
SURFACES = [
    ('body red',  'stage4_program.webp',       'patch', (225, 420, 295, 470), None),
    ('red cap',   'stage4_program.webp',       'light', (55, 315, 215, 400),  'btn_horz_red.png'),
    ('pale cap',  'stage4_program.webp',       'light', (60, 910, 205, 990),  'btn_horz_light.png'),
    # The black cap on four frames. `stage4_piano`'s and `stage4_synth`'s are
    # fader caps, which `fader.py` records as the same moulding and the same
    # paint as a switch cap; `stage4_layer_effects`' is a rocker body, which
    # `rocker_check.py` boxes at the same place.
    ('black cap', 'stage4_program.webp',       'dark',  (18, 715, 148, 805),  'btn_horz_black.png'),
    ('black cap', 'stage4_piano.webp',         'dark',  (12, 360, 122, 425),  'btn_horz_black.png'),
    ('black cap', 'stage4_synth.webp',         'dark',  (793, 308, 892, 360), 'btn_horz_black.png'),
    ('black cap', 'stage4_layer_effects.webp', 'dark',  (498, 104, 562, 206), 'btn_horz_black.png'),
]

# Frames whose plate is read modally. `stage4_program`'s is excluded: its display
# is the largest dark surface in the frame and takes the mode.
PLATE_FRAMES = ['stage4_piano.webp', 'stage4_synth.webp',
                'stage4_layer_effects.webp']


def core_of(image, box, pick):
    """The median of the largest component's core inside *box*."""
    x0, y0, x1, y1 = box
    sub = image[y0:y1, x0:x1]
    if pick == 'patch':
        return np.median(sub.reshape(-1, 3), axis=0)
    lum = sub.max(axis=2)
    mask = (lum <= np.percentile(lum, 35) if pick == 'dark'
            else lum >= np.percentile(lum, 65))
    labels, n = ndimage.label(mask)
    if n == 0:
        return None
    sizes = ndimage.sum(np.ones_like(labels), labels, range(1, n + 1))
    ys, xs = np.nonzero(labels == int(np.argmax(sizes)) + 1)
    return shrink(sub, ys.min(), ys.max(), xs.min(), xs.max())


def shrink(sub, y0, y1, x0, x1):
    inset = (1.0 - CORE) * 0.5
    dy, dx = (y1 - y0) * inset, (x1 - x0) * inset
    core = sub[int(y0 + dy):int(y1 - dy) + 1, int(x0 + dx):int(x1 - dx) + 1]
    return np.median(core.reshape(-1, 3), axis=0)


def sprite(name):
    """A rendered part's own core, found from its alpha rather than from a box."""
    path = SKIN / name
    if not path.exists():
        return None
    a = np.asarray(Image.open(path).convert('RGBA')).astype(int)
    ys, xs = np.nonzero(a[:, :, 3] > 200)
    if len(xs) == 0:
        return None
    return shrink(a[:, :, :3], ys.min(), ys.max(), xs.min(), xs.max())


def sheet_colours():
    """The rendered sheet's plate and body, as its two commonest colours.

    The plate is the modal colour outright. The body is the commonest one whose
    red channel dominates — a search rather than a patch, because the sheet's
    size changes with the panel and a recorded box would not survive it.
    """
    path = SKIN / 'panel.png'
    if not path.exists():
        return None, None
    flat = np.asarray(Image.open(path).convert('RGB')).reshape(-1, 3)
    colours, counts = np.unique(flat, axis=0, return_counts=True)
    order = np.argsort(-counts)[:200]
    plate = colours[order[0]].astype(float)
    body = None
    for i in order:
        c = colours[i].astype(float)
        if c[0] > 1.6 * max(c[1], c[2]):
            body = c
            break
    return plate, body


def plate_of(frame):
    """A frame's plate, as its modal colour once the red chassis is excluded.

    No box, so it works on any frame and cannot be aimed. Quantised to 4 levels
    a channel first: a photograph's plate is a cloud rather than a colour, and
    the exact mode of an unquantised cloud is noise.
    """
    a = np.asarray(Image.open(frame).convert('RGB')).astype(int).reshape(-1, 3)
    keep = a[a[:, 0] <= 1.4 * np.maximum(a[:, 1], a[:, 2])]
    if not len(keep):
        return None
    q = (keep // 4) * 4
    colours, counts = np.unique(q, axis=0, return_counts=True)
    return colours[int(np.argmax(counts))].astype(float)


def spread(values):
    v = np.asarray(values, float)
    return np.median(v), v.min(), v.max()


def main():
    frames = {}
    for name, frame, pick, box, asset in SURFACES:
        path = STAGE4 / frame
        if path.exists() and frame not in frames:
            frames[frame] = np.asarray(Image.open(path).convert('RGB')).astype(int)
    for frame in PLATE_FRAMES:
        path = STAGE4 / frame
        if path.exists() and frame not in frames:
            frames[frame] = np.asarray(Image.open(path).convert('RGB')).astype(int)
    if not frames:
        raise SystemExit(f'no reference frames under {STAGE4}')

    plate_r, body_r = sheet_colours()
    print(f'  {len(frames)} frames, cores at {CORE:.0%} of each part')
    print(f'  {"surface":11s} {"render":>16s} {"photographs":>16s} '
          f'{"spread":>16s} {"photo / render":>15s}')

    readings = {}
    for name, frame, pick, box, asset in SURFACES:
        if frame not in frames:
            continue
        seen = core_of(frames[frame], box, pick)
        if seen is not None:
            readings.setdefault(name, []).append((frame, seen))
    plates = [(f, plate_of(STAGE4 / f)) for f in PLATE_FRAMES
              if (STAGE4 / f).exists()]
    plates = [(f, v) for f, v in plates if v is not None]
    if plates:
        readings['plate'] = plates

    ratios = {}
    for name in ('body red', 'red cap', 'pale cap', 'plate', 'black cap'):
        seen = readings.get(name)
        if not seen:
            continue
        asset = next((a for n, _, _, _, a in SURFACES if n == name), None)
        made = (sprite(asset) if asset
                else (plate_r if name == 'plate' else body_r))
        if made is None:
            print(f'  {name:11s} {"—":>16s}   not rendered yet')
            continue
        levels = [v.max() for _, v in seen]
        med, lo, hi = spread(levels)
        ratio = med / max(made.max(), 1.0)
        # **Inside the band, or outside it.** A surface the photographs agree on
        # has a median worth a ratio; one they do not — the black cap runs 16 to
        # 39 across four frames — has a *range*, and the only honest question
        # about a rendered value is whether it sits in it. Reporting the ratio
        # to the median there flags a deliberate choice as an error.
        inside = lo <= made.max() <= hi if len(seen) > 1 else None
        ratios[name] = (ratio, len(seen), (hi - lo) / max(med, 1.0), inside)
        shown = fmt(np.median([v for _, v in seen], axis=0))
        band = f'{lo:.0f} .. {hi:.0f} x{len(seen)}' if len(seen) > 1 else 'one frame'
        verdict = f'{ratio:.2f}' if inside is None else (
            'in the band' if inside else f'{ratio:.2f}, outside')
        print(f'  {name:11s} {fmt(made):>16s} {shown:>16s} {band:>16s} '
              f'{verdict:>15s}')

    if not ratios:
        return 0
    print()
    wide = [(n, r[2]) for n, r in ratios.items() if r[1] > 1 and r[2] > 0.25]
    for n, sp in wide:
        print(f'  {n} spans {sp:.0%} of its own median across frames, so the '
              f'photographs do not')
        print(f'  determine its level — only whether a render sits inside what '
              f'they show')
    off = [n for n, r in ratios.items()
           if (r[3] is False) or (r[3] is None and abs(r[0] - 1.0) > 0.10)]
    if off:
        for n in off:
            r = ratios[n]
            print(f'  {n} renders at {r[0]:.2f} of them, outside what any frame '
                  f'shows')
    else:
        print('  every surface either within 10 % of its frame or inside the '
              'band its frames span')
    print("  what this does not look at: gloss — p95 over median within a "
          "cap's core. The")
    print('  hardware reads 1.10 red, 1.25 pale, 1.47 black; nothing here '
          'measures ours.')
    return 0


def fmt(c):
    return ' '.join(f'{v:3.0f}' for v in c)


if __name__ == '__main__':
    sys.exit(main())
