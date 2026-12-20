"""The faceplate: the sheet every other part stands in.

    blender --background --factory-startup --python tools/blender/panel.py \
        -- <out.png> [width=2400] [key=value ...]

Until now the panel was a proxy — a plate under one part, present so a contact
shadow had somewhere to land, and held out of every image that shipped. This
renders it as the surface it is: 474 x 184 mm of painted steel, punched, lit by
the same rig as the parts, with the cut edge round each opening shading itself
rather than being drawn as a line.

**Punched for buttons only, and that is a decision rather than an omission.** A
cap stands 2.4 mm proud of a 1.6 mm sheet and clears its opening by 0.14 mm, so
what the eye reads round a Nord button is the panel's own cut edge — a hairline
of shadow and a chamfer catching the key. A knob and a lamp cover their holes
completely: the knob's skirt sits over the bushing, the lens fills its lens
hole, and both ship as sprites that carry their own contact shadow. A hole
nothing can see is geometry that only costs render time, and a hole guessed at
the wrong diameter is worse than none, since nothing in this project has ever
measured a bushing.

**The rig is scaled, not rebuilt.** The parts were lit by a softbox 100 mm wide
at 160 mm over a 24 mm part, which is a large source seen from the surface;
dropped unchanged over a plate twenty times wider it becomes a spot in the
middle. So the key and the fill are moved and grown by the same factor — same
direction, same angular size seen from the panel, same light — while the sun
needs nothing, being directional already. Whether that worked is not argued
here: tools/panel_check.py reads the rendered plate and says.

Positions come from tools/blender/panel_openings.json, which gen_layout.py
writes from the manual's vector artwork. Sizes in it are measured on hardware,
never read off the page — see that tool's docstring for why the page cannot be
trusted for a dimension.

**Placement discipline, ruled 2026-08-19.** Three rules, and this file has
broken the first two often enough to have them written down.

1. **Apply rotation and scale before anything measures.** `settle()` does it,
   on an explicit selection — `transform_apply` works on whatever is selected
   and reports success on the wrong object otherwise.
2. **Read a bound box; never step by a constant.** `top_of()` and `stack_on()`
   take every corner through the world matrix. A guessed Z buried the
   silkscreen inside the bands, and then buried the section names inside the
   tabs — twice, with a number that looked right both times.
3. **The grid is the composer's, not this file's.** Controls never enter this
   scene: `compose_panel.py` divides each band among its columns and hands the
   table over, and Blender only cuts the sheet those coordinates describe. A
   grid computed here would be a second opinion about a settled thing.
"""

import importlib.util
import json
import math
import os
import pathlib
import sys

import bpy
from mathutils import Vector

HERE = os.path.dirname(os.path.abspath(__file__))
spec = importlib.util.spec_from_file_location('button', os.path.join(HERE, 'button.py'))
button = importlib.util.module_from_spec(spec)
spec.loader.exec_module(button)

MM = button.MM
OPENINGS = os.path.join(HERE, 'panel_openings.json')

# The face `tools/compose_panel.py` reserves every legend's width with. A
# different face here would draw glyphs the packer never made room for.
FACE = 'C:/Windows/Fonts/ARIALN.TTF'
FACE_BOLD = 'C:/Windows/Fonts/ARIALNB.TTF'

# The two numbers on this page that are not measured, and both are flagged
# rather than buried. No press photograph resolves either: screen-print ink is
# somewhere in 8 to 30 microns thick, and a 2.9 mm legend on a 2.5 px/mm frame
# has strokes under a pixel, so its own tone reads as a blend with the panel
# beneath. They are here to be settled by the variation set — the question a
# render can answer is whether they change anything at panel resolution.
RELIEF = 20e-6              # metres of ink standing proud
BAND_PROUD = 0.4e-3         # metres a grey section stands over the red body

# **Nord's red, and it is the composer's.** `tools/compose_panel.py` carries the
# measured direction and the chosen level in one place; converting it here in
# sRGB would be a second answer for one colour. Linear, because an albedo is.
# **Level raised to the physical ceiling for a red paint, 2026-08-19.** The
# direction is measured — `panel_check.py` reads chroma 1.000 0.016 0.029 off
# four frames — and only the level was ever chosen by eye. Swept in the live
# Blender against a plate in the same frame, which is the statistic the sheet
# is judged by, at 1.0, 1.3, 1.6, 2.0 and 2.4 times the old level:
#
#     k     body / plate        albedo of the red channel
#     1.00  2.17 / 0.35 / 0.38   0.451
#     1.55  2.66 / 0.40 / 0.44   0.699
#     2.00  2.97 / 0.43 / 0.49   0.902
#     2.40  3.12 / 0.46 / 0.51   1.082
#     hardware 3.24 / 0.36 / 0.47
#
# Red keeps climbing toward the target and green climbs past it, so no level
# satisfies all three — the same disagreement `PANEL_SPEC` ran into, and for
# the same reason: the photographs' *level* is not a measurement. What decides
# it instead is physics. A bright red paint's red channel does not exceed about
# 0.7, so 1.55 is the ceiling; it halves the red's error and keeps green and
# blue within 0.04. Past it the paint is returning more light than falls on it.
# Re-solved with the plate at the corrected exposure. The red channel barely
# moved — 215 rendered against 213 photographed — and the two dark channels came
# down, which is the same story as the plate: the old numbers carried the rig's
# 2.1x under-exposure inside them.
BODY = (0.6841, 0.0060, 0.0132, 1.0)
# The section tabs' plastic. Same source as BODY: the composer's measured
# direction with a level chosen by eye, converted to linear once here.
PALE = (0.3800, 0.4100, 0.4500, 1.0)
# The rule's ink, and the two numbers its top edge is broken at. All three come
# from `compose_panel.py`, which is where the panel's measurements live.
RULE_INK = (0.3200, 0.3600, 0.4000, 1.0)
INK_DARK = (0.0120, 0.0135, 0.0150, 1.0)     # what a name on a pale tab is
BOX_TITLE_TOP_MM = 1.5
LEGEND_MM = 4.5

