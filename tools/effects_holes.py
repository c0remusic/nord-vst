"""Measure where the LAYER EFFECTS art draws the controls this panel plays.

    py -3.13 tools/effects_holes.py

The section is the Stage 4's flat art (`content/reference/stage4/flat_layer_effects.png`),
blitted as one image (`effects_repro.png`, same origin). A control the plugin plays
needs an opening over the art's own drawing of it, and its position is measured
here, not read off by eye: each control is the blob of its colour inside a search
window, and the centre and size written are the blob's. Writes
`tools/effects_holes.json`, which `compose_panel.py` reads; the windows below are
the only typed numbers, and a window that finds no blob, or more than it should,
stops the script.

Art pixels; `compose_panel.py` converts with the art's own scale (its 60 px knob is
the measured KNOB).
"""

import json
from pathlib import Path

import numpy as np
from PIL import Image
from scipy import ndimage

ROOT = Path(__file__).resolve().parents[1]
ART = ROOT / 'content' / 'reference' / 'stage4' / 'flat_layer_effects.png'
OUT = Path(__file__).resolve().parent / 'effects_holes.json'


def _masks(a):
    r, g, b = a[..., 0], a[..., 1], a[..., 2]
    return {
        'red': (r > 200) & (g < 120) & (b < 90),        # a lit lamp or a type arrow
        'yellow': (r > 200) & (g > 170) & (b < 90),     # a FOCUS lamp
        'dark': (r < 40) & (g < 40) & (b < 40),         # a cap: black, not the slate
        # a knob: its lit side is lighter than the slate, its rim and shade darker, so
        # it is what differs from the slate (82) by more than the antialiasing does
        'knob': np.abs(a.mean(axis=2) - 82) > 12,
        'light': (r > 200) & (g > 200) & (b > 200),     # printed legend
        'ink': a.mean(axis=2) < 110,                    # dark print on TAP/SET's light box
    }


def blob(mask, window, min_px=12, largest=False):
    """Everything of `mask` inside `window` (x0, y0, x1, y1), as one box: centre and
    size. A cap's highlight cuts its body in two, so every piece of at least
    `min_px` counts and the box spans them all. A knob is one piece, and its dial's
    numerals sit close enough to fall in any window round it: `largest` keeps the
    body alone."""
    x0, y0, x1, y1 = window
    lab, n = ndimage.label(mask[y0:y1, x0:x1])
    xs, ys = [], []
    pieces = [np.where(lab == i) for i in range(1, n + 1)]
    if largest and pieces:
        pieces = [max(pieces, key=lambda p: len(p[0]))]
    for py, px in pieces:
        if len(px) >= min_px:
            xs.append(px)
            ys.append(py)
    if not xs:
        raise SystemExit(f'no blob in {window}')
    xs, ys = np.concatenate(xs), np.concatenate(ys)
    return {'cx': round(float(xs.min() + xs.max()) / 2 + x0, 1),
            'cy': round(float(ys.min() + ys.max()) / 2 + y0, 1),
            'w': int(xs.max() - xs.min() + 1), 'h': int(ys.max() - ys.min() + 1)}


