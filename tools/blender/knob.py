"""Build and render a Nord knob as a plugin GUI asset.

    blender --background --factory-startup --python tools/blender/knob.py -- <out dir>

Shares button.py's light rig, material and camera. That is not tidiness: one
light rig for every control in a GUI is the rule, because separately lit parts
composite into a collage where each is correct alone and the assembled panel is
wrong — a bug that is very hard to see, since nothing is individually at fault.

Measured off the photographs with tools/knob_check.py rather than chosen:

    diameter        17.3 mm on the section knobs, 24.4 on Master Level,
                    both against a button cap calibrated in the same frame
    flutes          median 35.6, quartiles 33.3 .. 37.2 over eighteen frames.
                    On fourteen it read 35 with quartiles 31 .. 36 and was set
                    to 32; the wider set tightens it and moves it up
    height          0.72 of the diameter, median over six knobs
    pointer         reaches 0.87 of the silhouette's radius, quartiles
                    0.87 .. 0.93 over eight knobs, and stops well short of
                    centre. This part renders at 0.89 by the same operator —
                    `pointer_out` below is a fraction of the *top face* and is
                    not that number

A rotary control ships as a filmstrip: the part rendered through its travel,
frames stacked vertically in one PNG. That is not a resolution problem but a
light one — when a real knob turns, the part moves and the highlight stays put,
anchored to the room. A rotated bitmap moves the highlight with the part and the
eye reads "sticker on a pivot" however detailed the artwork.

Frame 0 is the minimum. Stated rather than assumed, because assuming it is how a
strip that animates beautifully drives a control backwards.
"""

import importlib.util
import math
import os
import sys

import bmesh
import bpy
import mathutils

HERE = os.path.dirname(os.path.abspath(__file__))
spec = importlib.util.spec_from_file_location('button', os.path.join(HERE, 'button.py'))
button = importlib.util.module_from_spec(spec)
spec.loader.exec_module(button)

MM = button.MM

# The part. Diameters are measured; the rest is the vocabulary knob-geometry.md
# lays out, where every entry is a place for the key light to land.
KNOB = {
    'diameter': 17.3,
    # h/D measured on knobs standing on the *red chassis*, where "dark and not
    # red" separates the part from its ground. On a slate plate the knob and the
    # plate are both dark and no threshold can tell them apart — every attempt
    # to measure there merged the two and reported a knob 23 diameters tall.
    #
    # Thirteen knobs found that way, and the three at 87 degrees of tilt are the
    # ones to believe: seen nearly side on the height projects almost 1:1, so
    # the estimate barely depends on the tilt it was derived from. They read
    # 0.55, 0.57, 0.62. On a 17.3 mm knob that is 10.0 mm.
    'height': 10.0,
    # Read off the side-by-side against the EQ BASS crop, which is what the
    # first pass got wrong and in which direction:
    #
    #   the cap sat in a deep wide recess with a bright ring round it; on the
    #   part the top is nearly flush behind a thin rim — inset 0.45 -> 0.15,
    #   shoulder 0.92 -> 0.97 of the skirt;
    #   the flutes stopped well below the rim behind a smooth band; on the part
    #   they run almost to it;
    #   the cone is stronger than 0.93.
    'taper': 0.87,        # top radius as a fraction of the base's
    'flutes': 36,
    # 0.35, not 0.50. Side by side with the EQ crop the grooves were reading far
    # darker than the part's, which on a knob 17 mm across is the difference
    # between a moulding and a gear.
    'flute_depth': 0.35,
    'cap_inset': 0.15,    # the top sits just below the skirt's rim
    'cap_dome': 0.28,     # no real knob has a planar top
    'roll': 0.40,         # the skirt's own top edge
    'gap': 0.40,          # the knob floats clear of the panel
    'pointer_in': 0.42,   # fractions of the radius
    # **0.96, and the number it replaced was never a measurement.** This was
    # 0.98 against a photographic reading of 0.96 quoted at quartiles
    # 0.96 .. 0.96 — no spread at all, which read as the tightest figure on the
    # part and was `knob_check`'s own last sampling ring. Its rings ran 0.10 to
    # 0.96 and its test fired on two bright pixels anywhere on one, so every
    # knob saturated. Fixed 2026-08-19: the rings reach 1.05 and a ring counts
    # only when its bright samples form one contiguous arc at the pointer's own
    # bearing. The photographs then read **0.87 on quartiles 0.87 .. 0.93**, and
    # the reading no longer moves with the limit — 0.88, 0.87, 0.86, 0.87 at
    # limits of 0.96, 1.05, 1.20 and 1.40.
    #
    # **And this fraction is not that quantity.** It masks the pointer on the
    # knob's *top face*, while a photograph sees the silhouette, which is the
    # base of a truncated cone. `knob_check` now reads this project's own strip
    # with the operator it uses on the photographs: the render at 0.96 shows
    # **0.89 of the silhouette**, inside the hardware's quartiles. That is what
    # justifies the value — not the fraction matching a photograph's number,
    # which it never could.
    #
    # `pointer_in` keeps its 0.42 against a measured 0.48 on quartiles
    # 0.29 .. 0.79; ours reads 0.42 by the same operator, and a median with that
    # much spread under it sets nothing anyway.
    'pointer_out': 0.96,
    # **0.65, not 1.05.** 1.05 was never measured — it was the one marker number
    # `knob_check` declares it cannot read ("no reading separates the pointer's
    # width from its own blur"), so it sat unchecked at twice the part. Measured
    # 2026-08-21 on `stage4_layer_effects.webp` by isolating the marker from the
    # cap's specular: at each bearing take the *minimum* brightness over the
    # radius band 0.45..0.80 R — the marker stays bright across the whole band,
    # the highlight (bright only at large r) drops out — then the FWHM of that
    # signal at mid-radius. Four knobs read width/diameter 0.016 .. 0.049, median
    # 0.030; the best-contrast knob (mod1.rate) reads 0.049. On a 17.3 mm knob
    # 0.038 is 0.65 mm. A first, highlight-polluted reading gave 0.11 and pointed
    # the wrong way — the lesson is that the marker must be separated from the
    # specular before it can be measured at all, which is exactly what
    # `knob_check` warns it does not do. TODO: fold this operator into
    # `knob_check` so the width stops being a blind spot.
    'pointer_width': 0.65,
}

