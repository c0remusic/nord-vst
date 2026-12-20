"""Build and render a Nord button as a plugin GUI asset.

    blender --background --factory-startup --python tools/blender/button.py -- <out.png> [tint]

Painting the part by hand got a clean drawing and not a photograph: continuous
curvature, grazing-angle reflection, the panel's colour bouncing back into the
moulding and a contact shadow with a real penumbra are each a hand-tuned term in
a painter, and four of them still read as vector art. A renderer computes all of
them from one description of the part.

Modelled in real millimetres, because bevel widths and light falloff only behave
at true scale: the housing is 24 x 13 mm, which is what a Nord cap measures on
the panel photographs against the 19 mm keys beside it.

The section to match, measured off an Electro 7 piano button flat on by
averaging thirty scan lines, block edge to block edge:

    down   17  146   59  77 | 63 flat for 23 px | 2  25  27   1
    across 44   77   58  19 | 63 flat for 46 px | 19 58  80  22

Read: a hot line on the block's outer roll, a slope, a flat plateau, and the
same slope back — dark on all four sides, and darkest on the one away from the
light. Nothing here matches those by choosing a colour. The material gets a
plausible albedo and roughness, the geometry gets the section, and the *render*
is compared against the photograph with tools/profile_check.py. If it lands
elsewhere, the light or the shape is wrong, not the paint.

Every number in RIG can be overridden as key=value on the command line, so
finding one of them is a sweep rather than a dozen edits:

    blender --background --factory-startup --python tools/blender/button.py \\
        -- out.png black bead=0.75 elev=45 samples=64
"""

import math
import sys

import bmesh
import bpy
import mathutils

MM = 0.001

# One part, not two. A Nord button is a single moulding: a rectangular base
# whose top carries a raised stadium, the two joined by a fillet. Modelled as a
# cap dropped into a milled well — which is what the first version did — it
# comes out with a gap running all the way round the raised face, and the part
# reads as a lid sitting in a hole.
BASE = (24.0 * MM, 13.0 * MM, 3.2 * MM)   # a block standing on the panel
# The block's two radii, and they are not the same number. The plan corners are
# a generous upright fillet — the part is moulded and has to leave a tool — and
# the top edge is a much tighter roll into the wall. Rolled at one width the
# block comes out a soap bar: right in silhouette, wrong everywhere the light
# crosses an edge.
#
# 0.35, and 0.85 before it was a ceiling rather than a measurement: the 2 px it
# came from, read flat on, contained the roll *and* the start of the slope.
#
# Measured properly across seven caps of the three-quarter shot, by scanning
# down each visible front wall and finding where the tone stops grading — a roll
# grades, a wall does not. The roll holds 5% of the visible wall, quartiles 2 to
# 6, which on 2.4 mm proud is 0.12 mm. That is crisper than 0.35; the value here
# splits the difference because the cap boxes in that scan were read by hand and
# the estimate is only as good as they are.
#
# The front fold is 0.45, so the player's edge stays a little softer than the
# back without the block losing its silhouette. At 1.30 more than half the
# visible face was fold and the part read as a loaf.
ROLL = 0.35 * MM
# Fitted on the hardware, not read off the drawing: twelve corners across six
# caps of a flat-on Electro 6 organ panel, each by sub-pixel edge against a
# rounded-corner model, median 0.80 with the quartiles on the same bin. At
# 2.5 px/mm a whole-pixel answer cannot tell 0.6 from 1.4, which is why the
# fit is sub-pixel and why it is a median over twelve rather than one read.
#
# Three sources had three answers. The manual's vector artwork drew it nearly
# square, a note inherited from a different 11.2 mm cap said 1.40, and the
# photographs say 0.80. The artwork is out — it is a flat illustration, and it
# stays useful only for where controls sit, which is what PanelLayout.h takes
# from it.
CORNER = 0.80 * MM

# Read flat on, by averaging scan lines rather than reading one: across the part
# the plateau holds 36 of the 61 pixels the block spans, and down it 17 of 33.
# That is 15.1 x 7.5 mm. Single lines put its foot wherever the JPEG noise
# happened to fall, which is how it was first read as 17.0.
#
# The angled shot briefly argued for 16.6 x 8.6 and a 1.1 mm skirt. It was being
# misread: at an angle the plateau, its bead and the top of the slope run
# together into one bright pad, and a pad is not a plateau. Measure the footprint
# flat on, judge the *curvature* on the angle.
PLATEAU = (15.1 * MM, 7.5 * MM)
# How far the slope runs outward from the plateau's foot, and how far the
# plateau stands above the block's top.
#
# The slope *is* the surround, and it is not a bevel. Asking a Blender bevel for
# a 2 mm round on a 0.5 mm step clamps to the step and comes back as a groove,
# which is why three earlier passes read as a cap sunk in a well: the modifier
# cannot make a ramp wider than the height it has to cross. Lofting the profile
# by hand can, and it is also the only way to say *curved* — a chamfer of any
# width is still a cone.
#
# Measured, not chosen, and different on the two axes: the cap has 4.45 mm of
# margin at its ends and 2.75 at its sides, and the photograph shows no flat
# shelf on either — from the block's outer roll the tone falls straight to the
# trough at the plateau's foot and climbs straight to the plateau. One skirt
# width leaves a 1.9 mm shelf at the ends or no room at all at the sides, so the
# slope runs the whole margin on each and SKIRT_LONG carries the difference.
SKIRT = 2.40 * MM
SKIRT_LONG = 3.60 * MM
STEP = 1.05 * MM

