"""Render the button assets the panel blits.

    blender --background --factory-startup --python tools/blender/render_assets.py -- <out dir>

One rig, every part: the whole point of rendering rather than painting is that a
single light description lights all of them, so nothing on the panel can
disagree about where the room is.

Sizes are twice what the panel draws, so the assets survive a HiDPI display.
Proportions are the part's own — 24 x 13 mm, or 1.85:1 — rather than the 2.47:1
the hand-drawn vocabulary had invented, because a moulding has one shape and the
legend beside it is what grows for a long name.
"""

import importlib.util
import os
import sys

import bpy

HERE = os.path.dirname(os.path.abspath(__file__))
spec = importlib.util.spec_from_file_location('button', os.path.join(HERE, 'button.py'))
button = importlib.util.module_from_spec(spec)
spec.loader.exec_module(button)

MM = button.MM

# What the panel asks for, at 2x. The portrait part is the same moulding turned,
# so it is modelled turned rather than rendered and rotated: rotating the image
# would carry the light round with it and put the lit edge down one side.
PARTS = [
    ('horz', (24.0 * MM, 13.0 * MM), (15.1 * MM, 7.5 * MM), 224, 122),
    ('vert', (13.0 * MM, 24.0 * MM), (7.5 * MM, 15.1 * MM), 122, 224),
]

STATES = [('', False), ('_down', True)]
TINTS = ('black', 'light', 'red')


def render_one(out_dir, name, base_size, plateau, width, height, tint, down):
    # Both turn together. Turning the block alone leaves its plateau lying the
    # other way, wider than the block can hold — it clips, and the part comes
    # back as a square with a rectangle on it.
    button.BASE = (base_size[0], base_size[1], 3.2 * MM)
    button.PLATEAU = plateau

    # The panel is present but held out of the picture: camera-invisible, shadow
    # visibility left on, so its cut edge shades the cap and occludes between
    # them while the panel itself stays in the background layer where it belongs.
    #
    # Without it a pressed button is not a pressed button. Sinking the block
    # under an orthographic camera looking straight down changes the silhouette
    # not at all and the shading almost as little — measured at 50.9 against
    # 51.2, which is nothing.
    #
    # What reads as travel on *this* part is the contact shadow. The skill's
    # description — the bezel's inner wall casting across the cap — belongs to a
    # cap sitting nearly flush in a bezel; a Nord switch body stands 2.4 mm
    # proud of a 1.6 mm panel, so the opening's wall is three and a half
    # millimetres below the cap's top and can shade nothing on it. What it can
    # do is take the shadow, and that shadow shortens and tightens as the body
    # goes down.
    button.RIG['opening'] = 1

    sink = 0.55 * MM if down else 0.0

    base, _ = button.build(tint)
    base.location = (base.location.x, base.location.y, base.location.z - sink)

    button.light_rig()
    button.camera()

    scn = bpy.context.scene
    scn.render.resolution_x = width
    scn.render.resolution_y = height

    path = os.path.join(out_dir, f'btn_{name}_{tint}{"_down" if down else ""}.png')
    button.render(path, width=width)
    return path


def main():
    argv = sys.argv[sys.argv.index('--') + 1:] if '--' in sys.argv else []
    # Absolute, always. Blender resolves a relative render path against the open
    # blend file, and under --factory-startup there is none — so the run reports
    # `wrote content/skin/rendered/btn_horz_black.png` twelve times and the
    # twelve files on disk keep the timestamp they had an hour earlier. Nothing
    # in the output says so.
    out_dir = os.path.abspath(argv[0] if argv else '.')
    os.makedirs(out_dir, exist_ok=True)

    for name, size, plateau, w, h in PARTS:
        for tint in TINTS:
            for suffix, down in STATES:
                path = render_one(out_dir, name, size, plateau, w, h, tint, down)
                print('ASSET', path)


if __name__ == '__main__':
    main()
