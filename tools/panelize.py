"""Turn the manual's flat panel artwork into something that reads as hardware.

The vector artwork from tools/extract_panel.py is dimensionally exact and
completely flat — it is a technical diagram, and the acceptance criterion for
this project is that the plugin look like a real Nord.

Two passes, because the panel has two kinds of surface and one renderer does
neither of them well.

**The surface pass** treats the panel as geometry. A height field is built from
the artwork's own flat fills — chassis at zero, panels raised, buttons above
those, the screen recessed under glass — and every pixel takes a normal from
that field. Lighting is then real: diffuse from a key light, a Blinn-Phong
specular whose tightness comes from the material, ambient occlusion from how
recessed a pixel is, and a rim term. That is where the depth of a modern plugin
comes from; a bevel filter can only ever fake the edges.

**The knob pass** composites each knob separately, at four times the final
resolution. Knobs are the element the eye checks first and the only one with
real curvature, so they get a dedicated renderer — dome, grazing rim, tight
specular on the inset top face, moulded ridging, cast shadow — rather than
whatever a height field can express.

Geometry comes from the PDF throughout, never from pixels. Every knob and LED is
a filled circle in the vector data — four Bezier curves, which is what separates
one from a rounded rectangle — so centres and radii are exact at any resolution.
An early attempt to find knobs by thresholding dark blobs located three of the
sixteen.

Usage:
    python panelize.py <manual.pdf> <flat.png> <out.png> [dpi]
"""

import collections
import math
import sys

import numpy as np
import pymupdf
from PIL import Image
from scipy import ndimage

from extract_panel import CROP, EDGE, PANEL_PAGE

# Diameters in points, measured across the crop: knobs cluster at 9 and 10,
# LEDs at 3. Nothing sits between, so a single threshold separates them.
KNOB_MIN_DIAMETER = 8.0
LED_MAX_DIAMETER = 4.0

# The artwork's knob fill, which distinguishes a knob from a pale button of
# similar size.
KNOB_FILL_MAX = 0.30

SUPERSAMPLE = 4

# Materials, classified by the artwork's own flat fills. Height is in arbitrary
# units that only matter relative to each other; shininess is the Phong
# exponent and gloss scales the specular contribution.
Material = collections.namedtuple("Material", "height shininess gloss")

CHASSIS = Material(0.0, 12.0, 0.05)     # painted metal, nearly matte
PANEL_LIGHT = Material(1.6, 18.0, 0.10)
PANEL_DARK = Material(1.6, 22.0, 0.13)
BUTTON = Material(3.0, 60.0, 0.55)      # moulded plastic, distinctly glossy
SCREEN = Material(0.7, 200.0, 0.75)     # glass

# The light everything agrees on. Upper left is the convention every hardware
# photograph follows, so the eye reads depth without being told.
KEY_LIGHT = (-0.42, -0.55, 0.72)


# --- geometry ---------------------------------------------------------------


def circles(page, dpi):
    """Knob and LED geometry, in pixels of the composited render.

    The render is a chassis strip butted against the crop, so x is measured from
    the crop's own left edge and pushed right by the strip's width. Offsetting
    from the strip's left instead puts every knob 200 pt adrift.
    """
    scale = dpi / 72.0
    strip = (EDGE.x1 - EDGE.x0) * scale
    knobs, leds = [], []
    for drawing in page.get_drawings():
        rect = drawing["rect"]
        if not CROP.intersects(rect):
            continue
        w, h = rect.width, rect.height
        if w < 2 or h < 2 or abs(w - h) / max(w, h) > 0.12:
            continue
        kinds = collections.Counter(item[0] for item in drawing["items"])
        fill = drawing.get("fill")
        if kinds.get("c", 0) < 3 or not fill:
            continue
        entry = {
            "x": strip + (rect.x0 + w / 2 - CROP.x0) * scale,
            "y": (rect.y0 + h / 2 - CROP.y0) * scale,
            "r": w / 2 * scale,
            "fill": tuple(fill),
        }
        if w >= KNOB_MIN_DIAMETER and max(fill) <= KNOB_FILL_MAX:
            knobs.append(entry)
        elif w <= LED_MAX_DIAMETER:
            leds.append(entry)
    return knobs, leds


