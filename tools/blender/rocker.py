"""Build and render the rocker and the lens that lights on its face.

    blender --background --factory-startup --python tools/blender/rocker.py -- <out dir>

Ticket 19 made the rocker the panel's list selector: one portrait moulding
carrying three rows of two triangular lenses, one lit. Until this file it was
the only control class still *painted* — every other part on the panel is
rendered under the shared rig, and a flat rounded rectangle beside eleven
rendered ones is what the eye finds first at crop scale.

**Three sprites, not seven.** The lit position is a property of the program,
not of the moulding, so baking one sprite per lit row would be six renders of
the same part and a painter that has to know which of its children is on.
Instead the moulding renders once with all six lenses unlit, and a lit lens is
rendered as a **crop of the same frame** — Blender's render border, so the
sprite is a window onto the part rather than a second scene. The painter blits
the body, then overlays a lit mark on whichever opening is on. That is the
division `led.py` already uses and `ElectroLookAndFeel::drawLed` consumes.

Every dimension is `tools/rocker_check.py`'s, over five rockers in two
photographs:

    body        11.4 x 22.6 mm
    mark        2.91 x 4.91 mm, 0.256 and 0.432 of the body width
    gap         1.77 mm between the pair
    margin      2.02 mm from the moulding's edge to the first mark
    unlit lens  13.1x the moulding in linear light, chroma 1.000 0.962 0.808

**The lens is rendered on the part, not beside it.** Rendered alone on its own
small plate the unlit mark came back at 3.3x the moulding where the
photographs measure 13.1x, and the material was not the reason: a near-black
cap takes most of its brightness from reflection rather than from albedo, so
two separate renders light the two surfaces differently and the ratio between
them means nothing.
"""

import importlib.util
import math
import os
import sys

import bmesh
import bpy

HERE = os.path.dirname(os.path.abspath(__file__))
spec = importlib.util.spec_from_file_location('button', os.path.join(HERE, 'button.py'))
button = importlib.util.module_from_spec(spec)
spec.loader.exec_module(button)

MM = button.MM

BODY = (11.4 * MM, 22.6 * MM, 3.2 * MM)     # the same 3.2 mm of proud as a cap
MARK = (2.91 * MM, 4.91 * MM)
PROUD = 0.30 * MM         # how far a lens stands out of the moulding's face
CORNER = 0.80 * MM        # the cap's own corner radius, unchanged

# The moulding, and the lens on it. Both are readings rather than choices: the
# cap is `button.TINTS['black']` and the lens is the measured ratio against it,
# carried in linear light and given the photographs' own chroma.
CAP_BLACK = button.TINTS['black'][0]

# **Derived, not typed.** The first pass wrote the unlit lens out by hand at
# (0.084, 0.081, 0.068) and it rendered barely lighter than the moulding it
# sits in — the ratio is against the *cap's* albedo, 0.024, so 13.1x is 0.31
# and not 0.08. A number that is a measurement times a constant belongs in the
# arithmetic where both are visible.
UNLIT_RATIO = 13.1                          # tools/rocker_check.py, linear
UNLIT_CHROMA = (1.000, 0.962, 0.808)        # its measured direction
LENS_OFF = tuple(min(1.0, CAP_BLACK[i] * UNLIT_RATIO * UNLIT_CHROMA[i])
                 for i in range(3))
LENS_ON = (0.50, 0.042, 0.036)      # the red pipe's lit value, from led.py
EMISSION = 1.1                      # led.py's, measured rather than tabulated