# The panel's own paint, and it is one constant because it had been four —
# 0.085 0.095 0.105 here, 90 99 109 in shadow_check.py, 74 82 91 in
# verify_assets.py, and two more in ElectroTheme.h — none of them measured. That
# was tolerable while the plate was a proxy that only caught a shadow. It stops
# being tolerable the moment the faceplate is rendered and the eye lands on it.
#
# Measured by tools/panel_check.py as a *ratio against the cap beside it*, over
# nine boxes in five photographs: the cap's plateau is parallel to the panel, so
# both surfaces take the same irradiance whatever the light and the camera are
# doing, and their ratio is the ratio of their albedos. Anchored on the pale cap
# rather than the black one — the two disagree by 6.3, because a 0.024 cap
# returns far more room light than its albedo and a photograph reads it lifted,
# which is the opposite of the crush that was expected.
#
# Chroma is where the old number was worst: it rendered at 0.95 : 1 : 1.06 where
# the hardware measures 0.83 : 1 : 1.26. A Nord panel is slate, and the blue is
# most of what says so. Set past the target on both axes because the rig pulls
# rendered chroma back toward neutral — the number that matters is what
# panel_check.py reads off the render, not what is typed here.
# **Re-solved at the corrected exposure, 2026-08-19.** The previous
# 0.0853 0.1082 0.1425 was measured off the photographs under a rig that
# `tone_check` has since shown to be 2.1x dark on every bright surface, so it
# absorbed that error: rendered, it gave 82 92 104 where the same frame
# photographs the plate at 40 66 80. Solved through the render instead — read
# the rendered plate, scale the albedo by the ratio the target needs — it is
# darker and considerably bluer, which is the direction the photographed slab
# always had and the old number never reproduced.
PLATE = (0.0215, 0.0551, 0.0826, 1.0)

TINTS = {
    # **0.0036, from the photograph rather than from plausibility.** This was
    # 0.024, and its comment said why: *near-black rather than black, because a
    # true 0 reflects nothing and reads as a hole*. That is an argument, not a
    # reading, and it was the only tint on the panel set that way. Two
    # independent routes give the same answer now. Against the plate as an
    # in-frame surface of known albedo, the photographed cap implies 0.010. And
    # solved directly at the corrected exposure — render the tint, read its
    # core, scale the albedo by the ratio the target needs — it wants 0.0036 at
    # `spec = 0.02`, which is the same number once the specular it has to leave
    # room for is counted.
    #
    # **And then it was solved on one photograph, which is this repository's
    # oldest mistake.** 0.0036 puts the cap at 18 sRGB against that frame's 17,
    # and read across four frames instead the hardware's own cap runs **16, 11,
    # 16 and 39** — against its own plate, luminance for luminance, **0.22, 0.32
    # and 0.65**. A factor of three. The level is not determined by the
    # photographs at all; it is a choice inside a measured band, and the band is
    # what `tone_check` prints now.
    #
    # 0.0133 puts the cap at 32 sRGB and 0.55 of its plate — the upper half of
    # that band, where a cap reads as a part rather than as a hole. The lower
    # end was tried on the assembled panel and the caps disappeared into it. The
    # cost is measured too: plateau contrast falls from 1.37 to 1.15 as the
    # diffuse grows against a fixed specular, so the part gets more legible and
    # less glossy, and the gloss is a rig question that stays open.
    'black': ((0.0133, 0.0133, 0.0141, 1.0), 0.42),
    'light': ((0.330, 0.330, 0.345, 1.0), 0.46),
    # Measured against the STORE AS cap over three crops rather than one, so a
    # stray highlight cannot set it: the hardware's pad reads 164 65 53. Two
    # rounds got here — 96 59 59 first, then 135 64 62 — and the second still
    # left the part duller and bluer than the paint. The ratios are converted to
    # linear before being applied, because albedo is linear and the comparison
    # is not: x1.22 in sRGB is x1.54 here.
    'red':   ((0.710, 0.031, 0.016, 1.0), 0.44),
}


# The rig's three levels, overridable from the command line as key=value so a
# sweep does not need an edit per sample. Watts for the two area lights, and
# irradiance for the sun.
RIG = {
    # the rig
    # **Scaled x2.1 on 2026-08-19, and it was an exposure error the whole time.**
    # `tone_check` reads five surfaces out of one reference frame: the body, the
    # red cap and the pale cap all sat at 1.33 to 1.38 of what this rig rendered
    # while the black cap sat at 0.32 — bright surfaces underexposed and the
    # black overexposed, at once, which no single lever could close. Killing the
    # specular and multiplying the three lamps by 2.1 puts the red cap at
    # 215 / 48 / 33 against a photographed 216 / 51 / 33 and the pale at
    # 153 / 153 / 156 against 151 / 155 / 158 — **on their existing measured
    # albedos**. Those two colours were right and the rig was dark.
    'key': 0.063, 'edge': 2.50, 'fill': 0.021, 'world': 0.0042,
    'keyw': 0.10, 'keyh': 0.07, 'keyy': 0.060, 'keyz': 0.160,
    'elev': 70.0, 'azim': 98.0, 'samples': 192, 'sun': 14.0,
    # the part
    'plx': 0.0, 'ply': 0.0, 'roll': ROLL / MM, 'corner': CORNER / MM, 'step': STEP / MM,
    'skirt': SKIRT / MM, 'skirtx': SKIRT_LONG / MM,
    'bead': 0.40, 'angle': 62.0, 'blend': 0, 'kick': 0.55, 'dish': 0.18,
    'offset': 0.0, 'nose': 0.45, 'opening': 0, 'catcher': 1, 'clear': 0.14,
    # the material
    # **0.02, not 0.50.** 0.50 is Blender's dielectric default and it is what a
    # clear plastic does; it is also four times the diffuse return of a 2.4 %
    # black, so the caps rendered at 0.69 of their plate where the hardware
    # photographs at 0.234. Decomposing the old rig by switching each lamp off
    # in turn: the sun carried 37 sRGB of the cap's 59, the key 5, the fill 1,
    # the world 0 — and the specular 31. Neither the sun's angular size (14 to 1
    # degree: 59 to 58) nor the key's (100 mm to 8: 59 to 59) touches it, because
    # at roughness 0.42 the surface's own lobe is wider than either source. The
    # term itself is what had to come down.
    'rough': 0.0, 'sheen': 0.0, 'spec': 0.02, 'grain': 0.030, 'wear': 0.085,
    # A multiplier on the tint's own albedo, so a level can be swept without
    # editing TINTS. 1.0 is the tint as measured.
    'albedo': 1.0,
}