# Swept at 320 px over the whole sheet, 0.0 to 0.50, measured as the body's
# ratio to its own plate. See the note beside the paint call.
# 0.02, following the parts. It was 0.10, itself already down from 0.50 because
# a dielectric's white specular lands entirely in the two channels a red paint
# has none of. The same argument applies to the slate plate against its own dark
# channels, and one instrument has one specular.
PANEL_SPEC = 0.02
# **Measured direction, chosen level.** `tools/panel_check.py` reads the screen
# ink off the four Stage 4 photographs at 0.849 / 0.939 / 1.000 — a *cool*
# white, blue highest. What stood here was 0.75 0.75 0.74, warm, which is the
# opposite and was never measured. The level is unchanged and still unmeasured:
# a ratio inside one surface survives an exposure and a ratio between two does
# not, which is the same limit the body and the pale hit.
INK = (0.689, 0.762, 0.811, 1.0)

THICKNESS = 1.6 * MM        # button.py's punched_panel, the sheet it models
CLEARANCE = 0.14 * MM       # RIG['clear'], the gap a cap has in its opening
LIP = 0.12 * MM             # the rolled-over break a press leaves on a cut edge

# How finely the sheet is divided before it is punched. Smaller than the
# smallest opening is the requirement — see plate() for what happens otherwise —
# and 6 mm against a 13 mm cap leaves every seam inside one cell while keeping
# the plate to a few thousand quads.
CELL = 6.0 * MM

# **What gets a hole, and what is still waiting on a measurement.** A cap stands
# proud of its opening and what the eye reads round it is the sheet's own cut
# edge, so anything that sits *in* the sheet is punched: the buttons, the arrow
# rockers, which are caps by another name, and the two display windows and the
# LED ladders, which are apertures the composer states the size of.
#
# **The fader slot is cut now, and it is the one line that wall took.**
# `tools/fader_check.py` read it off four faders over two Stage 4 photographs,
# in units of the cap beside them: 4.5 mm across and 70.5 long, against the
# 9.0 x 62.0 that was a guess. The opening is the *slot* and not the knob —
# `compose_panel.py` emits the cut and clears the knob separately — so what is
# punched here is 4.5 mm wide, which is why the number had to exist first: a
# hole at the knob's width would have been a 16.6 mm gash.
CUT = ('button', 'rocker', 'display', 'ladder', 'fader')

# The panel's grain against the cap's, from tools/grain_check.py: median 2.1
# over eight photographs, and the quartiles are 0.9 .. 3.7, which is wide enough
# to say plainly. Painted steel and moulded plastic are not the same surface, so
# the panel had no business inheriting the cap's figure — but the measurement
# that replaces it is a weak one, and a later frame set could move it.
GRAIN_VS_CAP = 2.1


def load():
    with open(OPENINGS, encoding='utf-8') as handle:
        return json.load(handle)


def plate(width, height):
    """The sheet, with its top face at z = 0.

    Every part in this project is modelled standing on z = 0, so the panel's
    top is the origin plane and the sheet hangs below it. Anything else means
    every future part carries an offset that has to be remembered.

    **A grid, not a box, and the reason is that Blender has no face with a hole
    in it.** Punch 33 openings out of a single rectangle and the boolean returns
    a keyhole polygon: one 743-vertex face whose boundary walks into each
    opening and back out along a seam. Its *area* is right — 76 792 mm², the
    plate less its openings, exactly — so every check on the geometry passes.
    But nothing tessellates it back: Cycles fills the openings, and so does the
    Triangulate modifier at either quality, which puts the area back up to
    84 459. Three renders came back with the openings drawn as thin outlines on
    an unbroken sheet and a hand-sized black wedge over the Piano section, and
    the geometry was never what was wrong.

    Cells smaller than an opening mean the boolean cuts a handful of quads
    apiece and no seam is ever longer than one cell. The area then comes back
    exact after triangulation rather than before it.
    """
    cells_x = max(1, int(round(width / CELL)))
    cells_y = max(1, int(round(height / CELL)))

    bpy.ops.mesh.primitive_grid_add(x_subdivisions=cells_x,
                                    y_subdivisions=cells_y, size=1.0)
    sheet = bpy.context.active_object
    sheet.name = 'faceplate'
    sheet.scale = (width, height, 1.0)
    bpy.ops.object.transform_apply(scale=True)

    thickness = sheet.modifiers.new('sheet', 'SOLIDIFY')
    thickness.thickness = THICKNESS
    thickness.offset = -1.0                      # downward, top face stays at 0
    bpy.ops.object.modifier_apply(modifier='sheet')

    return sheet