# id -> (colour, search window in art px). MOD 2's type arrows run PHAS, FLANG, CHOR
# on the left column bottom to top and VIBE, ENS, SPIN on the right, as printed;
# MOD 1's run RM, TREM, A-PAN on the left top to bottom and A-WAH, WAH, PUMP on the
# right.
WINDOWS = {
    'mod1.rate': ('knob', (134, 104, 206, 174)),
    'mod1.amount': ('knob', (264, 104, 336, 174)),
    'mod1.type.rm': ('red', (403, 87, 417, 105)),
    'mod1.type.trem': ('red', (403, 111, 417, 129)),
    'mod1.type.apan': ('red', (403, 135, 417, 153)),
    'mod1.type.awah': ('red', (418, 87, 432, 105)),
    'mod1.type.wah': ('red', (418, 111, 432, 129)),
    'mod1.type.pump': ('red', (418, 135, 432, 153)),
    'mod1.type.select': ('dark', (380, 160, 476, 206)),
    'mod1.variation.lamp': ('red', (355, 178, 378, 200)),
    'mod1.on': ('dark', (495, 126, 545, 212)),
    'mod1.on.lamp': ('red', (520, 108, 542, 130)),
    # as MOD 2's: the printed word, short of the PED box beside it
    'mod1.variation': ('light', (376, 202, 440, 221)),
    'mod2.rate': ('knob', (134, 259, 206, 329)),
    'mod2.amount': ('knob', (264, 259, 336, 329)),
    'mod2.type.phas': ('red', (405, 287, 418, 304)),
    'mod2.type.flang': ('red', (405, 263, 418, 280)),
    'mod2.type.chor': ('red', (405, 238, 418, 256)),
    'mod2.type.vibe': ('red', (418, 238, 431, 256)),
    'mod2.type.ens': ('red', (418, 263, 431, 280)),
    'mod2.type.spin': ('red', (418, 287, 431, 304)),
    'mod2.type.select': ('dark', (380, 308, 476, 358)),
    'mod2.variation.lamp': ('red', (355, 328, 378, 350)),
    'mod2.on': ('dark', (495, 284, 545, 366)),
    'mod2.on.lamp': ('red', (520, 260, 542, 282)),
    'fx.focus.piano': ('yellow', (28, 254, 50, 274)),
    'fx.focus.synth': ('yellow', (14, 392, 36, 414)),
    'fx.focus.piano.pick': ('dark', (20, 290, 112, 340)),
    'fx.focus.synth.pick': ('dark', (20, 428, 112, 478)),
    # VARIATION has no cap on the art (the hardware's SHIFT reaches it): the
    # plugin's cap is the printed word beside its lamp
    'mod2.variation': ('light', (380, 352, 456, 370)),
    # AMP SIM/EQ: SMALL, JC, TWIN on the left top to bottom, LP and HP FILTER on the
    # right below TO ROTARY, which this panel does not play (no Rotary). GAIN is the
    # EQ's MID. BASS, GAIN and TREBLE are bipolar: their pointer at 0 crosses the
    # rim by 1 to 2 px, which `largest` keeps, so their centre reads up to 1 px low.
    'amp.drive': ('knob', (135, 405, 205, 478)),
    'amp.freq': ('knob', (265, 405, 337, 476)),
    'amp.bass': ('knob', (135, 537, 205, 608)),
    'amp.mid': ('knob', (265, 537, 337, 608)),
    'amp.treble': ('knob', (397, 537, 467, 608)),
    'amp.type.small': ('red', (423, 389, 437, 407)),
    'amp.type.jc': ('red', (423, 413, 437, 431)),
    'amp.type.twin': ('red', (423, 437, 437, 455)),
    # the art prints TO ROTARY's arrow lit; the plugin draws it dark, a lamp of
    # nothing (`compose_panel.effects_controls`)
    'amp.rotary.lamp': ('red', (437, 389, 451, 407)),
    'amp.type.lp': ('red', (437, 413, 451, 431)),
    'amp.type.hp': ('red', (437, 437, 451, 455)),
    'amp.type.select': ('dark', (400, 460, 480, 508)),
    'amp.variation.lamp': ('red', (376, 481, 396, 501)),
    'amp.variation': ('light', (400, 504, 468, 522)),
    'amp.on': ('dark', (495, 527, 545, 610)),
    'amp.on.lamp': ('red', (522, 506, 542, 526)),
    # DELAY: three lamps for five effects and two for three filters, Nord's encoding
    # (FLAM lights CHOR and VIBE, SPACE VIBE and ENS, BP both filters). PING PONG and
    # ANALOG are SHIFT functions with no cap: the plugin's cap is the printed word,
    # as VARIATION's. TAP/SET, MST CLK and GLOBAL are printed lit and played by
    # nothing here: their lamps are drawn dark.
    'delay.tempo': ('knob', (585, 113, 657, 187)),
    'delay.feedback': ('knob', (828, 85, 898, 157)),
    'delay.mix': ('knob', (705, 285, 777, 357)),
    'delay.effects.chor': ('red', (729, 106, 751, 128)),
    'delay.effects.vibe': ('red', (729, 129, 751, 151)),
    'delay.effects.ens': ('red', (729, 153, 751, 175)),
    'delay.effects.select': ('dark', (700, 178, 782, 222)),
    'delay.variation.lamp': ('red', (694, 227, 714, 247)),
    'delay.variation': ('light', (713, 229, 778, 247)),
    'delay.filter.hp': ('red', (845, 196, 865, 216)),
    'delay.filter.lp': ('red', (845, 220, 865, 240)),
    'delay.filter.select': ('dark', (812, 243, 898, 290)),
    'delay.pingpong.lamp': ('red', (898, 264, 918, 284)),
    'delay.pingpong': ('light', (814, 286, 884, 304)),
    'delay.analog.lamp': ('red', (581, 336, 601, 356)),
    'delay.analog': ('ink', (600, 338, 652, 354)),
    'delay.on': ('dark', (828, 316, 912, 354)),
    'delay.on.lamp': ('red', (806, 332, 826, 352)),
    'delay.tap.lamp': ('red', (581, 262, 601, 282)),
    'delay.mstclk.lamp': ('red', (581, 211, 601, 231)),
    'delay.global.lamp': ('yellow', (830, 366, 850, 386)),
    # COMP: FAST is a SHIFT function, pressed on its printed word. ACTIVE (a meter)
    # and GLOBAL are printed lit and played by nothing here.
    'comp.amount': ('knob', (585, 437, 655, 507)),
    'comp.fast.lamp': ('red', (579, 522, 599, 542)),
    'comp.fast': ('light', (600, 525, 632, 541)),
    'comp.on.lamp': ('red', (561, 580, 581, 600)),
    'comp.on': ('dark', (580, 563, 665, 612)),
    'comp.active.lamp': ('red', (567, 408, 587, 428)),
    'comp.global.lamp': ('yellow', (582, 614, 602, 634)),
    # REVERB: SPRING, BOOTH, ROOM on the left bottom to top, STAGE, HALL, CATH on the
    # right; BRIGHT and DARK a round-lamp list; VAR | CHORALE pressed on its word.
    'reverb.mix': ('knob', (712, 550, 784, 622)),
    'reverb.color.bright': ('red', (698, 408, 718, 428)),
    'reverb.color.dark': ('red', (698, 432, 718, 452)),
    'reverb.color.select': ('dark', (698, 454, 782, 503)),
    'reverb.type.spring': ('red', (837, 455, 851, 473)),
    'reverb.type.booth': ('red', (837, 432, 851, 450)),
    'reverb.type.room': ('red', (837, 408, 851, 426)),
    'reverb.type.stage': ('red', (852, 408, 866, 426)),
    'reverb.type.hall': ('red', (852, 432, 866, 450)),
    'reverb.type.cath': ('red', (852, 455, 866, 473)),
    'reverb.type.select': ('dark', (810, 478, 895, 527)),
    'reverb.variation.lamp': ('red', (894, 500, 914, 520)),
    'reverb.variation': ('light', (800, 524, 893, 542)),
    'reverb.on.lamp': ('red', (808, 580, 828, 600)),
    'reverb.on': ('dark', (827, 563, 913, 612)),
    'reverb.global.lamp': ('yellow', (829, 614, 849, 634)),
}

def main():
    a = np.asarray(Image.open(ART).convert('RGB')).astype(int)
    masks = _masks(a)
    holes = {k: blob(masks[c], w, largest=c == 'knob') for k, (c, w) in WINDOWS.items()}
    OUT.write_text(json.dumps({'_doc': 'measured by tools/effects_holes.py on ' + ART.name +
                               ', art px; do not edit', 'art_px': [a.shape[1], a.shape[0]],
                               'holes': holes}, indent=1), encoding='utf-8')
    for k, v in holes.items():
        print(f'{k:22} {v}')
    print('->', OUT)


if __name__ == '__main__':
    main()