def use_gpu(scene=None):
    """Point Cycles at the GPU, and say which device it settled on.

    **Every render here ran on the CPU and nothing said so.** The scripts set
    `engine = 'CYCLES'` and stop, and they are all launched with
    `--factory-startup`, which is what makes the difference: that flag discards
    the user's preferences, so a machine with its compute device configured in
    Blender still renders on the processor from a script. A sheet took 20
    minutes at 2400 px and 55 at 3984.

    OptiX before CUDA because the card here is an RTX, and both before the
    fallback — a machine with no supported GPU keeps working and returns
    `'CPU'`, which is the honest answer rather than a crash.
    """
    scene = scene or bpy.context.scene
    prefs = bpy.context.preferences.addons.get('cycles')
    if prefs is None:
        return 'CPU'
    cprefs = prefs.preferences
    for kind in ('OPTIX', 'CUDA', 'HIP', 'ONEAPI', 'METAL'):
        try:
            cprefs.compute_device_type = kind
        except TypeError:
            continue                     # this build has no such backend
        cprefs.get_devices()
        usable = [d for d in cprefs.devices if d.type == kind]
        if not usable:
            continue
        for device in cprefs.devices:
            device.use = device.type == kind
        scene.cycles.device = 'GPU'
        return f'{kind}: ' + ', '.join(d.name for d in usable)
    scene.cycles.device = 'CPU'
    return 'CPU'


def clear():
    for datablock in (bpy.data.objects, bpy.data.meshes, bpy.data.materials,
                      bpy.data.lights, bpy.data.cameras):
        for item in list(datablock):
            datablock.remove(item)


DECK_STEPS = 96
SWEEP_STEPS = 240


def section_profile(depth, height, roll, fold, steps=18):
    """The block's cross-section, front to back, as (y, z) in millimetres.

    Front wall, the fold, the deck, the small roll, back wall. The fold is the
    nose: on the bare switch the paddle's front end does not stop at a rim, it
    turns down and over the body in one continuous surface, and that is a
    feature of the *section* — so it is drawn here rather than chased with a
    second bevel pass. Two attempts at the bevel version came back with a banded
    front wall and a sweep that rendered three identical images, because a
    vertex group is interpolated onto the vertices the first bevel creates and
    the second pass then rounds every edge of the chain it made.
    """
    half = depth * 0.5
    fold = min(fold, height * 0.85, depth * 0.4)
    roll = min(roll, height * 0.35, depth * 0.4)

    points = [(-half, 0.0), (-half, height - fold)]

    for i in range(1, steps + 1):                      # the nose, turning over
        a = math.pi - (math.pi * 0.5) * i / steps
        points.append((-half + fold + fold * math.cos(a),
                       height - fold + fold * math.sin(a)))

    # The deck, sampled rather than spanned. It used to be one segment from the
    # fold's end to the roll's start, which is correct for a flat top and has no
    # vertices to lift once the pad is a displacement rather than a solid.
    deck_from, deck_to = points[-1][0], half - roll
    for i in range(1, DECK_STEPS + 1):
        points.append((deck_from + (deck_to - deck_from) * i / DECK_STEPS, height))

    for i in range(1, steps + 1):                      # the small roll at the back
        a = (math.pi * 0.5) * (1.0 - i / steps)
        points.append((half - roll + roll * math.cos(a),
                       height - roll + roll * math.sin(a)))

    points.append((half, 0.0))
    return points


def deck_lift(along, across, up, plateau, step):
    """How far a point rises out of the deck's dish.

    Tapered by how high it already sits, so the skirt's foot stays put: bending
    the pad must not lift the line where it meets the block.

    Measured on the mesh rather than judged from a render — the highest surface
    point at eleven stations along the pad's centre line:

        kick -0.18   4.10 . . 4.25 . . 4.10    a hump of 0.15
        kick +0.55                             a dish of 0.54, which is the one

    It went convex once, on a reading of four angled photographs, and stayed
    wrong until an orthographic elevation was measured instead of looked at. A
    face-on view shows the highlight, and the highlight on a shallow dish and on
    a shallow crown are the same shape.

    One thing the depth does *not* agree with, and it is worth stating rather
    than leaving to be rediscovered. tools/profile_check.py compares the flat-on
    render against the photographed cap, and at 0.54 the render's plateau is no
    longer flat in tone: it runs 47 .. 80 across the part where the photograph
    holds 62 throughout. A dish that deep is visible in the tone as well as in
    the silhouette, and the photograph does not show it. The depth is the user's
    call, made looking at the part in three dimensions; the disagreement is
    recorded here so the next reading of profile_check does not treat it as a
    regression.
    """
    kick, dish = RIG['kick'] * MM, RIG['dish'] * MM
    half_long, half_short = max(plateau) * 0.5, min(plateau) * 0.5
    turned = plateau[1] > plateau[0]
    a, b = (across, along) if turned else (along, across)

    blend = max(min(up / step, 1.0), 0.0)
    return blend * (kick * min(abs(a) / half_long, 1.0) ** 2
                    + dish * min(abs(b) / half_short, 1.0) ** 2)


def pad_setup(plateau):
    """Skirt width, its stretch along the part, and the pad's height.

    Clamped to the room actually left rather than trusted: the skirt, the roll
    and the pad's offset all eat the same margin, and when ROLL went from 0.28
    to 0.85 the skirt was not re-checked and ran a millimetre past the block's
    own edge. Nothing errors when that happens.
    """
    offset = RIG['offset'] * MM
    roll = RIG['roll'] * MM
    landscape = plateau[0] >= plateau[1]

    across_room = ((BASE[1] - plateau[1]) * 0.5 - offset if landscape
                   else (BASE[0] - plateau[0]) * 0.5) - roll
    long_room = ((BASE[0] - plateau[0]) * 0.5 if landscape
                 else (BASE[1] - plateau[1]) * 0.5 - offset) - roll

    skirt = min(RIG['skirt'] * MM, max(across_room, 0.1 * MM))
    stretch = min(RIG['skirtx'] * MM, max(long_room, 0.1 * MM)) / skirt
    return skirt, stretch, RIG['step'] * MM