def cutters(items, width, height):
    """The openings, as one solid each.

    They were joined into a single cutter first, for the obvious reason that
    one difference beats thirty-three. Two of the thirty-three came back cut
    through the top face and not the bottom — a 0.8 mm tray, which from
    straight above is a rectangle of panel exactly the colour of panel. Neither
    was near anything: closest neighbours at 1.8 and 8.6 mm, nothing
    overlapping, nothing coplanar, and both failed the same way when punched
    alone. Splitting into 33 separate booleans changed nothing, which is what
    ruled out the operand and left the solver.

    `EXACT` is the wrong one here. Blender 5.2 ships `MANIFOLD`, which is for
    closed solids meeting closed solids — which is what these are — and it
    takes all 33 through with the top and bottom faces landing on the punch
    list's area to the square millimetre. `FLOAT` removes 152 mm² too much.
    """
    made = []

    for item in items:
        if item['kind'] not in CUT:
            continue

        w = item['w'] * MM + 2.0 * CLEARANCE
        h = item['h'] * MM + 2.0 * CLEARANCE

        # The opening's corner is the part's radius plus the clearance, for the
        # reason punched_panel states: a filleted block in a square-cornered
        # hole has the asked-for gap along the straights and several times that
        # in the corners, and the corners are where the eye checks the fit.
        hole = button.switch_body(
            'hole', (w, h, THICKNESS * 4.0),
            roll=0.01 * MM, corner=button.CORNER + CLEARANCE)

        # Dropped a full sheet below the plate, not half of one. switch_body
        # builds its solid *standing on* z = 0 rather than centred on it, so a
        # cutter placed at the sheet's mid-plane reaches from there upwards and
        # takes only the top half: the openings came out as 0.8 mm trays with
        # an intact floor, which from straight above is a rectangle of panel
        # exactly the colour of the panel. Top face 76 792 mm² and bottom face
        # 87 433 is what said so — the render could not.
        hole.location = (item['x'] * MM - width * 0.5,
                         height * 0.5 - item['y'] * MM,
                         -THICKNESS * 3.0)

        # Its corner bevel is applied here, before anything is joined. A join
        # keeps only the *active* object's modifier stack and then evaluates it
        # over all the merged geometry, so thirty-three holes went into the
        # boolean as one plain block with one hole's bevel smeared across it —
        # and what came out was not a punched sheet but a torn one. Nothing in
        # the run said so; the render did.
        bpy.context.view_layer.objects.active = hole
        bpy.ops.object.select_all(action='DESELECT')
        hole.select_set(True)
        for modifier in list(hole.modifiers):
            bpy.ops.object.modifier_apply(modifier=modifier.name)

        made.append(hole)

    return made


def punch(sheet, holes):
    bpy.context.view_layer.objects.active = sheet
    bpy.ops.object.select_all(action='DESELECT')
    sheet.select_set(True)

    for index, hole in enumerate(holes):
        difference = sheet.modifiers.new(f'punch{index}', 'BOOLEAN')
        difference.operation = 'DIFFERENCE'
        difference.object = hole
        difference.solver = 'MANIFOLD'
        bpy.ops.object.modifier_apply(modifier=difference.name)

    for hole in holes:
        bpy.data.objects.remove(hole, do_unlink=True)

    # Triangulated here, applied, before anything else touches the mesh — and
    # the order is the whole fix rather than a tidiness.
    #
    # Blender has no face with holes in it. What the boolean returns for a
    # pierced sheet is a keyhole n-gon: one 743-vertex polygon whose boundary
    # walks into each opening and back out along the same seam. That is a legal
    # face and it tessellates correctly on its own. Bevel it first, though, and
    # the seams get widened into geometry, the polygon stops being planar at its
    # own boundary, and the fill closes across the openings: the render came
    # back with every opening drawn as an outline on a sheet with no holes in
    # it, and one hand-sized black wedge where the fan folded over itself.
    #
    # Triangulate first and the openings are real holes before the bevel exists.
    triangles = sheet.modifiers.new('faces', 'TRIANGULATE')
    triangles.ngon_method = 'BEAUTY'
    bpy.ops.object.modifier_apply(modifier='faces')

    # The hairline break on the cut edge: sheet steel comes off a press with a
    # rolled lip, and left razor sharp the opening reads as a hole in card. The
    # angle limit picks the hole walls and nothing else — the sheet's own top is
    # flat, so its interior edges are at zero.
    lip = sheet.modifiers.new('lip', 'BEVEL')
    lip.width = LIP
    lip.segments = 3
    lip.limit_method = 'ANGLE'
    lip.angle_limit = math.radians(50)


