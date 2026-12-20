"""Build and render the panel's indicators as off/on sprites.

    blender --background --factory-startup --python tools/blender/led.py -- <out dir>

Not a filmstrip. Only rotation needs one — an indicator has two states and gets
two sprites, which the framework cross-fades where brightness is continuous.

The part is a **light pipe**, not a bare LED: Nord's own spares list them as PCB
mounted light pipes, part 20860. That decides the unlit state, which is the
single most common thing to get wrong here. An unlit pipe is a coloured
translucent rod that still catches room light — a dark red or amber bead with a
visible highlight. Rendered black it reads as a hole punched in the panel.

Measured off the photographs, over every frame that holds one:

    diameter    8-9 px against a cap calibrated in the same frame, so 3.2 mm
    green       lit 129 170  63     unlit  51  93  43
    yellow      lit 197 202  74     unlit 118 148  29

The red count is not quoted: 217 blobs came back and the chassis is red, so the
classifier was measuring paint as often as plastic. Its hue is taken from the
green and yellow ratios instead.

Emission is per unit area, so it does not transfer between controls and the
usual advice is far too high. Under a Standard view transform a 3 mm lens wants
about 1.5 — at 3 it pales, at 6 it is a white lamp and the hue, which is the
entire point of an indicator, is the first thing lost.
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

DIAMETER = 3.2 * MM
PROUD = 0.55 * MM         # how far the pipe stands out of the panel
DOME = 0.35 * MM          # its top is a shallow cap, not a disc
# 1.1, not the 1.5 the table gives. At 1.5 every lens clipped a channel at 255,
# which is the failure the table itself warns about arriving one step early:
# what goes first is the hue, and the hue is the entire point of an indicator.
# Rendered and measured rather than trusted.
EMISSION = 1.1

# Lit and unlit, straight off the measurement. The unlit value is not a darkened
# copy of the lit one — a diffusing lens scatters ambient light and desaturates,
# so it sits at a different hue as well as a different level.
TINTS = {
    'red':    ((0.50, 0.042, 0.036), (0.150, 0.025, 0.022)),
    'green':  ((0.19, 0.36, 0.045),  (0.048, 0.130, 0.032)),
    'yellow': ((0.47, 0.50, 0.058),  (0.190, 0.310, 0.020)),
}


def pipe(name):
    """A short round rod with a shallow domed top, standing proud of the panel."""
    radius = DIAMETER * 0.5
    steps, rings = 96, 10

    bm = bmesh.new()
    wall = [bm.verts.new((radius * math.cos(2 * math.pi * i / steps),
                          radius * math.sin(2 * math.pi * i / steps),
                          -PROUD)) for i in range(steps)]
    rim = [bm.verts.new((radius * math.cos(2 * math.pi * i / steps),
                         radius * math.sin(2 * math.pi * i / steps),
                         0.0)) for i in range(steps)]

    for i in range(steps):
        j = (i + 1) % steps
        bm.faces.new((wall[i], wall[j], rim[j], rim[i]))

    lower = rim
    for r in range(1, rings + 1):
        f = 1.0 - r / rings
        z = DOME * math.sqrt(max(1.0 - f * f, 0.0))
        upper = [bm.verts.new((radius * f * math.cos(2 * math.pi * i / steps),
                               radius * f * math.sin(2 * math.pi * i / steps),
                               z)) for i in range(steps)] if r < rings else None
        if upper is None:
            hub = bm.verts.new((0.0, 0.0, DOME))
            for i in range(steps):
                bm.faces.new((lower[i], lower[(i + 1) % steps], hub))
        else:
            for i in range(steps):
                j = (i + 1) % steps
                bm.faces.new((lower[i], lower[j], upper[j], upper[i]))
            lower = upper

    bm.faces.new(list(reversed(wall)))
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces[:])

    mesh = bpy.data.meshes.new(name)
    bm.to_mesh(mesh)
    bm.free()

    obj = bpy.data.objects.new(name, mesh)
    bpy.context.scene.collection.objects.link(obj)
    mesh.shade_smooth()
    return obj


def lens(name, colour, lit):
    """A diffusing lens: translucent, and emissive only when it is on."""
    mat = bpy.data.materials.new(name)
    mat.use_nodes = True
    nodes, links = mat.node_tree.nodes, mat.node_tree.links
    bsdf = nodes['Principled BSDF']

    bsdf.inputs['Base Color'].default_value = (*colour, 1.0)
    bsdf.inputs['Roughness'].default_value = 0.26
    bsdf.inputs['Metallic'].default_value = 0.0

    for key in ('Transmission Weight', 'Transmission'):
        if key in bsdf.inputs:
            bsdf.inputs[key].default_value = 0.35
    if 'IOR' in bsdf.inputs:
        bsdf.inputs['IOR'].default_value = 1.52

    if lit:
        bsdf.inputs['Emission Color'].default_value = (*colour, 1.0)
        bsdf.inputs['Emission Strength'].default_value = EMISSION

    return mat


def main():
    argv = sys.argv[sys.argv.index('--') + 1:] if '--' in sys.argv else []
    out_dir = os.path.abspath(argv[0] if argv else '.')
    os.makedirs(out_dir, exist_ok=True)

    width = 48            # 2x of the 24 px a 3.2 mm lens gets on the panel

    for colour, (on, off) in TINTS.items():
        for state, rgb, is_lit in (('on', on, True), ('off', off, False)):
            button.clear()
            obj = pipe('lens')
            obj.data.materials.append(lens('lens', rgb, is_lit))

            bpy.ops.mesh.primitive_plane_add(size=0.05)
            plate = bpy.context.active_object
            plate.name = 'plate'
            plate.location = (0.0, 0.0, -PROUD)
            plate.is_shadow_catcher = True
            plate.data.materials.append(
                button.matte('plate', (0.085, 0.095, 0.105, 1.0), 0.62, sheen=0.0))

            button.light_rig()

            scn = bpy.context.scene
            cam_data = bpy.data.cameras.new('cam')
            cam_data.type = 'ORTHO'
            cam_data.ortho_scale = DIAMETER * 1.55
            cam_data.clip_start = 0.0005
            cam = bpy.data.objects.new('cam', cam_data)
            scn.collection.objects.link(cam)
            cam.location = (0.0, 0.0, 0.08)
            scn.camera = cam

            scn.render.engine = 'CYCLES'
            print(f'cycles device -> {button.use_gpu(scn)}')
            scn.cycles.samples = 256
            scn.cycles.use_denoising = True
            scn.view_settings.view_transform = 'Standard'
            scn.render.film_transparent = True
            scn.render.image_settings.file_format = 'PNG'
            scn.render.image_settings.color_mode = 'RGBA'
            scn.render.resolution_x = scn.render.resolution_y = width
            scn.render.resolution_percentage = 100
            scn.render.filepath = os.path.join(out_dir, f'led_{colour}_{state}.png')
            bpy.ops.render.render(write_still=True)
            print(f'ASSET led_{colour}_{state}.png')


if __name__ == '__main__':
    main()