# --- surface pass -----------------------------------------------------------


def classify(rgb):
    """Height and material maps, from the artwork's flat fills."""
    r, g, b = rgb[:, :, 0], rgb[:, :, 1], rgb[:, :, 2]
    ri, gi, bi = r.astype(int), g.astype(int), b.astype(int)

    red = (r > 110) & (g < 90) & (b < 90)
    screen = (r < 45) & (g < 55) & (b < 80)
    light = (r > 150) & (g > 160) & (b > 165)
    dark = (r > 60) & (r < 130) & (abs(gi - ri) < 22) & (abs(bi - ri) < 26)
    silver = ((r > 130) & (r < 210) & (abs(gi - ri) < 18)
              & (abs(bi - ri) < 18) & ~light)

    height = np.full(r.shape, CHASSIS.height, np.float32)
    shine = np.full(r.shape, CHASSIS.shininess, np.float32)
    gloss = np.full(r.shape, CHASSIS.gloss, np.float32)

    for mask, mat in ((light, PANEL_LIGHT), (dark, PANEL_DARK),
                      (silver, BUTTON), (screen, SCREEN)):
        height[mask] = mat.height
        shine[mask] = mat.shininess
        gloss[mask] = mat.gloss
    height[red] = CHASSIS.height
    return height, shine, gloss


def shade_surface(albedo, height, shine, gloss):
    """Diffuse, specular, ambient occlusion and rim, from the height field."""
    # Smoothed first, so edges become chamfers a few pixels wide rather than
    # infinitely sharp cliffs — which is what a moulded edge actually is.
    smooth = ndimage.gaussian_filter(height, 1.4)
    gy, gx = np.gradient(smooth)
    flat = np.full_like(gx, 1.6)
    norm = np.sqrt(gx * gx + gy * gy + flat * flat)
    nx, ny, nz = -gx / norm, -gy / norm, flat / norm

    lx, ly, lz = KEY_LIGHT
    diffuse = np.clip(nx * lx + ny * ly + nz * lz, 0, 1)

    # Ambient occlusion: a pixel sitting below its surroundings is shadowed by
    # them, and the difference between the height and a wide blur of it is a
    # cheap and convincing proxy for that.
    wide = ndimage.gaussian_filter(height, 9.0)
    ao = np.clip(1.0 + (height - wide) * 0.30, 0.55, 1.12)

    hx, hy, hz = lx, ly, lz + 1.0
    hn = math.sqrt(hx * hx + hy * hy + hz * hz)
    ndoth = np.clip(nx * hx / hn + ny * hy / hn + nz * hz / hn, 0, 1)
    specular = np.power(ndoth, shine) * gloss

    # Grazing angles pick up the room, which is what stops black plastic from
    # reading as a hole punched in the panel.
    rim = np.power(np.clip(1.0 - nz, 0, 1), 2.4) * 0.28

    lit = albedo * (0.62 * ao + 0.52 * diffuse)[:, :, None]
    lit += (specular * 255.0)[:, :, None]
    lit += (rim * 255.0)[:, :, None] * 0.5
    return lit


# --- knob pass --------------------------------------------------------------


def indicator_angle(rgb, x, y, r):
    """The direction a knob points, read off the artwork.

    The pointer is the brightest thing inside the knob, so its angle is the mean
    direction of the bright pixels. Measured from the render rather than taken
    from the vector data because the pointer is a stroked path, and attributing
    one to its knob is harder than this is to measure.
    """
    h, w = rgb.shape[:2]
    x0, y0 = max(0, int(x - r)), max(0, int(y - r))
    x1, y1 = min(w, int(math.ceil(x + r))), min(h, int(math.ceil(y + r)))
    if x1 <= x0 or y1 <= y0:
        return None
    patch = rgb[y0:y1, x0:x1].mean(axis=2)
    yy, xx = np.mgrid[y0:y1, x0:x1]
    dx, dy = xx - x, yy - y
    bright = ((dx * dx + dy * dy) <= (r * 0.92) ** 2) & (patch > 150)
    if bright.sum() < 3:
        return None
    return math.atan2(float(dy[bright].mean()), float(dx[bright].mean()))