def bands(items, width, height):
    """The grey sections, standing on the red body.

    **The sheet is the body and the bands are plates on it**, which is the
    arrangement the user ruled on 2026-08-18 against the v26 brief: a red body
    carrying grey sections. Rendering one flat steel sheet loses that
    completely — the panel comes back uniform and every band boundary the
    layout is built around disappears.

    They stand 0.4 mm proud, which is not measured: no photograph resolves the
    step between a Nord's body and one of its plates, and what the height buys
    at panel scale is the shadow along the plate's upper edge that
    `compose_panel.py` draws by hand as `SEAM` and `CATCH`. Here the light does
    it.

    **A grid, not a cube, for the same reason the sheet is** — a plain cube
    punched with MANIFOLD came back torn, about a third of the openings as
    triangles and wedges, on both cutter depths tried. The failure was never
    the plate's 0.4 mm: it was tessellation, exactly the keyhole-polygon class
    `plate()` documents. Grid-subdivided at the sheet's own CELL, all 21 of
    PIANO's openings punch clean — top and bottom faces exact to 0.16 mm²,
    measured in the live session on 2026-08-19 before this was written.

    Unpainted here: a boolean copies the cutter's (empty) material slots onto
    its target, so painting before the punch is how the sheet once rendered in
    Blender's default grey. `punch_bands()` paints after, like main() does.
    """
    if not items:
        return []

    made = []
    for entry in items:
        w, h = entry['w'] * MM, entry['h'] * MM
        cells_x = max(1, int(round(w / CELL)))
        cells_y = max(1, int(round(h / CELL)))
        bpy.ops.object.select_all(action='DESELECT')
        bpy.ops.mesh.primitive_grid_add(x_subdivisions=cells_x,
                                        y_subdivisions=cells_y, size=1.0)
        obj = bpy.context.active_object
        obj.name = f'band_{entry["id"]}'
        obj.scale = (w, h, 1.0)
        bpy.ops.object.transform_apply(scale=True)

        thickness = obj.modifiers.new('sheet', 'SOLIDIFY')
        thickness.thickness = BAND_PROUD
        thickness.offset = -1.0                  # downward, top face stays at 0
        bpy.ops.object.modifier_apply(modifier='sheet')

        # Applied before the punch, so the area a band is checked against is
        # the post-bevel one; the lip punch() adds later skips these facets,
        # whose neighbours meet at ~30 degrees against its 50-degree limit.
        bevel = obj.modifiers.new('edge', 'BEVEL')
        bevel.width = 0.6 * MM
        bevel.segments = 3
        bevel.limit_method = 'ANGLE'
        bpy.ops.object.modifier_apply(modifier=bevel.name)

        # Local top face is z = 0 (grid plane), so the world top lands at
        # BAND_PROUD and the underside sits on the sheet.
        obj.location = (-width * 0.5 + entry['x'] * MM + w * 0.5,
                        height * 0.5 - entry['y'] * MM - h * 0.5,
                        BAND_PROUD)
        made.append((obj, entry))
    return made


def punch_bands(band_objs, openings, width, height):
    """Every opening under a band is cut through the band too.

    Found 2026-08-19 by looking at the sheet in the open Blender and counting
    holes that were not there: `punch` cut all 75 openings into the body, and
    `bands` then covered every one with an unbroken plate — a part blitted over
    the result sat on solid metal, no recess, no dark surround, which is part
    of why the caps read as stickers rather than as parts.

    Same discipline as check(): top *and* bottom face area against the punch
    list, per band, or the cut proves nothing — a torn plate and a covered one
    both look plausible from above.
    """
    for obj, entry in band_objs:
        mine = [item for item in openings
                if item['kind'] in CUT
                and entry['x'] <= item['x'] <= entry['x'] + entry['w']
                and entry['y'] <= item['y'] <= entry['y'] + entry['h']]

        before = sum(p.area for p in obj.data.polygons
                     if p.center.z > -1e-6 and p.normal.z > 0.9)

        punch(obj, cutters(mine, width, height))

        cut = sum((item['w'] * MM + 2.0 * CLEARANCE)
                  * (item['h'] * MM + 2.0 * CLEARANCE) for item in mine)
        want = before - cut
        top = sum(p.area for p in obj.data.polygons
                  if p.center.z > -1e-6 and p.normal.z > 0.9)
        bottom = sum(p.area for p in obj.data.polygons
                     if p.center.z < -BAND_PROUD + 1e-6 and p.normal.z < -0.9)
        for name, got in (('top', top), ('bottom', bottom)):
            if abs(got - want) > 1e-6:
                raise SystemExit(
                    f'band {entry["id"]}: the {name} face measures '
                    f'{got * 1e6:.0f} mm2 where its punch list wants '
                    f'{want * 1e6:.0f} — '
                    f'{abs(got - want) / max(cut, 1e-12) * 100:.0f}% of the '
                    'openings did not go through')

        paint(obj, button.matte('band', button.PLATE, 0.62, sheen=0.0))
        print(f'band {entry["id"]}: punched {len(mine)} openings, '
              f'{want * 1e6:.0f} mm2 of plate left')