FRAMES = 99
SWEEP = 300.0             # degrees, the usual rotary travel


def profile(p, steps=26):
    """The skirt's section, bottom to top: wall, roll, cap inset, domed top."""
    radius = p['diameter'] * 0.5 * MM
    top_r = radius * p['taper']
    height = p['height'] * MM
    roll = p['roll'] * MM
    inset = p['cap_inset'] * MM
    dome = p['cap_dome'] * MM
    gap = p['gap'] * MM

    points = [(0.0, gap), (radius, gap)]

    # up the tapered wall to where the top edge starts rolling over
    points.append((top_r + roll * 0.4, gap + height - roll))

    for i in range(1, steps + 1):                       # the roll
        a = (math.pi * 0.5) * i / steps
        points.append((top_r - roll + roll * math.cos(a),
                       gap + height - roll + roll * math.sin(a)))

    # across the inset shoulder, then down into the cap's own recess
    shoulder = top_r - roll
    points.append((shoulder * 0.97, gap + height - inset))

    for i in range(1, steps + 1):                       # the domed top
        f = 1.0 - i / steps
        points.append((shoulder * 0.97 * f,
                       gap + height - inset + dome * (1.0 - f * f)))

    return points


def build(p=KNOB):
    """The rotor, as one lathed solid with its flutes cut in."""
    button.clear()

    section = profile(p)
    segments = max(int(p['flutes']) * 8, 192)

    bm = bmesh.new()
    rings = []

    for i in range(segments):
        angle = 2.0 * math.pi * i / segments
        # The flutes are a radial modulation of the lathe, not a boolean. A ring
        # of subtracted cylinders is the usual recipe and it leaves the fillets
        # to the solver; a modulated profile puts them in the surface itself and
        # cannot fail silently.
        scallop = 0.5 - 0.5 * math.cos(p['flutes'] * angle)
        column = []
        for r, z in section:
            depth = p['flute_depth'] * MM * scallop
            # Only the wall is fluted: the top rolls over clean, as it does on
            # the part.
            reach = max(min((z - p['gap'] * MM) / (p['height'] * MM * 0.94), 1.0), 0.0)
            cut = depth * (1.0 - reach ** 10) if r > 1e-6 else 0.0
            column.append(bm.verts.new((max(r - cut, 0.0) * math.cos(angle),
                                        max(r - cut, 0.0) * math.sin(angle), z)))
        rings.append(column)

    for a, b in zip(rings, rings[1:] + rings[:1]):
        for i in range(len(section) - 1):
            va, vb, vc, vd = a[i], a[i + 1], b[i + 1], b[i]
            if va.co == vd.co and vb.co == vc.co:
                continue
            corners = [v for k, v in enumerate((va, vb, vc, vd))
                       if k == 0 or v.co != (va, vb, vc, vd)[k - 1].co]
            if len(corners) >= 3:
                bm.faces.new(corners)

    bmesh.ops.remove_doubles(bm, verts=bm.verts[:], dist=1e-7)
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces[:])

    mesh = bpy.data.meshes.new('knob')
    bm.to_mesh(mesh)
    bm.free()

    rotor = bpy.data.objects.new('knob', mesh)
    bpy.context.scene.collection.objects.link(rotor)
    mesh.shade_smooth()

    bpy.context.view_layer.objects.active = rotor
    rotor.select_set(True)
    try:
        bpy.ops.object.shade_auto_smooth(angle=math.radians(34.0))
    except (AttributeError, RuntimeError):
        mesh.shade_smooth()

    rotor.data.materials.append(material(p))

    bpy.ops.mesh.primitive_plane_add(size=0.2)
    plate = bpy.context.active_object
    plate.name = 'plate'
    plate.is_shadow_catcher = True
    plate.data.materials.append(button.matte('plate', (0.085, 0.095, 0.105, 1.0),
                                             0.62, sheen=0.0))
    return rotor