def wedge(name, width, height, depth):
    """A triangular prism, apex pointing -X, standing `depth` proud of z=0.

    Flat-topped rather than domed. A round lens is a rod with a cap on it and
    reads as one; this mark is a window in a moulding — the photographs show a
    flat face with a bright edge where it meets the wall, which is a chamfer and
    not curvature.
    """
    hw, hh = width * 0.5, height * 0.5
    bm = bmesh.new()

    top = [bm.verts.new(p) for p in ((-hw, 0.0, depth),
                                     (hw, hh, depth),
                                     (hw, -hh, depth))]
    bottom = [bm.verts.new((v.co.x, v.co.y, 0.0)) for v in top]

    bm.faces.new(top)
    bm.faces.new(list(reversed(bottom)))
    for i in range(3):
        j = (i + 1) % 3
        bm.faces.new((bottom[i], bottom[j], top[j], top[i]))

    bmesh.ops.recalc_face_normals(bm, faces=bm.faces[:])
    # A small chamfer round the top, so the edge takes the key rather than
    # ending in a mathematically sharp line that renders as nothing at all.
    bmesh.ops.bevel(bm, geom=bm.verts[:] + bm.edges[:], offset=depth * 0.35,
                    segments=2, affect='EDGES')

    mesh = bpy.data.meshes.new(name)
    bm.to_mesh(mesh)
    bm.free()

    obj = bpy.data.objects.new(name, mesh)
    bpy.context.scene.collection.objects.link(obj)
    return obj


def lens_material(name, colour, lit):
    """The same translucent recipe `led.py` uses, and for the same reason: an
    unlit lens is a coloured window that still catches room light, not a hole."""
    mat = bpy.data.materials.new(name)
    mat.use_nodes = True
    bsdf = mat.node_tree.nodes['Principled BSDF']
    bsdf.inputs['Base Color'].default_value = (*colour, 1.0)
    bsdf.inputs['Roughness'].default_value = 0.26
    bsdf.inputs['Metallic'].default_value = 0.0
    # **Transmission only when it is lit.** An unlit window with 35 % of its
    # light passing through renders at 2.5x the moulding where the photographs
    # put it at 13.1 — the transmitted share leaves through the back of a part
    # that is sitting on an opaque cap, so it is simply lost. Lit, the light
    # comes from inside and transmission is what makes the lens read as a lens.
    if lit:
        for key in ('Transmission Weight', 'Transmission'):
            if key in bsdf.inputs:
                bsdf.inputs[key].default_value = 0.35
    if 'IOR' in bsdf.inputs:
        bsdf.inputs['IOR'].default_value = 1.52
    if lit:
        bsdf.inputs['Emission Color'].default_value = (*colour, 1.0)
        bsdf.inputs['Emission Strength'].default_value = EMISSION
    return mat


def mark_centres():
    """Where the six lenses sit on the face, from the composer's own fractions.

    Three rows at 0.335 of the body height, two marks a row at 0.256 wide with
    0.178 of the width from each edge — `tools/rocker_check.py`, five rockers.
    """
    pitch = 0.335 * BODY[1]
    dx = BODY[0] * 0.5 - 0.178 * BODY[0] - MARK[0] * 0.5
    return [(sx * dx, (row - 1) * pitch, 'l' if sx < 0 else 'r')
            for row in range(3) for sx in (-1.0, 1.0)]


def build_part(lit_side=None):
    """The moulding with its six lenses, and at most one of them switched on.

    **Not `button.build`.** That function sweeps a raised pad into the block's
    deck, and a rocker has no pad: its face is where the lenses go, so a
    plateau would put every mark on a step. Setting `PLATEAU` to the block's
    own size does not suppress it — the pad is swept whatever its size, and the
    first render came back a stadium, a fully rounded pill inside a sharp
    rectangle. The block is built directly instead; `switch_body` lifts a pad
    only for an object named `button`.

    **The lenses are on the part, not rendered beside it.** A mark rendered
    alone on its own small plate came back at 3.3x the moulding where the
    photographs measure 13.1, and the gap is not the material: a near-black cap
    takes most of its brightness from reflection rather than from albedo, so
    two separate renders light the two surfaces differently and the ratio
    between them means nothing. One frame, which is the rule the measuring tool
    follows for the same reason.
    """
    button.clear()
    button.BASE = BODY
    button.RIG['opening'] = 1

    base = button.switch_body('rocker', BODY, button.RIG['roll'] * MM, CORNER)
    bpy.context.view_layer.objects.active = base
    base.select_set(True)
    try:
        bpy.ops.object.shade_auto_smooth(angle=math.radians(38.0))
    except (AttributeError, RuntimeError):
        base.data.shade_smooth()
    base.data.materials.append(
        button.matte('rocker', CAP_BLACK, button.TINTS['black'][1],
                     sheen=button.RIG['sheen']))

    top = max(corner[2] for corner in base.bound_box)
    marks = []
    for index, (x, y, side) in enumerate(mark_centres()):
        # the lit one is the middle row's, on the side asked for: a mark in the
        # middle of the face is the one whose surroundings are all moulding
        lit = lit_side == side and index in (2, 3)
        obj = wedge(f'mark{index}', MARK[0], MARK[1], PROUD)
        if side == 'r':
            obj.scale = (-1.0, 1.0, 1.0)
        obj.location = (x, y, top)
        obj.data.materials.append(
            lens_material(f'lens{index}', LENS_ON if lit else LENS_OFF, lit))
        marks.append((obj, x, y, side, lit))

    plate = button.punched_panel(button.RIG['clear'] * MM)
    plate.is_shadow_catcher = bool(button.RIG['catcher'])

    button.light_rig()
    button.camera()
    return base, marks