def pad_height(x, y, plateau, skirt, stretch, step):
    """How far the pad stands above the block's top at one point on the deck.

    The same shape `moulding` used to build as a separate solid, evaluated as a
    height field instead. That is the whole point: unioned on, the boolean lays
    an edge loop exactly along the skirt's foot and retriangulates both surfaces
    against it, and that loop is visible as a ring however tangent the two
    surfaces are. It is a mesh artefact, not a shape one, which is why every
    change to the shape left it exactly where it was — G1, then G2, then a wider
    bead.

    The rings were stadiums grown by `out * stretch` along the part and `out`
    across it, so the offset at a point is the t solving

        hypot(max(X - core(t), 0), Y) = radius + t
        core(t) = core + t * (stretch - 1)

    which has no closed form worth writing and twenty bisection steps settle to
    a micron.
    """
    # Oriented by which side is actually longer, exactly as deck_lift is. Taking
    # plateau[0] for the length means a portrait cap arrives as 7.5 long by 15.1
    # wide, the core collapses to zero and the stadium degenerates into a *disc*
    # of radius 7.55 — which is the same fault the old ring generator had, in
    # new code, and it shipped every vertical button as a circle.
    length, width = plateau
    turned = width > length
    if turned:
        length, width = width, length

    radius = width * 0.5
    core = max(length - width, 0.0) * 0.5
    X, Y = (abs(y), abs(x)) if turned else (abs(x), abs(y))

    def reach(t):
        return math.hypot(max(X - (core + t * (stretch - 1.0)), 0.0), Y) - (radius + t)

    if reach(0.0) <= 0.0:                       # on the plateau itself
        out = 0.0
    elif reach(skirt) >= 0.0:                   # past the skirt's foot
        return 0.0
    else:
        lo, hi = 0.0, skirt
        for _ in range(20):
            mid = (lo + hi) * 0.5
            if reach(mid) > 0.0:
                lo = mid
            else:
                hi = mid
        out = (lo + hi) * 0.5

    section = profile(skirt, step, RIG['bead'] * MM, RIG['angle'])

    up = section[-1][1]
    for (o0, z0), (o1, z1) in zip(section, section[1:]):
        if o0 <= out <= o1:
            span = max(o1 - o0, 1e-12)
            up = z0 + (z1 - z0) * (out - o0) / span
            break

    return up + deck_lift(x, y, up, plateau, step)


def switch_body(name, size, roll, corner, segments=6):
    """The block, as its own section swept along the part.

    Not a box with bevels stacked on it. A bevel cannot say "this edge folds
    over and that one breaks", because it is one width applied to whatever the
    limit method selects, and every attempt to mask it per edge ran into the
    same thing: the modifier interpolates its group onto geometry an earlier
    pass created. A profile states the section once and the sweep is correct by
    construction.

    What is still a bevel is the *plan* corner, which is genuinely one radius
    applied to the end faces' rims — and that is what a bevel is for.
    """
    length, depth, height = size

    profile = section_profile(depth, height, roll, RIG['nose'] * MM)

    plateau = (RIG['plx'] * MM or PLATEAU[0], RIG['ply'] * MM or PLATEAU[1])
    skirt, stretch, step = pad_setup(plateau)
    offset = RIG['offset'] * MM
    lift = name == 'button'          # the cutter is the plain block

    stations = SWEEP_STEPS if lift else 2
    xs = [(-0.5 + i / (stations - 1)) * length for i in range(stations)]

    def column(x):
        out = []
        for y, z in profile:
            if lift and z >= height - 1e-9:
                z = z + pad_height(x, y - offset, plateau, skirt, stretch, step)
            out.append(bm.verts.new((x, y, z)))
        return out

    bm = bmesh.new()
    rings = [column(x) for x in xs]

    for left, right in zip(rings, rings[1:]):          # the swept skin
        for i in range(len(profile) - 1):
            bm.faces.new((left[i], left[i + 1], right[i + 1], right[i]))

    bm.faces.new([r[-1] for r in rings] + [r[0] for r in reversed(rings)])
    bm.faces.new(list(reversed(rings[0])))                   # the two ends
    bm.faces.new(rings[-1])

    bmesh.ops.recalc_face_normals(bm, faces=bm.faces[:])

    mesh = bpy.data.meshes.new(name)
    bm.to_mesh(mesh)
    bm.free()

    obj = bpy.data.objects.new(name, mesh)
    bpy.context.scene.collection.objects.link(obj)

    # The upright edges of the two end faces, and only those: they are the plan
    # corners. Weighting every edge of the end face instead rounds the end's top
    # as well, and the block comes back with a chamfer running along each end
    # that the part does not have.
    weights = mesh.attributes.new('bevel_weight_edge', 'FLOAT', 'EDGE')

    for index, edge in enumerate(mesh.edges):
        a, b = (mesh.vertices[i].co for i in edge.vertices)
        on_end = abs(abs(a.x) - length * 0.5) < 1e-6 and abs(abs(b.x) - length * 0.5) < 1e-6
        upright = abs(a.y - b.y) < 1e-6 and abs(a.z - b.z) > 1e-6
        weights.data[index].value = 1.0 if (on_end and upright) else 0.0

    corners = obj.modifiers.new('corners', 'BEVEL')
    corners.width = min(corner, min(length, depth) * 0.45)
    corners.segments = segments * 2
    corners.limit_method = 'WEIGHT'

    obj.data.shade_smooth()
    return obj


def profile(skirt, step, bead, angle, samples=44):
    """The section from the plateau's flat top out to the block's, as (out, up).

    Convex, then concave. That order is the whole part: the photograph shows a
    bright rounded line running all the way round the plateau — left, right and
    top, on a part lit from one side — and only a *convex* edge does that,
    because its normal sweeps through every direction and some of it always
    faces the source. A single smooth ramp cannot: it has one normal per side,
    so it answers bright on the lit side and dark on the other, and the plateau
    inside it reads as a dish. Three passes were spent lighting that away.

    So: a quarter-round bead of radius `bead` rolling the plateau's edge over to
    `angle`, then a cubic run-out that arrives at the block's top tangent, with
    no crease at either end. The run-out's initial slope is clamped to three
    times its average, which is where a Hermite stops being monotone — past it
    the curve dips below the block's top and puts a moat round the part.
    """
    # One curve, no bead. The bead is a circular arc, so its curvature is 1/r
    # from the first millimetre while the pad it leaves is flat — curvature 0.
    # That step is a G2 break at the *top* of the surround, and a G2 break draws
    # a line under a specular exactly as an edge does. Fixing the foot of the
    # slope and leaving the bead alone therefore moved the line rather than
    # removing it.
    #
    # A single quintic from the pad's edge to the block's top, landing with slope
    # and curvature at zero on both ends, has no break anywhere in it. What it
    # gives up is the pad's definite edge, which the photographs do show — so it
    # is a switch rather than a replacement.
    if RIG['blend']:
        return [(skirt * (i / samples),
                 step * (1.0 - (6.0 * (i / samples) ** 5 - 15.0 * (i / samples) ** 4
                                + 10.0 * (i / samples) ** 3)))
                for i in range(samples + 1)]

    steepest = math.radians(angle)
    points = []

    bead_steps = max(int(samples * 0.4), 4)

    for i in range(bead_steps + 1):
        a = steepest * i / bead_steps
        points.append((bead * math.sin(a), step - bead * (1.0 - math.cos(a))))

    out0, up0 = points[-1]
    run = max(skirt - out0, 1e-6)
    # 2.50 is where the quintic stops being monotone, found by bisection rather
    # than guessed: past it the curve dips below the block's top and comes back,
    # putting a moat round the pad. The cubic's limit was 3.0; buying G2 costs
    # some of the steepness the bead can hand over.
    slope = -min(math.tan(steepest), 2.50 * up0 / run)

    # A quintic, not a cubic, and this is the whole of why the skirt's foot drew
    # a ring on the part. A cubic Hermite arrives *tangent* — no crease, nothing
    # to catch a highlight along — but its second derivative at the end is not
    # zero, so the surface goes from curved to dead flat in one step. That is a
    # curvature break, and under a specular a curvature break reads as a line
    # exactly like an edge does. Class-A surfacing calls the cure G2: land with
    # the slope *and* the curvature at zero, which a cubic has no freedom left
    # to do and a quintic does.
    for i in range(1, samples - bead_steps + 1):
        u = i / (samples - bead_steps)
        height = 1.0 - 10.0 * u ** 3 + 15.0 * u ** 4 - 6.0 * u ** 5
        tangent = u - 6.0 * u ** 3 + 8.0 * u ** 4 - 3.0 * u ** 5
        points.append((out0 + run * u, up0 * height + run * slope * tangent))

    return points