def material(p):
    """Body and marker in one shader, the marker switched by an object-space mask.

    A separate white part is where "pasted on" comes from, and it fails on four
    counts at once: it shares no micro-surface with the body, its edges sit below
    the bevel's visible threshold, it is usually far too bright, and it tends to
    be drawn across the whole cap. A mask in the body's own material cannot sit
    proud, cannot leave an open slot, and inherits the grain exactly.
    """
    # Cool, and darker than it looks like it should be. Measured over the body's
    # middle two quartiles, so the pointer and the highlight do not set it, the
    # hardware reads 46 49 55 against 55 55 55 — darker *and* blue-leaning,
    # because a black plastic mirrors the room and rooms are cooler than
    # neutral. The ratios are converted to linear before being applied, since
    # albedo is linear and the comparison is not.
    #
    # Internal contrast was already right at that point: 0.413 on the hardware
    # against 0.391 here, which is what says the flutes are the right depth.
    mat = button.matte('knob', (0.0136, 0.0168, 0.0243, 1.0), 0.44, sheen=0.0)

    # The lever is the specular level, and finding that took the one-line test
    # the debugging notes open with: set Base Color to pure black and re-render.
    # It came back at 47.2 — so 86% of what this knob shows is specular, and
    # scaling the albedo by a quarter moved the measured body by two counts.
    # Roughness did nothing either, which the same entry explains: lowering it
    # concentrates a reflection, and this source is broad enough that there is
    # nothing to concentrate.
    #
    #   spec 0.50  55.0      spec 0.25  42.7      spec 0.22  41.1
    #
    # 0.30 lands on the hardware's 46. What is not chased is its blue lean —
    # 46 49 55 against a neutral 47 47 47 — because a specular reflects the
    # room, and cooling this room to match one photograph would cool every part
    # that shares the rig, which is the one thing the shared rig exists to stop.
    for name in ('Specular IOR Level', 'Specular'):
        if name in mat.node_tree.nodes['Principled BSDF'].inputs:
            mat.node_tree.nodes['Principled BSDF'].inputs[name].default_value = 0.30
    nodes, links = mat.node_tree.nodes, mat.node_tree.links
    bsdf = nodes['Principled BSDF']

    coords = nodes.new('ShaderNodeTexCoord')
    sep = nodes.new('ShaderNodeSeparateXYZ')
    links.new(coords.outputs['Object'], sep.inputs['Vector'])

    radius = p['diameter'] * 0.5 * MM
    half = p['pointer_width'] * 0.5 * MM

    # |x| < half width
    across = nodes.new('ShaderNodeMath'); across.operation = 'ABSOLUTE'
    links.new(sep.outputs['X'], across.inputs[0])
    narrow = nodes.new('ShaderNodeMath'); narrow.operation = 'LESS_THAN'
    narrow.inputs[1].default_value = half
    links.new(across.outputs[0], narrow.inputs[0])

    # y beyond the inner radius: the outer radius only, never through the centre
    outboard = nodes.new('ShaderNodeMath'); outboard.operation = 'GREATER_THAN'
    outboard.inputs[1].default_value = radius * p['pointer_in']
    links.new(sep.outputs['Y'], outboard.inputs[0])

    both = nodes.new('ShaderNodeMath'); both.operation = 'MULTIPLY'
    links.new(narrow.outputs[0], both.inputs[0])
    links.new(outboard.outputs[0], both.inputs[1])

    # and only on the top, so it does not wrap down the skirt
    high = nodes.new('ShaderNodeMath'); high.operation = 'GREATER_THAN'
    high.inputs[1].default_value = (p['gap'] + p['height'] - p['cap_inset'] - 0.25) * MM
    links.new(sep.outputs['Z'], high.inputs[0])

    mask = nodes.new('ShaderNodeMath'); mask.operation = 'MULTIPLY'
    links.new(both.outputs[0], mask.inputs[0])
    links.new(high.outputs[0], mask.inputs[1])

    # Printed ink, not paint: nearer 0.45 than the 0.78 that blows out against a
    # 2% body, and matter than the surface it sits on.
    ink = nodes.new('ShaderNodeMixRGB')
    ink.inputs['Color1'].default_value = (0.021, 0.021, 0.022, 1.0)
    ink.inputs['Color2'].default_value = (0.44, 0.435, 0.42, 1.0)
    links.new(mask.outputs[0], ink.inputs['Fac'])
    links.new(ink.outputs['Color'], bsdf.inputs['Base Color'])

    return mat