def settle(objects):
    """Apply rotation and scale on *objects* before anything measures them.

    **A distance taken off an unapplied transform is a distance in the wrong
    space.** The silkscreen scales every glyph object to the ink rectangle the
    packer reserved and never applies it, so `dimensions` reports the scaled
    size while a modifier, a boolean or a second script reading the mesh sees
    the unscaled one — and the two disagree by exactly the factor nobody
    remembered to apply.

    `transform_apply` works on the **selection**, which is the trap this
    repository has already paid for once: called with the wrong thing selected
    it applies to the wrong object and reports success. The selection is set
    here explicitly and restored afterwards.
    """
    # **A 2D curve refuses the operator**, and it aborts the whole call rather
    # than skipping: `Rotation/Location cannot apply to a 2D curve`. The
    # silkscreen is exactly that — filled 2D splines — so it is left out. It
    # has no rotation and its scale was applied glyph by glyph before the join,
    # which is why `stack_on` can still read its box.
    def settleable(obj):
        if obj is None or obj.type not in ('MESH', 'CURVE', 'FONT'):
            return False
        return not (obj.type == 'CURVE' and obj.data.dimensions == '2D')

    objects = [o for o in objects if settleable(o)]
    if not objects:
        return []
    was = [o for o in bpy.context.view_layer.objects if o.select_get()]
    active = bpy.context.view_layer.objects.active
    for obj in bpy.context.view_layer.objects:
        obj.select_set(False)
    for obj in objects:
        obj.select_set(True)
    bpy.context.view_layer.objects.active = objects[0]
    bpy.ops.object.transform_apply(location=False, rotation=True, scale=True)
    for obj in bpy.context.view_layer.objects:
        obj.select_set(False)
    for obj in was:
        obj.select_set(True)
    bpy.context.view_layer.objects.active = active
    return objects


def top_of(obj):
    """The highest point of *obj* in world space, from its own bound box.

    **Do not guess a Z.** This file has buried a layer twice by arithmetic on
    constants: the silkscreen left at z = 0 went inside the bands when the
    bands became plates, and then the section names left at the bands' height
    went inside the tabs when the tabs arrived. Both times the number looked
    right — `BAND_PROUD`, then `BAND_PROUD * 1.3` — and both times the object
    it had to clear was thicker than the constant said.

    A bound box cannot be wrong about that. It is in the object's local space,
    so each corner goes through the world matrix before the maximum is taken;
    reading `location.z + dimensions.z * 0.5` instead assumes the origin is
    centred, which is true of a cube and not of a joined curve.
    """
    return max((obj.matrix_world @ Vector(corner)).z for corner in obj.bound_box)


def stack_on(obj, target, clearance=0.0):
    """Put *obj*'s base exactly on *target*'s top face.

    Both are settled first: a bound box read through an unapplied scale is the
    right shape in the wrong units.
    """
    settle([obj, target])
    base = min((obj.matrix_world @ Vector(corner)).z for corner in obj.bound_box)
    obj.location.z += top_of(target) + clearance - base
    return obj.location.z


def tabs(items, width, height):
    """The pale plates the section names ride on.

    Six photographs over four instruments set a Nord's section name in a small
    light plate at the band's top left rather than printing it on the metal —
    `ns4_piano.jpg`, `NP6_piano1.jpg`, `ne7_pianocrop.jpg`, the two Stage 3
    frames and `stage4_piano.webp`. Printed bare it reads as a caption over a
    picture; on its own tab it reads as a label the instrument carries.

    Standing on the band rather than on the body, so its own proud is measured
    from there: the same 0.4 mm the bands take, which is what gives the tab an
    edge under this rig instead of a colour change.
    """
    if not items:
        return []
    made = []
    for entry in items:
        w, h = entry['w'] * MM, entry['h'] * MM
        bpy.ops.mesh.primitive_cube_add(size=1.0)
        obj = bpy.context.active_object
        obj.name = f'tab_{entry["id"]}'
        obj.scale = (w, h, BAND_PROUD * 0.6)
        bpy.ops.object.transform_apply(scale=True)

        bevel = obj.modifiers.new('edge', 'BEVEL')
        bevel.width = 0.4 * MM
        bevel.segments = 3
        bevel.limit_method = 'ANGLE'
        bpy.ops.object.modifier_apply(modifier=bevel.name)

        obj.location = (-width * 0.5 + entry['x'] * MM + w * 0.5,
                        height * 0.5 - entry['y'] * MM - h * 0.5,
                        BAND_PROUD + BAND_PROUD * 0.3)
        obj.data.materials.append(
            button.matte('tab', PALE, 0.60, sheen=0.0))
        made.append(obj)
    return made


def rules(items, width, height, relief):
    """The thin light outline round a compound group.

    Printed ink, not geometry: `ns4_piano.jpg` and `NP6_piano1.jpg` draw it in
    the same white the legends are in, at the same relief, and the group's
    title crosses its top edge — so the frame is four bars with the top one cut
    where the legend sits, which is how the mockup draws it too.
    """
    if not items:
        return []
    made = []
    thickness = 0.30 * MM
    for entry in items:
        x0 = -width * 0.5 + entry['x'] * MM
        y0 = height * 0.5 - entry['y'] * MM
        w, h = entry['w'] * MM, entry['h'] * MM
        # the top edge is dropped to the title's own middle, as the mockup does
        top = y0 - (BOX_TITLE_TOP_MM + LEGEND_MM * 0.5) * MM
        bars = [(x0, top, w, thickness),                       # top
                (x0, y0 - h + thickness, w, thickness),        # bottom
                (x0, top, thickness, top - (y0 - h)),          # left
                (x0 + w - thickness, top, thickness, top - (y0 - h))]
        for i, (bx, by, bw, bh) in enumerate(bars):
            bpy.ops.mesh.primitive_cube_add(size=1.0)
            obj = bpy.context.active_object
            obj.name = f'rule_{entry["id"]}_{i}'
            obj.scale = (bw, bh, relief)
            bpy.ops.object.transform_apply(scale=True)
            obj.location = (bx + bw * 0.5, by - bh * 0.5,
                            BAND_PROUD + relief * 0.5)
            obj.data.materials.append(
                button.matte('rule', RULE_INK, 0.55, sheen=0.0))
            made.append(obj)
    return made