def punched_panel(clearance):
    """The panel the part comes out of, with its opening.

    On real hardware there is no bezel. The panel is punched and the switch body
    emerges through the hole, so what looks like a frame around a button is the
    panel's own cut edge — sheet thickness plus a chamfer. Modelled as a proud
    ring beside the part it reads as a picture frame sitting on the panel, which
    no device has.

    The opening's corner radius is the *part's* radius plus the clearance, not a
    square corner. A block filleted at 0.80 dropped into a square-cornered hole
    has the asked-for gap along the straights and several times that in the
    corners, and the part reads as loose in its hole — the corners are where the
    eye checks the fit, so widening the straight gap never fixes it.
    """
    thickness = 1.6 * MM
    top = BASE[2] - 2.4 * MM              # 2.4 proud, which is what the photographs show

    bpy.ops.mesh.primitive_cube_add(size=1.0)
    panel = bpy.context.active_object
    panel.name = 'panel'
    panel.scale = (0.20, 0.20, thickness)
    panel.location = (0.0, 0.0, top - thickness * 0.5)
    bpy.ops.object.transform_apply(scale=True)

    hole = switch_body('hole', (BASE[0] + 2.0 * clearance,
                                BASE[1] + 2.0 * clearance,
                                thickness * 4.0),
                       roll=0.01 * MM, corner=RIG['corner'] * MM + clearance)
    hole.location = (0.0, 0.0, top - thickness * 0.5)
    hole.hide_render = True
    hole.hide_viewport = True

    punch = panel.modifiers.new('punch', 'BOOLEAN')
    punch.operation = 'DIFFERENCE'
    punch.object = hole

    # A hairline break on the cut edge. Sheet steel comes off a press with a
    # rolled-over lip on one face; left razor sharp the opening reads as a hole
    # in card.
    lip = panel.modifiers.new('lip', 'BEVEL')
    lip.width = 0.12 * MM
    lip.segments = 3
    lip.limit_method = 'ANGLE'
    lip.angle_limit = math.radians(50)

    panel.data.materials.append(matte('panel', PLATE, 0.62, sheen=0.0))
    return panel


def matte(name, colour, roughness, sheen=0.18):
    mat = bpy.data.materials.new(name)
    mat.use_nodes = True
    bsdf = mat.node_tree.nodes['Principled BSDF']
    bsdf.inputs['Base Color'].default_value = colour
    bsdf.inputs['Roughness'].default_value = roughness
    bsdf.inputs['Metallic'].default_value = 0.0
    # Sheen off, and deliberately. It brightens exactly the faces seen at a
    # grazing angle, which on a part viewed from straight above is the slope
    # round the plateau — the one place the photograph is darkest. At 0.10 it
    # lifted the trough at the plateau's foot from 0.71 of the plateau to 0.80,
    # working directly against the relief the geometry had just been rebuilt to
    # produce.
    if 'Sheen Weight' in bsdf.inputs:
        bsdf.inputs['Sheen Weight'].default_value = sheen
    for name in ('Specular IOR Level', 'Specular'):
        if name in bsdf.inputs:
            bsdf.inputs[name].default_value = RIG['spec']

    if RIG['grain']:
        moulded(mat, bsdf, roughness)

    return mat