def draw_knob(canvas, x, y, r, angle):
    """Composite one knob, built at SUPERSAMPLE and averaged down.

    A knob is the element the eye checks first, and aliased edges read as a
    drawing however good the shading is.
    """
    pad = int(math.ceil(r * 1.55))
    size = pad * 2 * SUPERSAMPLE
    if size < 8:
        return
    centre = pad * SUPERSAMPLE
    rr = r * SUPERSAMPLE

    yy, xx = np.mgrid[0:size, 0:size].astype(np.float32)
    dx, dy = xx - centre, yy - centre
    dist = np.sqrt(dx * dx + dy * dy)

    lx, ly = KEY_LIGHT[0], KEY_LIGHT[1]
    length = math.sqrt(lx * lx + ly * ly)
    lambert = np.clip((dx * lx / length + dy * ly / length)
                      / np.maximum(dist, 1e-3), -1.0, 1.0)

    body = np.zeros((size, size, 3), np.float32)
    alpha = np.zeros((size, size), np.float32)

    shadow = np.clip(1.0 - (np.sqrt((dx - rr * 0.10) ** 2
                                    + (dy - rr * 0.14) ** 2) - rr) / (rr * 0.42),
                     0.0, 1.0)
    alpha = np.maximum(alpha, shadow * 0.55)

    skirt = dist <= rr
    dome = np.sqrt(np.clip(1.0 - (dist / np.maximum(rr, 1e-3)) ** 2, 0.0, 1.0))
    base = 0.085 + 0.115 * dome + 0.16 * np.clip(lambert, 0, 1) ** 2
    theta = np.arctan2(dy, dx)
    ridges = 0.016 * np.sin(theta * 44.0) * np.clip(1.0 - dome, 0, 1)
    body[skirt] = (base + ridges)[skirt, None]

    rim = np.clip(1.0 - np.abs(dist - rr * 0.96) / (rr * 0.09), 0, 1)
    body += (rim * np.clip(lambert, 0, 1) * 0.42)[:, :, None]
    body -= (rim * np.clip(-lambert, 0, 1) * 0.05)[:, :, None]

    top = dist <= rr * 0.70
    body[top] = (0.115 + 0.10 * dome + 0.10 * np.clip(lambert, 0, 1))[top, None]

    spec = np.exp(-(((dx + rr * 0.30) ** 2 + (dy + rr * 0.34) ** 2)
                    / (2.0 * (rr * 0.20) ** 2)))
    body += (spec * 0.30)[:, :, None] * top[:, :, None]

    alpha[skirt] = 1.0

    if angle is not None:
        ux, uy = math.cos(angle), math.sin(angle)
        along = dx * ux + dy * uy
        across = np.abs(-dx * uy + dy * ux)
        body[(across <= rr * 0.062) & (along >= rr * 0.10)
             & (along <= rr * 0.99)] = 0.93

    body = np.clip(body, 0.0, 1.0)
    small = (size // SUPERSAMPLE, size // SUPERSAMPLE)
    body_img = np.asarray(Image.fromarray((body * 255).astype(np.uint8))
                          .resize(small, Image.LANCZOS)).astype(np.float32)
    alpha_img = np.asarray(
        Image.fromarray((np.clip(alpha, 0, 1) * 255).astype(np.uint8))
        .resize(small, Image.LANCZOS)).astype(np.float32) / 255.0

    px, py = int(round(x)) - pad, int(round(y)) - pad
    h, w = canvas.shape[:2]
    sx, sy = max(0, -px), max(0, -py)
    dx0, dy0 = max(0, px), max(0, py)
    cw = min(body_img.shape[1] - sx, w - dx0)
    ch = min(body_img.shape[0] - sy, h - dy0)
    if cw <= 0 or ch <= 0:
        return
    src = body_img[sy:sy + ch, sx:sx + cw]
    a = alpha_img[sy:sy + ch, sx:sx + cw][:, :, None]
    dst = canvas[dy0:dy0 + ch, dx0:dx0 + cw]
    canvas[dy0:dy0 + ch, dx0:dx0 + cw] = dst * (1 - a) + src * a


# --- finishing --------------------------------------------------------------


def add_led_bloom(canvas, leds):
    """LEDs emit. A dot the size of its hole reads as printed ink."""
    h, w = canvas.shape[:2]
    for led in leds:
        fill = np.array(led["fill"], np.float32)
        # Only the lit ones. An LED that is on is drawn in a saturated colour;
        # unlit ones are dark grey, and the white circles scattered across the
        # artwork are highlights and pointer caps, which bloom into blown-out
        # blobs if they are treated as emitters.
        if fill.max() < 0.35 or (fill.max() - fill.min()) < 0.22:
            continue
        colour = fill * 255.0
        r = led["r"]
        reach = r * 5.0
        x0, y0 = max(0, int(led["x"] - reach)), max(0, int(led["y"] - reach))
        x1 = min(w, int(math.ceil(led["x"] + reach)))
        y1 = min(h, int(math.ceil(led["y"] + reach)))
        if x1 <= x0 or y1 <= y0:
            continue
        yy, xx = np.mgrid[y0:y1, x0:x1].astype(np.float32)
        d = np.sqrt((xx - led["x"]) ** 2 + (yy - led["y"]) ** 2)
        halo = np.exp(-(d ** 2) / (2.0 * (r * 1.5) ** 2)) * 0.62
        core = np.clip(1.0 - (d - r * 0.5) / (r * 0.5), 0, 1) * 0.75
        canvas[y0:y1, x0:x1] = np.minimum(
            canvas[y0:y1, x0:x1] + (halo + core)[:, :, None] * colour, 255.0)


def finish(canvas, rng):
    """Paint grain, the falloff of a light above the instrument, a vignette."""
    h, w = canvas.shape[:2]
    canvas += rng.normal(0.0, 3.0, (h, w, 1)).astype(np.float32)
    yy = np.linspace(0.0, 1.0, h, dtype=np.float32)[:, None, None]
    canvas *= (1.06 - 0.13 * yy)
    xx = np.linspace(-1.0, 1.0, w, dtype=np.float32)[None, :, None]
    yv = np.linspace(-1.0, 1.0, h, dtype=np.float32)[:, None, None]
    canvas *= 1.0 - 0.10 * np.clip((xx ** 2) * 0.55 + (yv ** 2) * 0.45, 0, 1)


def panelize(pdf_path, flat_path, out_path, dpi):
    page = pymupdf.open(pdf_path)[PANEL_PAGE]
    flat = Image.open(flat_path).convert("RGB")
    rgb = np.asarray(flat)

    knobs, leds = circles(page, dpi)
    print(f"  {len(knobs)} boutons, {len(leds)} LED")

    height, shine, gloss = classify(rgb)
    canvas = shade_surface(rgb.astype(np.float32), height, shine, gloss)

    # Knobs last, over the shaded surface: the height field cannot express a
    # turned object, and letting it try leaves them softer than the buttons.
    for knob in knobs:
        draw_knob(canvas, knob["x"], knob["y"], knob["r"],
                  indicator_angle(rgb, knob["x"], knob["y"], knob["r"]))

    add_led_bloom(canvas, leds)
    finish(canvas, np.random.default_rng(20260814))

    Image.fromarray(np.clip(canvas, 0, 255).astype(np.uint8)).save(out_path)
    print(f"  -> {out_path}")


if __name__ == "__main__":
    if len(sys.argv) < 4:
        sys.exit(__doc__)
    panelize(sys.argv[1], sys.argv[2], sys.argv[3],
             int(sys.argv[4]) if len(sys.argv) > 4 else 600)