def silkscreen(width, height, relief, items=None, owner_tab=False, ground=None):
    """The legends, as ink standing on the panel.

    **From the composed table, not from the manual's artwork.** This used to
    import `panel_legends.svg`, which `extract_legends.py` lifts out of the
    Electro 6 manual — 474 x 184 mm of Clavia's own panel, on a project whose
    panel is composed in `tools/compose_panel.py` and is 978 x 458 with 305
    legends of its own. Printing the manual's words on this sheet would put
    another instrument's silkscreen on it.

    Each legend is set in the face the packer measured with and then **fitted
    to the ink rectangle the packer reserved for it**. That is the contract:
    every clearance on this panel was computed against that rectangle, so the
    glyphs are scaled into it rather than trusted to measure the same here.
    Letter spacing inside a tracked title lands where Blender puts it, which is
    the one thing that differs from the mockup — the same trade the plugin's own
    painter makes, and for the same reason.

    `relief` is the one number here that is not measured. Screen-print ink on a
    panel is somewhere in 8 to 30 microns and no press photograph resolves it,
    so it is a parameter rather than a finding — and the render at panel
    resolution is what says whether it matters at all.
    """
    if not items:
        raise SystemExit('no silkscreen in panel_openings.json')

    made = []
    for entry in items:
        text = entry.get('text', '')
        on_tab = str(entry.get('owner') or '').endswith('.tab')
        if not text or on_tab != owner_tab:
            continue
        curve = bpy.data.curves.new(type='FONT', name='legend')
        curve.body = text
        curve.font = _face(bool(entry.get('bold')))
        curve.align_x = 'LEFT'
        curve.align_y = 'TOP'
        obj = bpy.data.objects.new('legend', curve)
        bpy.context.collection.objects.link(obj)
        made.append((obj, entry))

    # One update, then measure: a text object has no dimensions until the
    # depsgraph has evaluated its body.
    bpy.context.view_layer.update()

    for obj, entry in made:
        box = obj.dimensions
        want_w, want_h = entry['w'] * MM, entry['h'] * MM
        obj.scale = (want_w / max(box.x, 1e-9), want_h / max(box.y, 1e-9), 1.0)
        # The table's origin is the sheet's top left with y running down; the
        # sheet is centred on the origin with y running up.
        #
        # **And the ink sits on the plates, not under them.** The bands stand
        # 0.4 mm proud of the body and the silkscreen is printed on *them*, so
        # leaving it at z = 0 buries every legend — which is what the first
        # render with bands showed, the panel coming back with its words inside
        # the metal.
        # x and y from the table; z is settled after the join, against the
        # object this ink actually sits on — see `stack_on`. Guessing it from
        # `BAND_PROUD` buried the legends twice.
        obj.location = (-width * 0.5 + entry['x'] * MM,
                        height * 0.5 - entry['y'] * MM, 0.0)

    if not made:
        return None            # a pass with nothing in it, which the tab pass
                               # hits on a panel that has no tabs yet
    # **Deselect first, or this pass joins the previous one.** `join()` merges
    # everything selected into the active object, and this function is called
    # twice — once for the panel's legends and once for the names on the section
    # tabs. Without clearing the selection the tab pass swallowed the panel's
    # silkscreen and imposed its own material on it, so **every legend on the
    # sheet was printed in `INK_DARK`**, the near-black meant for a name on a
    # pale tab. On a plate at 0.108 albedo that was merely wrong; after the plate
    # was re-solved to 0.055 it was letters at 34 sRGB on a plate at 80 — a
    # panel whose words read as shadows.
    #
    # Caught by looking at the sheet in the open Blender and asking the object
    # what material it had, which is the one question a headless render of the
    # same scene cannot be asked.
    bpy.ops.object.select_all(action='DESELECT')
    for obj, _ in made:
        obj.select_set(True)
    bpy.context.view_layer.objects.active = made[0][0]
    bpy.ops.object.convert(target='CURVE')
    bpy.ops.object.join()

    art = bpy.context.active_object
    # Distinct names, so a scene that holds both can be inspected and so the
    # second pass cannot be mistaken for the first.
    art.name = 'silkscreen_tabs' if owner_tab else 'silkscreen'

    # **Only a 2D curve is filled.** Left 3D, an extruded glyph is a ribbon
    # following its own outline — the letters have walls and no faces, and the
    # panel renders bare with the ink present, positioned and invisible. The
    # fill enum differs between the two modes, so the order matters.
    art.data.dimensions = '2D'
    art.data.fill_mode = 'BOTH'
    art.data.extrude = relief * 0.5

    art.data.materials.clear()
    # Dark on a tab, light on metal — the rule the mockup and the plugin both
    # follow, and the reason the tab exists at all is that a name on a pale
    # plate reads as a label rather than as a caption.
    art.data.materials.append(button.matte(
        'ink', INK_DARK if owner_tab else INK, 0.58, sheen=0.0))
    for spline in art.data.splines:
        spline.material_index = 0

    # **The ink's height is measured, not typed.** Whatever it is printed on —
    # the band's plate, or a section tab standing on that plate — `stack_on`
    # reads that object's own top face and puts the ink's base there.
    if ground is not None:
        stack_on(art, ground)
    return art