def moulded(mat, bsdf, roughness):
    """Moulding texture: two layers, and the one that reads is not the bump.

    What the eye calls grain on a moulded part is the *highlight* breaking up —
    high-frequency variation in roughness. Relief at the same frequency does far
    less than expected, because at this scale the bump is microns and the
    silhouette never moves. So roughness carries the grain and the bump only
    keeps it from looking sprayed on.

    Scale is in coordinate units, and Object coordinates are metres here, so a
    feature of size s metres wants Scale = 1/s. Authored on a 1-unit cube those
    numbers are out by a factor of seventy and the part comes back looking like
    stone. Object coordinates, not Generated: world space would leave the
    texture standing still while the part moves through a filmstrip.

    The frequency is chosen against the *asset*, not against a hero render. At
    224 px for 24 mm the panel gets 9.3 px/mm, so a 0.05 mm mould grain is
    0.47 px — genuinely invisible, however correct. 0.22 mm lands at 2 px, which
    is the finest thing that survives. The finer layer is still there at a third
    of the strength, for the day something is rendered large.

    The amplitude is measured off the hardware, not chosen, and across every
    photograph rather than one — tools/grain_check.py. Fourteen frames of five
    instruments carry a legible black cap:

        cap grain      median 0.58   quartiles 0.53 .. 0.90
        chassis / cap  median 2.2    quartiles 1.5 .. 3.3

    Then the same instrument on the render, cutoff set in millimetres so two
    resolutions compare at all — 5.8 px/mm on the photographs against 9.3 on the
    asset. 0.030 lands on 0.58. The 0.09 it replaces was picked by eye off a
    sweep and is three times too strong.

    One photograph could not have settled it: each carries its own JPEG
    quantisation, sensor noise and downsampling, and all three land in the same
    band as the signal. The single frame first used happened to agree — the
    fourteen-frame median is 0.58 too — but its chassis ratio of 3.0 sits at the
    top of the quartile range, and it was the only evidence there was.
    """
    nodes, links = mat.node_tree.nodes, mat.node_tree.links
    coords = nodes.new('ShaderNodeTexCoord')

    speckle = nodes.new('ShaderNodeTexNoise')
    speckle.inputs['Scale'].default_value = 1.0 / (0.22 * MM)
    # Broadband rather than one band, to match a spectrum that falls off
    # smoothly instead of peaking: six octaves at a fractal roughness of 0.6 is
    # close to 1/f. Three octaves left the residual concentrated near one
    # frequency, which is what reads as blotching.
    speckle.inputs['Detail'].default_value = 6.0
    speckle.inputs['Roughness'].default_value = 0.60
    links.new(coords.outputs['Object'], speckle.inputs['Vector'])

    spread = nodes.new('ShaderNodeMapRange')
    spread.inputs['From Min'].default_value = 0.30
    spread.inputs['From Max'].default_value = 0.70
    spread.inputs['To Min'].default_value = max(roughness - RIG['grain'], 0.05)
    spread.inputs['To Max'].default_value = min(roughness + RIG['grain'], 1.0)
    spread.clamp = True
    links.new(speckle.outputs['Fac'], spread.inputs['Value'])
    links.new(spread.outputs['Result'], bsdf.inputs['Roughness'])

    # Noise, not Voronoi. A Voronoi has a characteristic cell size and visible
    # cell walls, which is the structure of leather — and that is what the part
    # came back looking like. The real grain, magnified off a knob skirt in the
    # 1920 px frame, is a fine random stipple with no cells in it at all, and its
    # radial spectrum falls smoothly from the lowest band with no peak anywhere:
    # 1/f, no characteristic size. Fractal noise is that; a cell texture cannot
    # be.
    cells = nodes.new('ShaderNodeTexNoise')
    cells.inputs['Scale'].default_value = 1.0 / (0.045 * MM)
    cells.inputs['Detail'].default_value = 6.0
    cells.inputs['Roughness'].default_value = 0.62
    links.new(coords.outputs['Object'], cells.inputs['Vector'])

    # Two layers a fresh moulding does not have and a used one does, and their
    # absence is what reads as "too clean". Neither is measurable off a press
    # photograph — those are of new instruments, shot to look new — so both are
    # kept deliberately small: enough to break the uniformity, not enough to
    # tell a story about wear that the reference does not support.
    #
    # Handling scratches: noise stretched along one axis, sparse, driving
    # roughness only. On a knob the authentic direction is circumferential,
    # since wear comes from turning it; on a cap it is across, since a thumb
    # arrives from the player's side.
    scratch = nodes.new('ShaderNodeTexNoise')
    scratch.inputs['Scale'].default_value = 1.0 / (1.4 * MM)
    scratch.inputs['Detail'].default_value = 2.0
    scratch.inputs['Roughness'].default_value = 0.7
    stretch = nodes.new('ShaderNodeMapping')
    stretch.inputs['Scale'].default_value = (1.0, 0.06, 1.0)
    links.new(coords.outputs['Object'], stretch.inputs['Vector'])
    links.new(stretch.outputs['Vector'], scratch.inputs['Vector'])

    sparse = nodes.new('ShaderNodeMapRange')
    sparse.inputs['From Min'].default_value = 0.74
    sparse.inputs['From Max'].default_value = 0.88
    sparse.inputs['To Min'].default_value = 0.0
    sparse.inputs['To Max'].default_value = -RIG['wear']
    sparse.clamp = True
    links.new(scratch.outputs['Fac'], sparse.inputs['Value'])

    # Edge polish: the high points a thumb reaches are smoother than the
    # hollows it never touches, so pointiness drives roughness negative on
    # convex edges. This is the layer that separates a part that has been used
    # from a render of a part.
    pointy = nodes.new('ShaderNodeNewGeometry')
    polish = nodes.new('ShaderNodeMapRange')
    polish.inputs['From Min'].default_value = 0.5
    polish.inputs['From Max'].default_value = 0.62
    polish.inputs['To Min'].default_value = 0.0
    polish.inputs['To Max'].default_value = -RIG['wear'] * 1.6
    polish.clamp = True
    links.new(pointy.outputs['Pointiness'], polish.inputs['Value'])

    worn = nodes.new('ShaderNodeMath'); worn.operation = 'ADD'
    links.new(sparse.outputs['Result'], worn.inputs[0])
    links.new(polish.outputs['Result'], worn.inputs[1])

    total = nodes.new('ShaderNodeMath'); total.operation = 'ADD'
    total.use_clamp = True
    links.new(spread.outputs['Result'], total.inputs[0])
    links.new(worn.outputs[0], total.inputs[1])
    links.new(total.outputs[0], bsdf.inputs['Roughness'])

    bump = nodes.new('ShaderNodeBump')
    # Microns. Grain on moulded ABS is single-digit micrometres, and a bump
    # height approaching the cell size makes the surface sparkle like sandpaper
    # rather than read as plastic.
    bump.inputs['Distance'].default_value = 0.004 * MM
    bump.inputs['Strength'].default_value = 0.6
    links.new(cells.outputs['Fac'], bump.inputs['Height'])
    links.new(bump.outputs['Normal'], bsdf.inputs['Normal'])