def render_body(out_dir, width, height):
    """The part as it sits with nothing selected: six unlit lenses."""
    build_part()
    scn = bpy.context.scene
    scn.render.resolution_x = width
    scn.render.resolution_y = height
    path = os.path.join(out_dir, 'rocker_black.png')
    button.render(path, width=width)
    return path


def render_lit(out_dir, side, width, height):
    """One lit lens, cropped out of a render of the whole part.

    Blender's render border does the cropping, so the sprite is a window onto
    the same frame rather than a second scene: the lens is lit by the room the
    moulding is lit by, and the moulding's own bounce lands under it. Cropping
    afterwards would need an image library Blender does not ship.
    """
    _, marks = build_part(lit_side=side)
    lit = [m for m in marks if m[4]][0]
    _, x, y, _, _ = lit

    scn = bpy.context.scene
    scn.render.resolution_x = width
    scn.render.resolution_y = height

    # The camera frames the part; the border is stated as a fraction of that
    # frame, so the box is worked in millimetres and divided by what the camera
    # covers rather than by the part.
    # **`ortho_scale` is the frame's *longer* side, not its width.** This part
    # is portrait — 106 x 210 px — so reading the scale as the width divided
    # every offset by twice what it should have been and the first crops came
    # back 18 px of a 46 px mark, clipped through the middle.
    scale = scn.camera.data.ortho_scale
    if height >= width:
        span_y, span_x = scale, scale * width / height
    else:
        span_x, span_y = scale, scale * height / width
    half = MARK[1] * 0.5

    scn.render.use_border = True
    scn.render.use_crop_to_border = True
    scn.render.border_min_x = 0.5 + (x - half) / span_x
    scn.render.border_max_x = 0.5 + (x + half) / span_x
    # Blender's Y runs up the frame and the part's does too, but the sprite is
    # written top-down: the border is symmetric about the mark, so only the
    # sign of the offset matters and it is taken from the camera's axis.
    scn.render.border_min_y = 0.5 - (y + half) / span_y
    scn.render.border_max_y = 0.5 - (y - half) / span_y

    path = os.path.join(out_dir, f'mark_{side}_on.png')
    scn.render.filepath = path
    bpy.ops.render.render(write_still=True)
    scn.render.use_border = False
    return path


def main():
    argv = sys.argv[sys.argv.index('--') + 1:] if '--' in sys.argv else []
    out_dir = os.path.abspath(argv[0] if argv else '.')
    os.makedirs(out_dir, exist_ok=True)

    # 2x of what the panel draws, like every other asset: 9.33 px/mm, the scale
    # the 24 mm cap's 224 px sprite already sets.
    px_per_mm = 224.0 / 24.0
    body_w = int(round(BODY[0] / MM * px_per_mm))
    body_h = int(round(BODY[1] / MM * px_per_mm))
    print('ASSET', render_body(out_dir, body_w, body_h))
    for side in ('l', 'r'):
        print('ASSET', render_lit(out_dir, side, body_w, body_h))


if __name__ == '__main__':
    main()