def _face(bold):
    """The face the packer reserved its widths with, loaded once."""
    path = FACE_BOLD if bold else FACE
    for font in bpy.data.fonts:
        if font.filepath == path:
            return font
    return bpy.data.fonts.load(path)


def check(sheet, items, width, height):
    """Both faces, by area, against what the punch list asks for.

    Every wrong result this file has produced looked plausible in a render and
    was decided by this arithmetic: openings filled by a tessellation still had
    the right top area, and openings cut half way through had the right top
    area and an untouched bottom. Top *and* bottom, or it says nothing.
    """
    plate_area = width * height
    openings = sum((item['w'] * MM + 2.0 * CLEARANCE)
                   * (item['h'] * MM + 2.0 * CLEARANCE)
                   for item in items if item['kind'] in CUT)

    faces = sheet.data.polygons
    top = sum(p.area for p in faces if p.center.z > -1e-6 and p.normal.z > 0.9)
    bottom = sum(p.area for p in faces
                 if p.center.z < -THICKNESS + 1e-6 and p.normal.z < -0.9)

    # A square millimetre, which is four orders below the thing being caught:
    # one opening that fails to go through is 322 mm2. Written in square metres
    # the first attempt at this asked for agreement to 0.001 mm2 and failed on
    # a sheet it had just measured as exact.
    want = plate_area - openings
    for name, got in (('top', top), ('bottom', bottom)):
        if abs(got - want) > 1e-6:
            raise SystemExit(
                f'the {name} face measures {got * 1e6:.0f} mm2 where the punch '
                f'list wants {want * 1e6:.0f} — '
                f'{abs(got - want) / max(openings, 1e-12) * 100:.0f}% of the '
                'openings did not go through')

    return want


def paint(sheet, material):
    """One slot, and every face pointing at it.

    A boolean copies the cutter's material slots onto the target, and a cutter
    has none — so the punched sheet comes back carrying an empty slot 0, every
    face still indexed to it, and a material appended afterwards lands in slot 1
    where nothing looks. The plate renders in Blender's default 0.8 grey, which
    is a plausible enough panel colour to survive a glance: it measured 167 167
    167, and what gave it away was being *neutral*, which the measured paint is
    not.
    """
    sheet.data.materials.clear()
    sheet.data.materials.append(material)

    for polygon in sheet.data.polygons:
        polygon.material_index = 0


def scaled_rig(factor):
    """The parts' rig, moved and grown to cover the plate.

    A source keeps its character if its angular size from the surface is
    unchanged, so distance and size scale together and radiance stays put —
    which for an area light means power scaling with its area. The sun is
    already directional and wants none of this; scaling it would only change
    the exposure.
    """
    button.light_rig()

    for obj in bpy.data.objects:
        if obj.type != 'LIGHT' or obj.data.type != 'AREA':
            continue
        obj.location = tuple(component * factor for component in obj.location)
        obj.data.size *= factor
        if obj.data.shape == 'RECTANGLE':
            obj.data.size_y *= factor
        obj.data.energy *= factor * factor


def camera(width, height):
    bpy.ops.object.camera_add()
    cam = bpy.context.active_object
    cam.location = (0.0, 0.0, width * 2.0)
    cam.rotation_euler = (0.0, 0.0, 0.0)
    cam.data.type = 'ORTHO'
    cam.data.ortho_scale = width
    # **Pinned to the horizontal, because the default fit is AUTO.** AUTO maps
    # `ortho_scale` onto the *larger* resolution axis, and every sheet before
    # 2026-08-19 was landscape, so scale-means-width held by accident. The
    # first portrait panel broke it: 633 mm framed onto 2736 px of height put
    # the whole sheet at 4.32 px/mm under a blit at 4.0 — silkscreen 8 % large
    # and drifting outward from the centre, parts covering none of it.
    cam.data.sensor_fit = 'HORIZONTAL'
    cam.data.clip_end = width * 4.0
    bpy.context.scene.camera = cam
    return cam