def build(tint):
    """The button, as one solid.

    The raised face is unioned onto the base and the whole thing is filleted,
    so the join between them is a radius rather than a seam. That radius is the
    part: it is what catches the light along the top edge of the raised face and
    loses it round the bottom, and it is the only thing on a Nord button doing
    any shading work.
    """
    clear()

    colour, roughness = TINTS[tint]
    roughness = RIG['rough'] or roughness
    if RIG['albedo'] != 1.0:
        colour = tuple(min(c * RIG['albedo'], 1.0) for c in colour[:3]) + (colour[3],)

    # The block's own top edge, rolled over into its side walls. It is a radius
    # on a part with vertical sides, not a ramp: the ramp is the skirt below.
    # A smaller roll than the flat view wanted. Seen from the side the block has
    # a real vertical wall, and a radius that eats most of its height turns it
    # into a pillow — which is what the first angled render came back as.
    base = switch_body('button', BASE, RIG['roll'] * MM, RIG['corner'] * MM)

    # No union. The pad is swept into the block's own deck as a displacement,
    # because a boolean lays an edge loop exactly along the skirt's foot and
    # retriangulates both surfaces against it — and that loop reads as a ring on
    # the finished part however tangent the two surfaces are. It survived being
    # made G1, then G2, then given a wider bead, because it was never the shape.

    # Smoothing by angle, once, on the finished solid — and emphatically not
    # with `harden_normals` on each bevel. That option writes custom split
    # normals into the operands, the booleans then retriangulate the surfaces
    # those normals belong to, and the render comes back with a straight line
    # running out of each corner across the block's top: the diagonal of a quad,
    # shading as two triangles that no longer agree. The seam is in the geometry
    # only in the sense that the normals were promised before the geometry was
    # settled.
    bpy.context.view_layer.objects.active = base
    base.select_set(True)
    try:
        bpy.ops.object.shade_auto_smooth(angle=math.radians(38.0))
    except (AttributeError, RuntimeError):
        base.data.shade_smooth()

    base.data.materials.append(matte('button', colour, roughness,
                                    sheen=RIG['sheen']))

    if RIG['opening']:
        plate = punched_panel(RIG['clear'] * MM)
        # A shadow catcher is held out of the image and composites only what
        # falls on it, which is exactly what an asset wants: the opening still
        # occludes and still shades, and the contact shadow still lands in
        # alpha, without the panel itself ending up in the sprite. Setting
        # `visible_camera = False` instead loses the shadow with the panel,
        # since an object that is not rendered has nothing to composite.
        plate.is_shadow_catcher = bool(RIG['catcher'])
        # Its material came with it, painted PLATE by punched_panel. Appending a
        # second here would sit in slot 1 and shade nothing, while reading like
        # the line that sets the panel's colour.
        return base, None
    else:
        # The panel it stands on, as a shadow catcher: the contact shadow is part
        # of the part as far as the GUI is concerned, and rendering it onto alpha
        # is what lets the asset drop onto any plate.
        bpy.ops.mesh.primitive_plane_add(size=0.2)
        plate = bpy.context.active_object
        plate.name = 'plate'
        plate.is_shadow_catcher = True
    # Painted the panel's own slate, and this is not decoration: a shadow
    # catcher is held out of the image but still bounces, so left with Blender's
    # default 0.8 grey it is a 200 mm white floor 3 mm under the part. It filled
    # every slope facing away from the key — the trough at the plateau's foot
    # came back at 0.9 of the plateau where the photograph has it at 0.3, and no
    # amount of moving lights could open a gap the floor was closing.
    plate.data.materials.append(matte('plate', PLATE, 0.72, sheen=0.0))

    return base, None


def aim(obj, at=(0.0, 0.0, 0.0)):
    """Point an object's -Z at a target.

    An area light emits along its own -Z, so a rotation typed in by hand aims it
    somewhere nobody checked. The first rig here lit the housing's frame more
    strongly than the cap standing proud of it — 67 counts against 59 — and a
    part lit brighter where it is lower reads as a hollow however correct its
    geometry is. That was the whole of the "you inverted the bevel".
    """
    direction = mathutils.Vector(at) - obj.location
    obj.rotation_euler = direction.to_track_quat('-Z', 'Y').to_euler()


def light_rig():
    """One rig for the whole panel: a broad source above and to the left.

    The painter's light direction was (-0.42, -0.55, 0.72) and every measured
    tone in the vocabulary assumes it, so the key sits on that vector. It is
    placed close and made large, because what softens a highlight is the source's
    angular size, and a hard one on a matte moulding is the other half of what
    reads as CG.
    """
    # The key is a wide softbox almost overhead, and that is not a stylistic
    # choice: it is what the reference photograph was shot under, and the part's
    # whole relief depends on it. Lit from low and to one side, the slope round
    # the plateau catches more light than the plateau does, and a raised face
    # that is darker than the ramp beside it reads as a *dish* — which is what
    # the previous rig produced from geometry that was already correct. Nearly
    # axial, the flat plateau takes the most light, the slope falls away, and
    # the trough at its foot goes dark. Bright top, dark surround: raised.
    bpy.ops.object.light_add(type='AREA')
    key = bpy.context.active_object
    # Offset up and to the left, but only slightly — enough to hand the part a
    # direction, not enough to rake it. +Y, not -Y: the vocabulary states its
    # light in screen coordinates, where +y runs *down* the panel, so its
    # (-0.42, -0.55) means up and to the left. Copied into Blender unchanged it
    # lights the part from below, and every rolled edge answers on the wrong
    # side — a part that reads inside out however carefully it is built.
    key.location = (-RIG['keyy'] * 0.75, RIG['keyy'], RIG['keyz'])
    key.data.energy = RIG['key']
    key.data.shape = 'RECTANGLE'
    key.data.size = RIG['keyw']
    key.data.size_y = RIG['keyh']
    aim(key)

    # High, not raking — the elevation is the single number that decides whether
    # the part reads as raised. At 45 degrees the trough at the plateau's foot
    # sat at 0.71 of the plateau; at 70 it sits at 0.40, and the photograph has
    # it at 0.11. The reason is geometric: a slope tilted away from a low source
    # still catches most of it, and only a near-axial source lets a tilted face
    # fall away. Everything else — sheen, roughness, the fill, the world — moved
    # that ratio by hundredths. This moved it by a third.
    #
    # The exposure comes down with it, since a source overhead lands more on a
    # flat top: key and sun were scaled together until the plateau read 61
    # against the photograph's 63.
    bpy.ops.object.light_add(type='SUN')
    edge = bpy.context.active_object
    reach = 0.070
    azimuth, elevation = math.radians(RIG['azim']), math.radians(RIG['elev'])
    edge.location = (reach * math.cos(azimuth), reach * math.sin(azimuth),
                     reach * math.tan(elevation))
    edge.data.energy = RIG['edge']
    # **The sun's angular size, and it is the specular lever.** A SUN's
    # irradiance does not depend on this angle, so the diffuse response of every
    # tint is untouched by it — only the specular lobe's spread is. At 14 degrees
    # this is twenty-six times the real sun and acts like an overcast sky: the
    # reflection smears over the whole face and a 2.4 % black returns it
    # everywhere, which is most of why the caps render three times too light
    # against their plate. Sweepable from the command line like the rest.
    edge.data.angle = math.radians(RIG['sun'])
    aim(edge)

    # Fill from the opposite side, dim and larger: it stands in for the panel and
    # the room bouncing back into the part. Without it the shadowed side goes to
    # the world colour and the plastic reads as painted.
    bpy.ops.object.light_add(type='AREA')
    fill = bpy.context.active_object
    fill.location = (0.055, -0.045, 0.040)
    fill.data.energy = RIG['fill']
    fill.data.size = 0.30
    aim(fill)

    world = bpy.data.worlds.new('room')
    world.use_nodes = True
    ambient = RIG['world']
    world.node_tree.nodes['Background'].inputs['Color'].default_value = (
        ambient * 0.91, ambient, ambient * 1.09, 1.0)
    world.node_tree.nodes['Background'].inputs['Strength'].default_value = 1.0
    bpy.context.scene.world = world


