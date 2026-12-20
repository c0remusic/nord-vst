"""Measure the moulding grain on Nord hardware, across every photograph there is.

One photograph cannot answer this. Each carries its own JPEG quantisation, its
own sensor noise and its own downsampling, and all three land in the same band
as the thing being measured — so a single read is a measurement of that image's
compression as much as of the plastic.

The method, per photograph:

  * high-pass at a fixed radius and take the RMS of the residual;
  * find the noise floor rather than pointing at one, as the fifth percentile of
    the quietest dark flat patches in the frame. Reading it off what *looks*
    smooth catches a legend edge and reports a floor above the signal, which
    would conclude that the caps carry no texture at all;
  * subtract the floor in quadrature;
  * group patches by their own colour, so the three materials separate
    themselves rather than being boxed by hand.

The ratio between materials is the robust statistic. Absolute counts scale with
whatever resolution each image survived at, and the cap-to-chassis ratio does
not — it is the same two plastics in the same frame under the same light.

    python tools/grain_check.py
"""

from pathlib import Path

import numpy as np
from PIL import Image, ImageFilter

REFERENCE = Path(__file__).resolve().parents[1] / 'content' / 'reference'
BLUR = 2.2          # px; the cutoff, in the frames' own pixels
PATCH = 7           # half-width of a sample patch
STEP = 10


def survey(path):
    """Grain RMS above the noise floor, per material, for one photograph."""
    image = Image.open(path).convert('RGB')
    rgb = np.asarray(image).astype(float)

    if min(rgb.shape[:2]) < 300:
        return None

    lum = rgb @ [0.299, 0.587, 0.114]
    blur = np.asarray(Image.fromarray(np.clip(lum, 0, 255).astype(np.uint8))
                      .filter(ImageFilter.GaussianBlur(BLUR))).astype(float)
    high = lum - blur

    floors, caps, plates, chassis = [], [], [], []

    for y in range(PATCH, rgb.shape[0] - PATCH, STEP):
        for x in range(PATCH, rgb.shape[1] - PATCH, STEP):
            window = lum[y - PATCH:y + PATCH, x - PATCH:x + PATCH]

            if window.std() > 6:                 # an edge or a legend crosses it
                continue

            red, green, blue = rgb[y - PATCH:y + PATCH,
                                   x - PATCH:x + PATCH].reshape(-1, 3).mean(0)
            rms = high[y - PATCH:y + PATCH, x - PATCH:x + PATCH].std()

            if max(red, green, blue) < 40:
                floors.append(rms)
            if max(red, green, blue) < 62 and abs(red - blue) < 14:
                caps.append(rms)
            elif 55 < green < 105 and abs(red - blue) < 22 and blue > red:
                plates.append(rms)
            elif red > 90 and red - blue > 45:
                chassis.append(rms)

    if len(floors) < 40 or len(caps) < 120:
        return None

    floor = float(np.percentile(floors, 5))

    def above(values):
        if len(values) < 120:
            return None
        return float(np.sqrt(max(np.median(values) ** 2 - floor ** 2, 0.0)))

    return {'floor': floor, 'cap': above(caps), 'plate': above(plates),
            'chassis': above(chassis), 'patches': len(caps)}


def main():
    rows = []

    for path in sorted(REFERENCE.iterdir()):
        try:
            got = survey(path)
        except Exception:
            continue
        if got and got['cap']:
            rows.append((path.name, got))

    print(f'{"photograph":42s} {"floor":>6s} {"cap":>6s} {"plate":>6s} '
          f'{"chassis":>8s} {"x cap":>6s}')
    for name, got in rows:
        ratio = (got['chassis'] / got['cap']) if got['chassis'] else None
        print(f'{name:42s} {got["floor"]:6.2f} {got["cap"]:6.2f} '
              f'{(got["plate"] or 0):6.2f} {(got["chassis"] or 0):8.2f} '
              f'{(f"{ratio:.1f}" if ratio else "-"):>6s}')

    caps = np.array([g['cap'] for _, g in rows])
    ratios = np.array([g['chassis'] / g['cap'] for _, g in rows
                       if g['chassis'] and g['cap']])
    # The panel's own grain, as a ratio for the same reason the chassis is one.
    # It was being printed per frame and never summarised, so the faceplate had
    # nothing to set its texture from but the cap's — and the panel is painted
    # steel where the cap is moulded plastic. They are not the same surface and
    # the photographs say so.
    plates = np.array([g['plate'] / g['cap'] for _, g in rows
                       if g['plate'] and g['cap']])

    print(f'\n{len(rows)} photographs')
    print(f'  cap grain     median {np.median(caps):.2f}'
          f'   quartiles {np.percentile(caps, 25):.2f} .. {np.percentile(caps, 75):.2f}')
    if len(ratios):
        print(f'  chassis / cap median {np.median(ratios):.1f}'
              f'   quartiles {np.percentile(ratios, 25):.1f} .. '
              f'{np.percentile(ratios, 75):.1f}   ({len(ratios)} frames)')
    if len(plates):
        print(f'  plate / cap   median {np.median(plates):.1f}'
              f'   quartiles {np.percentile(plates, 25):.1f} .. '
              f'{np.percentile(plates, 75):.1f}   ({len(plates)} frames)')


if __name__ == '__main__':
    main()
