"""The fader cap: the one part on this panel whose position you read.

    blender --background --factory-startup --python tools/blender/fader.py \
        -- <out dir>

Every dimension here is measured, and the measurement is `tools/fader_check.py`
— four faders over two Stage 4 photographs, in units of the cap beside them,
because a photograph has no scale and the two frames differ by 1.7x in pixels
per millimetre.

**The index line is the point of the part.** A fader cap without one is a black
rectangle whose setting cannot be seen, and this project drew exactly that until
the photographs were read for it: a white stripe across the cap's full width,
sitting **0.264 of the way down its face** — 0.189 to 0.531 over four caps, and
the spread is wide because two of the boxes are loose rather than because the
part varies. The stripe is what the ladder beside it is read against.

The slot is punched into the sheet by `panel.py` at 4.5 mm; this is what runs in
it, and it overhangs the cut on both sides at 16.6 mm. That difference is why
the punch list carries the cut and the layout clears the knob.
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

CAP = {
    # tools/fader_check.py: 16.2 and 17.1 across, 8.4 and 11.7 deep, over two
    # frames. The medians, and they are the footprint the packer clears.
    'width': 16.6,
    'depth': 10.0,
    # A cap standing in a 4.5 mm slot has to be thicker than the slot to hide
    # it. Not measured — no photograph resolves a cap's height from straight on
    # — and it changes only the contact shadow at panel scale.
    'height': 9.0,
    'radius': 1.2,          # the corner, and it reads as a moulding not a chip
    # Where the white stripe sits, 0 at the cap's top edge — **and this is the
    # one number on the part that is not measured against what it names.**
    # `fader_check` reads it as a fraction of the recorded *box*, and the boxes
    # are not framed alike: one holds the slot above the cap and clips the cap
    # below, so its 0.531 becomes 0.348 against the cap it actually contains.
    # Two ways of finding the cap inside its box were built and both fail — the
    # dark extent swallows the contact shadow under an angled cap, and the
    # widest dark run finds that shadow instead of the cap.
    #
    # Even fixed, the caps sit at different angles and the stripe is on a face
    # that foreshortens, so a silhouette does not carry it: against their own
    # caps the four read 0.348, 0.211, 0.189 and 0.278. Settling it needs a
    # frame taken straight on, or re-recorded boxes. 0.264 is the four-box
    # median and is kept because nothing better has been measured, not because
    # it is right.
    'index': 0.264,
    # **0.432 of the cap's width, measured 2026-08-19.** It was 0.62, held there
    # because the reading was declared unstable — 0.08 to 0.44 over four caps.
    # That instability was the estimator: a level threshold counting samples
    # above `(max + median) / 2` gives 0.42 or 0.15 on one cap depending where
    # the cut falls, because a stripe's edge is a ramp. `fader_check` uses an
    # equivalent width now — the area the stripe adds over the cap's surface
    # divided by its peak, which has no threshold in it and holds to 2 % across
    # the one parameter it has left. Three of the four caps then read 0.409,
    # 0.432 and 0.473; the fourth reads 0.149 and is named as an outlier rather
    # than averaged in. Equivalent width is the right quantity to build from: on
    # a hard-edged slab it *is* the geometric width, and on a photographed
    # stripe blur preserves area, so the two are comparable.
    'index_width': 0.432,   # of the cap's own width — it stops short of both
    'index_height': 0.055,  # of the cap's depth
}

# The moulding is the cap's, so it is the cap's paint. A fader cap and a switch
# cap on a Nord are the same black plastic and nothing in eight photographs says
# otherwise.
# The black cap's own paint and roughness, not a second reading of the same
# plastic: a fader cap and a switch cap on a Nord are the same moulding and
# nothing in eight photographs says otherwise.
BODY, BODY_ROUGH = button.TINTS['black']
# **The same white ink as the silkscreen**, because that is what it is: one
# instrument has one white. `panel.py` carries it at 0.689 0.762 0.811 — the
# direction measured off the four Stage 4 frames by `panel_check.py`, at a
# level nothing has measured — and a second answer here would be a second
# white.
#
# The pair sheet is what sent this back: side by side with the hardware the
# render's stripe read dim rather than narrow. The width is settled now and is
# above; what stays open is the *dimness*, and it is not the ink. The cap's own
# face renders at 70 to 80 sRGB beside a stripe at 163, where the hardware's
# face sits near 18 — so the stripe reads as sitting on a lit shelf instead of
# running straight into the moulding. That is the panel-wide black-parts level,
# recorded in `v27-state.md`, and no change to this white reaches it.
INDEX = (0.689, 0.762, 0.811, 1.0)


def rounded_box(name, width, depth, height, radius):
    bpy.ops.mesh.primitive_cube_add(size=1.0)
    obj = bpy.context.active_object
    obj.name = name
    # `size=1.0` spans one unit, not two — halving here builds half the part,
    # and a part lit at half its size is lit wrong even when its sprite is
    # scaled back up by the painter.
    obj.scale = (width, depth, height)
    bpy.ops.object.transform_apply(scale=True)

    bevel = obj.modifiers.new('corner', 'BEVEL')
    bevel.width = radius
    bevel.segments = 6
    bevel.limit_method = 'ANGLE'
    bpy.ops.object.modifier_apply(modifier=bevel.name)
    obj.data.shade_smooth()
    return obj


def build():
    button.clear()

    body = rounded_box('fader_cap', CAP['width'] * MM, CAP['depth'] * MM,
                       CAP['height'] * MM, CAP['radius'] * MM)
    body.location = (0.0, 0.0, CAP['height'] * MM * 0.5)
    body.data.materials.append(
        button.matte('fader_body', BODY, BODY_ROUGH, sheen=0.25))

    # The stripe is printed on the face, so it is a thin slab standing a hair
    # proud rather than a texture: at 2 px/mm it is two pixels tall and what
    # makes it read is its own tiny shadow, exactly as the silkscreen does.
    index = rounded_box('fader_index',
                        CAP['width'] * CAP['index_width'] * MM,
                        CAP['depth'] * CAP['index_height'] * MM,
                        0.35 * MM, 0.08 * MM)
    index.location = (0.0,
                      CAP['depth'] * MM * (0.5 - CAP['index']),
                      CAP['height'] * MM + 0.05 * MM)
    index.data.materials.append(
        button.matte('fader_index', INDEX, 0.58, sheen=0.0))

    return body, index


def main():
    argv = sys.argv[sys.argv.index('--') + 1:] if '--' in sys.argv else []
    out_dir = os.path.abspath(argv[0] if argv else '.')
    os.makedirs(out_dir, exist_ok=True)

    build()

    # The sheet the cap stands on, camera-invisible: it takes the contact
    # shadow, which is most of what says the part is standing on something.
    bpy.ops.mesh.primitive_plane_add(size=0.08)
    plate = bpy.context.active_object
    plate.name = 'plate'
    plate.is_shadow_catcher = True
    plate.data.materials.append(
        button.matte('plate', button.PLATE, 0.62, sheen=0.0))

    button.light_rig()

    span = CAP['width'] * MM * 1.35
    cam_data = bpy.data.cameras.new('cam')
    cam_data.type = 'ORTHO'
    cam_data.ortho_scale = span
    cam_data.clip_start = 0.001
    cam = bpy.data.objects.new('cam', cam_data)
    bpy.context.scene.collection.objects.link(cam)
    cam.location = (0.0, 0.0, 0.15)
    bpy.context.scene.camera = cam

    # 2x of the 33 px a 16.6 mm cap gets at the panel's own 2 px/mm, rounded to
    # the same headroom the button sprites carry.
    width = 132
    scn = bpy.context.scene
    scn.render.engine = 'CYCLES'
    print(f'cycles device -> {button.use_gpu(scn)}')
    scn.cycles.samples = int(button.RIG['samples'])
    scn.cycles.use_denoising = True
    scn.view_settings.view_transform = 'Standard'
    scn.render.film_transparent = True
    scn.render.image_settings.file_format = 'PNG'
    scn.render.resolution_x = width
    scn.render.resolution_y = int(round(width * CAP['depth'] / CAP['width']))

    path = os.path.join(out_dir, 'fader_cap.png')
    button.render(path, width=width,
                  aspect=CAP['depth'] / CAP['width'])
    print('ASSET', path)


if __name__ == '__main__':
    main()