def cut(base, axis='y'):
    """Take half the part away, so the camera sees the section rather than the
    silhouette.

    A side elevation only shows the outline, and the outline of this part is a
    plain rectangle: the plateau, the bead and the run-out all live inside it
    and none of them casts a line on the horizon. Cutting the solid on its own
    centre plane is what puts the profile on screen, and it is the only view
    that says whether the curve drawn in `profile()` is the curve that got
    built.
    """
    bpy.ops.mesh.primitive_cube_add(size=0.1)
    knife = bpy.context.active_object
    knife.name = 'knife'
    knife.location = ((0.0, -0.05, 0.0) if axis == 'y' else (-0.05, 0.0, 0.0))
    knife.hide_render = True
    knife.hide_viewport = True

    slice_ = base.modifiers.new('cut', 'BOOLEAN')
    slice_.operation = 'DIFFERENCE'
    slice_.object = knife


def camera(angled=False, side=False):
    """Straight down for the asset, off to one side, or square on from the side.

    A flat-on view hides height: the plateau was modelled three times too proud
    and nothing in an orthographic top view said so. The angled shots do, and
    rendering the model from the same place is how the two get compared.
    """
    if side:
        cam_data = bpy.data.cameras.new('cam')
        cam_data.type = 'ORTHO'
        # The full width plus air, and a frame only a quarter as tall: the part
        # is 4.6 mm over 24, so a square field would leave the section a dozen
        # pixels high, and a field narrower than the part crops away the very
        # edges the section exists to show. Zoomed to 0.62 it framed the plateau
        # alone and reported the part as a 0.22 mm dome.
        cam_data.ortho_scale = max(BASE[0], BASE[1]) * 1.15
        cam_data.clip_start = 0.001

        cam = bpy.data.objects.new('cam', cam_data)
        bpy.context.scene.collection.objects.link(cam)
        cam.location = (0.0, -0.15, BASE[2] * 0.60)
        cam.rotation_euler = (math.radians(90.0), 0.0, 0.0)
        bpy.context.scene.camera = cam
        return

    if angled:
        cam_data = bpy.data.cameras.new('cam')
        cam_data.type = 'PERSP'
        cam_data.lens = 85.0
        # A part 24 mm across is photographed from a few centimetres, and
        # Blender clips at 100 mm by default — the first angled render came back
        # empty because the whole scene was in front of the near plane.
        cam_data.clip_start = 0.001

        cam = bpy.data.objects.new('cam', cam_data)
        bpy.context.scene.collection.objects.link(cam)
        cam.location = (-0.030, -0.034, 0.026)
        aim(cam, (0.0, 0.0, 0.0015))
        bpy.context.scene.camera = cam
        return


    cam_data = bpy.data.cameras.new('cam')
    cam_data.type = 'ORTHO'
    # Framed on the housing with a little air, so the contact shadow is inside
    # the image rather than clipped at its edge.
    # The longest side, not the first one. An orthographic camera frames a
    # square field, so keying it to BASE[0] frames the *width* — and a part
    # modelled standing up has its 24 mm along y, which came back cropped to a
    # fragment.
    # 1.22 and offset, not 1.12 centred. Centred on the part, the frame left
    # 7 px of air above the block and 2 below — and the light comes from behind,
    # so the contact shadow falls forward into exactly those 2 px and is cut off
    # by the sprite's own edge. A clipped penumbra reads as a dark bar under the
    # part rather than as a shadow, which is what "too dark underneath" is.
    cam_data.ortho_scale = max(BASE[0], BASE[1]) * 1.22

    cam = bpy.data.objects.new('cam', cam_data)
    bpy.context.scene.collection.objects.link(cam)
    cam.location = (0.0, -0.9 * MM, 0.15)
    cam.rotation_euler = (0.0, 0.0, 0.0)
    bpy.context.scene.camera = cam


def render(path, width=480, aspect=None):
    scn = bpy.context.scene
    scn.view_settings.view_transform = 'Standard'
    scn.render.engine = 'CYCLES'
    # **Here rather than in each caller.** Every render in this folder comes
    # through this function or copies it, and every one of them ran on the
    # processor: `--factory-startup` discards the preferences where the compute
    # device lives, so a configured GPU is invisible to a script.
    print(f'cycles device -> {use_gpu(scn)}')
    scn.cycles.samples = int(RIG['samples'])
    scn.cycles.use_denoising = True
    scn.cycles.seed = 1                      # fixed, or grain shimmers frame to frame
    scn.render.film_transparent = True
    scn.render.image_settings.file_format = 'PNG'
    scn.render.image_settings.color_mode = 'RGBA'
    scn.render.resolution_x = width
    scn.render.resolution_y = int(round(width * (aspect if aspect
                                                 else BASE[1] / BASE[0])))
    scn.render.resolution_percentage = 100
    scn.render.filepath = path

    bpy.ops.render.render(write_still=True)
    print(f'wrote {path} at {scn.render.resolution_x}x{scn.render.resolution_y}')


def main():
    argv = sys.argv[sys.argv.index('--') + 1:] if '--' in sys.argv else []
    out = argv[0] if argv else '//button.png'
    tint = argv[1] if len(argv) > 1 else 'black'

    angled = 'angled' in argv
    side = 'side' in argv
    section = 'section' in argv

    for token in argv:
        name, sep, value = token.partition('=')
        if sep and name in RIG:
            RIG[name] = float(value)

    base, _ = build(tint)

    if section:
        cut(base)

    light_rig()
    camera(angled, side or section)
    render(out, width=900 if (side or section) else 480,
           aspect=0.26 if (side or section) else None)


if __name__ == '__main__':
    main()