def main():
    argv = sys.argv[sys.argv.index('--') + 1:] if '--' in sys.argv else []
    out_dir = os.path.abspath(argv[0] if argv else '.')
    os.makedirs(out_dir, exist_ok=True)

    rotor = build()
    button.light_rig()

    scn = bpy.context.scene
    span = KNOB['diameter'] * MM * 1.30
    cam_data = bpy.data.cameras.new('cam')
    cam_data.type = 'ORTHO'
    cam_data.ortho_scale = span
    cam_data.clip_start = 0.001
    cam = bpy.data.objects.new('cam', cam_data)
    scn.collection.objects.link(cam)
    cam.location = (0.0, 0.0, 0.15)
    scn.camera = cam

    # 192, not 128. The panel draws a medium knob at 46 px and a large one at 66,
    # so 192 is between 3x and 4x of what is shown — the same headroom the
    # button sprites already have at 224 for a 56 px cap. Held as raw bitmaps
    # that is 14 MB for the strip, against the 33 the budget allows at 256.
    width = 192
    scn.render.engine = 'CYCLES'
    print(f'cycles device -> {button.use_gpu(scn)}')
    scn.cycles.samples = int(button.RIG['samples'])
    scn.cycles.use_denoising = True
    scn.view_settings.view_transform = 'Standard'
    scn.render.film_transparent = True
    scn.render.image_settings.file_format = 'PNG'
    scn.render.image_settings.color_mode = 'RGBA'
    scn.render.resolution_x = scn.render.resolution_y = width
    scn.render.resolution_percentage = 100

    frames_dir = os.path.join(out_dir, 'frames')
    os.makedirs(frames_dir, exist_ok=True)

    for frame in range(FRAMES):
        # Frame 0 is the minimum, at the lower left. Verified rather than
        # assumed: the marker's world position is measured below, because a
        # contact sheet of thumbnails will not reliably tell 4:30 from 7:30 and
        # a reversed sweep animates beautifully while inverting every control.
        angle = -SWEEP * 0.5 + SWEEP * frame / (FRAMES - 1)
        rotor.rotation_euler = (0.0, 0.0, math.radians(-angle))
        scn.render.filepath = os.path.join(frames_dir, f'knob_{frame:03d}.png')
        bpy.ops.render.render(write_still=True)

    for frame, expect in ((0, -SWEEP * 0.5), (FRAMES // 2, 0.0), (FRAMES - 1, SWEEP * 0.5)):
        rotor.rotation_euler = (0.0, 0.0, math.radians(
            -(-SWEEP * 0.5 + SWEEP * frame / (FRAMES - 1))))
        bpy.context.view_layer.update()
        tip = rotor.matrix_world @ mathutils.Vector(
            (0.0, KNOB['diameter'] * 0.5 * MM * 0.9, 0.0))
        print(f'CHECK frame {frame:3d}  marker at '
              f'{math.degrees(math.atan2(tip.x, tip.y)):+7.1f} deg, expected {expect:+7.1f}')

    print(f'FRAMES {FRAMES} at {width}px in {frames_dir}')


if __name__ == '__main__':
    main()
