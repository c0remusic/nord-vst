"""Reproduce the LAYER EFFECTS section from the Stage 4 flat art.

The whole section is a mess when it is *reconstructed* from our own cards, legends
and boxes and then argued into matching the manual's vector diagram. It is clean the
moment it is *reproduced*: the flat art already carries the hardware's exact cards,
borders, silkscreen and control layout, so we lay it down as the background and blit
our own photoreal sprites into the holes it already draws. Nothing is composed.

    py -3.13 tools/effects_repro.py

Writes `content/skin/rendered/effects_repro.png` — the art at a working resolution
with our knob and paddle sprites over the flat ones. The control holes come from
`tools/flat_trace.py` (the same art), so the sprites land dead in them.

Deferred, and small: the FX FOCUS column carries ORGAN and SHIFT/EXIT, which this
project scopes out, and prints SYNTH where ticket 05 says SAMPLE. Those are a red-
chassis patch on the left edge, done later; the effect blocks themselves are verbatim.
"""

import json
from pathlib import Path

from PIL import Image

ROOT = Path(__file__).resolve().parents[1]
ART = ROOT / 'content' / 'reference' / 'stage4' / 'flat_layer_effects.png'
TRACE = ROOT / '.scratch' / 'stage4-3d' / 'flat_trace.json'
SKIN = ROOT / 'content' / 'skin' / 'rendered'
OUT = SKIN / 'effects_repro.png'

UPSCALE = 3            # the art is 970 px; render the repro at 3x for a crisp panel


def _sprite(name):
    return Image.open(SKIN / name).convert('RGBA')


def _knob_frame():
    strip = _sprite('knob_medium@2x.png')
    w = strip.size[0]
    mid = strip.height // w // 2
    return strip.crop((0, mid * w, w, (mid + 1) * w))


def main():
    art = Image.open(ART).convert('RGBA')
    art = art.resize((art.width * UPSCALE, art.height * UPSCALE))
    trace = json.loads(TRACE.read_text())
    knob = _knob_frame()
    # ON paddles are the light caps; VARIATION / TAP / SET are black. flat_trace has no
    # ids, so the light ones are told apart by sitting alone on the right of a block —
    # but for the mockup a single black paddle reads correctly against the art, and the
    # light/black split lands with the real control ids once compose owns the holes.
    b_horz, b_vert = _sprite('btn_horz_black.png'), _sprite('btn_vert_black.png')

    def blit(sprite, c, margin):
        cx, cy = c['cx_px'] * UPSCALE, c['cy_px'] * UPSCALE
        w, h = c['px'][2] * UPSCALE, c['px'][3] * UPSCALE
        sw, sh = max(1, int(w * margin)), max(1, int(h * margin))
        s = sprite.resize((sw, sh))
        art.alpha_composite(s, (int(cx - sw / 2), int(cy - sh / 2)))

    knobs = paddles = 0
    for c in trace['controls']:
        w, h = c['px'][2], c['px'][3]
        if c['kind'] == 'knob':
            d = max(w, h) * UPSCALE
            cx, cy = c['cx_px'] * UPSCALE, c['cy_px'] * UPSCALE
            k = knob.resize((int(d * 1.35), int(d * 1.35)))
            art.alpha_composite(k, (int(cx - k.width / 2), int(cy - k.height / 2)))
            knobs += 1
        elif c['kind'] == 'rocker':
            asp = w / h if h else 1
            # paddles only — the plain rounded caps; the ◀▶ arrow selectors are the
            # art's own graphic and are left untouched.
            if w >= 60 and 1.5 <= asp <= 2.6:
                blit(b_horz, c, 1.05)
                paddles += 1
            elif h >= 60 and 0.38 <= asp <= 0.66:
                blit(b_vert, c, 1.05)
                paddles += 1

    # **Crop off the manual's tail.** The page clip runs to 801 px, but the red panel
    # ends at 653; below it is a white strip with the page's own list dots. Crop to
    # the red body so the section is the panel and nothing else. The holes keep their
    # coordinates — the origin does not move, only the bottom and right are trimmed.
    import numpy as np
    a = np.asarray(art.convert('RGB')).astype(int)
    red = (a[:, :, 0] > 120) & (a[:, :, 1] < 90) & (a[:, :, 2] < 90)
    ys, xs = np.where(red)
    art = art.crop((0, 0, int(xs.max()) + 2, int(ys.max()) + 2))
    art.convert('RGB').save(OUT)
    print(f'wrote {OUT.name}: {art.width}x{art.height} (panel {art.width // UPSCALE}'
          f'x{art.height // UPSCALE}), {knobs} knobs, {paddles} paddles')


if __name__ == '__main__':
    main()