def main():
    argv = sys.argv[sys.argv.index('--') + 1:] if '--' in sys.argv else []
    out = os.path.abspath(argv[0] if argv else 'panel.png')

    pixels = 2400
    ink = 1
    relief = RELIEF

    for token in argv[1:]:
        name, sep, value = token.partition('=')
        if not sep:
            continue
        if name == 'width':
            pixels = int(value)
        elif name == 'ink':
            ink = int(value)
        elif name == 'relief':
            relief = float(value)
        elif name in button.RIG:
            button.RIG[name] = float(value)

    data = load()
    width_mm, height_mm = data['panel_mm']
    width, height = width_mm * MM, height_mm * MM

    button.clear()

    sheet = plate(width, height)
    punch(sheet, cutters(data['openings'], width, height))
    kept = check(sheet, data['openings'], width, height)
    print(f'punched {sum(1 for i in data["openings"] if i["kind"] in CUT)} '
          f'openings, {kept * 1e6:.0f} mm2 of sheet left')

    # Flat, and this is the opposite of what every part in this project wants.
    # A sheet's top is one face the size of the panel, which the boolean leaves
    # as a fan of triangles round each opening; smoothed, those triangles share
    # interpolated normals and the plate comes back with metre-long shading
    # wedges radiating from every hole. The only curvature on a punched sheet is
    # the 0.12 mm break on its cut edges, and the bevel carries that itself.
    sheet.data.shade_flat()

    # matte() reads the grain amplitude out of RIG, so the panel's own figure
    # goes in before the material is made and comes back out after — the part
    # scripts share this module-level rig and must not inherit a panel's grain.
    grain = button.RIG['grain']
    spec = button.RIG['spec']
    button.RIG['grain'] = grain * GRAIN_VS_CAP
    # **And its own specular, for the same reason.** At the parts' 0.50 the
    # sheet's red rendered washed toward brown: measured against its own plate
    # it gave 1.89 / 0.64 / 0.61 where `stage4_piano.webp` reads
    # 3.24 / 0.36 / 0.47 — about twice the green it should carry. A dielectric's
    # specular reflection is white, so on a near-monochromatic paint it lands
    # almost entirely in the two channels the paint has none of.
    #
    # The state document blamed the rig's fill. It was wrong and the sweep says
    # so: fill from 0.01 to 0.0, and world with it, moved the ratio from 1.89 to
    # 1.87. Specular from 0.50 to 0.0 moved it to 2.36 / 0.16 / 0.26.
    #
    # **Set by the green channel, and only by it.** The three targets disagree:
    # green lands at spec 0.10, blue at 0.20, and red is not reachable at all —
    # holding the plate's measured albedo, the body would need 1.01 to give
    # 3.24, which is a paint returning everything that falls on it. That is the
    # same failure `panel_check.py` records for the photographs' *level*, so the
    # red ratio is a number this frame cannot support and is not chased. Green
    # is the most reliable of the three: its spread over the four photographs is
    # 0.008, the tightest measured on the panel.
    button.RIG['spec'] = PANEL_SPEC
    # The sheet is the **body** now, and the bands are plates standing on it.
    paint(sheet, button.matte('panel', BODY, 0.58, sheen=0.0))
    button.RIG['grain'] = grain
    button.RIG['spec'] = spec

    # The openings are cut in the body first and through the bands after —
    # punch_bands() carries the story of the session where they stayed covered,
    # and the per-band area check that keeps them open.
    punch_bands(bands(data.get('panels'), width, height),
                data['openings'], width, height)
    tabs(data.get('tabs'), width, height)

    if ink:
        band_objs = [o for o in bpy.context.scene.objects
                     if o.name.startswith('band_')]
        tab_objs = [o for o in bpy.context.scene.objects
                    if o.name.startswith('tab_')]
        silkscreen(width, height, relief, data.get('silkscreen'),
                   ground=band_objs[0] if band_objs else None)
        silkscreen(width, height, relief, data.get('silkscreen'),
                   owner_tab=True, ground=tab_objs[0] if tab_objs else None)
        rules(data.get('rules'), width, height, relief)

    scaled_rig(width / button.BASE[0])
    camera(width, height)

    scene = bpy.context.scene
    scene.render.film_transparent = False
    scene.render.resolution_y = int(round(pixels * height / width))
    # The previous sheet's timestamp, so the sidecar can require that *this*
    # run wrote one. `exists()` is not enough: the old PNG exists too.
    before = pathlib.Path(out).stat().st_mtime if pathlib.Path(out).exists() else 0.0

    button.render(out, width=pixels, aspect=height / width)

    # **A sidecar naming the table this sheet was made from, written after the
    # image and never before it.** The aspect check in `sprite_check.py` cannot
    # see a change that keeps the panel's size — the section tabs and a reversed
    # list both arrived without moving a millimetre of the sheet, so a stale
    # render passed as current and drew the previous layout under correctly
    # placed parts. A digest of the table cannot miss that.
    #
    # It was written *before* the render for one version, which reopened the
    # same failure from the other end: a sheet takes twenty-five minutes, and
    # for all of them the sidecar claimed the previous PNG was current. Caught
    # on 2026-08-19 by `sprite_check` returning PASS while the render that would
    # have earned it was still running. A promise about a file is only true once
    # the file is there.
    import hashlib
    written = pathlib.Path(out)
    if written.exists() and written.stat().st_mtime > before:
        digest = hashlib.sha256(pathlib.Path(OPENINGS).read_bytes()).hexdigest()
        (pathlib.Path(out).with_suffix('.json')).write_text(
            json.dumps({'table': digest, 'pixels': pixels}, indent=2),
            encoding='utf-8')


if __name__ == '__main__':
    main()
