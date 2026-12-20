"""Lay this plugin's five panels out in the Nord Stage 4's vocabulary.

    python tools/compose_panel.py

Writes the punch list panel.py cuts and a mockup PNG to look at. One source for
both, because a position typed twice drifts and the faceplate is the one that
drifts silently — nothing looks at a hole.

**What changed from v23.** That version composed a single slate sheet in the
Electro 6's idiom: caps in a field, a lamp column beside each selector, legends
alongside. The Stage 4 photographs the user supplied are a different language,
and four of its elements carry most of the difference:

  * **pale sub-panel boxes** — controls grouped inside light rounded boxes on
    the slate, each titled along its top edge. This is what makes a Stage read
    as organised rather than as a field of knobs;
  * **the red chassis carries controls**, and the slate panels are islands laid
    on it rather than one sheet edge to edge;
  * **faders with LED ladders**, which no asset in this project renders yet;
  * **arrow rockers** for two-column lists, where v23 used a cap and a lamp
    column.

**Sizes are still the measured ones and the photographs decide nothing about
them.** Cap 24 x 13, knob 17.3, lamp 3.2, 1.5 mm between caps — every one
against the Electro's hardware through a named instrument. What the Stage 4
images decide is arrangement and density: where things sit and what groups with
what. That is the same division the manual artwork lives under, and the reason
is the same — a photograph is right about places and unreliable about
dimensions.

**What changed in v24.1: nothing is positioned by hand any more.** v23 died of
ad-hoc per-section offsets, and the same four collisions came back after every
pass because a legend has no coordinate — it hangs off a part, and the number
that would have made room for it was never written down. So no `x + 34.0`
survives below. Every control is a **cell** that knows its own footprint
*including its silkscreen*, cells stack into columns and rows, and a pale box is
sized from what it holds rather than typed. A collision now needs a bug in the
packer rather than a slip in an offset, and `tools/layout_check.py` reads the
punch list back and refuses the ones that get through.

The silkscreen is emitted as its own list rather than drawn from each control's
`label`, so the thing checked for collisions is the same rectangle that gets
drawn. Its colour is not stored: it follows from what the text sits on — dark on
a pale sub-panel, white on slate or on the red chassis.

Positions are **centres** for every control, and rects for boxes, panels and
silkscreen.
"""

import json
import math
import sys
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

ROOT = Path(__file__).resolve().parents[1]
BLENDER = ROOT / 'tools' / 'blender'
DESIGN = ROOT / '.scratch' / 'nord-plugin' / 'design'

# Measured. See the module docstring for where each came from.
CAP = (24.0, 13.0)
KNOB = 17.3
KNOB_LARGE = 24.4
LAMP = 3.2
GAP = 1.5

# **The one deliberate departure from hardware proportions, and it is the
# silkscreen.** A Nord's legend is 2.90 mm of cap height against a 24 mm cap —
# 12.1 % — and it is legible on the instrument because the instrument is 60 cm
# from your eyes, not because the text is large. On a screen showing the whole
# panel at once, that ratio gives 5.8 px of cap height in a 1732 px window and
# about 8.7 px even at 2600. Nothing readable exists down there.
#
# So the legend is sized from a legibility target instead: **9 px of cap height
# in the 1x window**, which at 2 px/mm is 4.5 mm and a factor of 1.55 over the
# hardware.
#
# **5.0 was 1.72x and read as a mockup.** Block titles measure 2.79, 3.02 and
# 3.20 mm on three Stage 4 frames, in units of the cap beside them. Swept at
# 5.0, 4.5, 4.0 and 3.5: the layout is indifferent between 5.0 and 4.5 —
# PIANO's worst hole goes 15.2 % to 15.5 % — and then breaks, 21.6 % at 4.0,
# because narrower blocks re-merge into a different arrangement. Every other dimension on this panel stays measured; this
# one is chosen, and the number it is chosen from is stated so it can be argued
# with. Reducing the panel would not have helped — the same sum on the smaller
# switched-engine arrangement still lands at 6.8 px.
#
# **And it has to be delivered, not just declared.** Until v24.1 the renderer
# asked for a font of `LEGEND * scale` pixels, which is an *em* size, not a cap
# height: Arial's capitals are 0.72 of the em, so the panel was silkscreened at
# 3.6 mm — 7.2 px at 1x — while the note above said 5.0. Every text size below
# is a cap height and the em is derived from the face's own measured ratio.
LEGEND_HARDWARE = 2.90
# **The legend is 1.55x the hardware's, and it is the one part of a cell that is
# not the instrument's.** A cell is a part, a clearance and a legend; the first
# two are measured. This one is 4.50 against a measured 2.90 because at 2 px/mm
# the hardware's own size is 5.8 px and unreadable, so it was grown until it
# cleared a 9 px floor.
#
# **That floor is a window question, and it moves with the scale.** Tried on
# 2026-08-19: at `LEGEND = LEGEND_HARDWARE` and 3.1 px/mm the type is 9.0 px
# again — the same floor, cleared by scaling rather than by growing the type —
# and every cell on the panel shrinks with it. Reverted for now, because it only
# pays once the *panel* shrinks too: with PROGRAM and LAYER EFFECTS still 900 mm
# wide the sheet stayed 918 and the window went to 2846 px.
#
# **Tried again the same day with every section transcribed and the sheet
# content-sized, and refuted for good.** The parts dominate the sheet: at
# 633 x 684 mm the legend flip shrinks it only to 609 x 634 — four per cent —
# while the window grows from 1266 x 1368 to 1888 x 1965 px. The flip pays only
# if the panel's *density* reaches the hardware's, and that is set by the parts
# and the spacing table, not by the type. Not a second half of anything; a
# different axis.
LEGEND = 4.50
HEADING = 7.50                  # a panel's own name
PX_PER_MM = 2.0                 # the 1x window; assets render at 2x
# **Measured, at last, by `tools/fader_check.py`** — in units of the cap beside
# it in the same frame, because a photograph has no scale and the two frames
# that hold a fader differ by 1.7x in pixels per millimetre. Four faders over
# two photographs, and the cap's own short side comes back at 12.6 against the
# declared 13, which is the anchor checking itself.
#
# Three parts, and the layout needs all three: the **slot** is what the sheet
# is cut to, the **knob** is what the packer has to clear because it overhangs
# the cut on both sides, and the **ladder** is its own aperture. The guess this
# replaces was 9.0 x 62.0 for the slot and 5.0 x 62.0 for the ladder — 12 %
# short on the travel and half the ladder's width.
FADER = (4.5, 70.5)             # the cut: 4.5 .. 4.6 across, 67.2 .. 74.0 long
FADER_KNOB = (16.6, 10.0)       # what travels in it, and what has to be cleared
LADDER = (8.7, 71.7)            # 8.4 .. 9.0 across, 70.5 .. 72.9 long
# **Measured, by `tools/rocker_check.py`.** This was the last part on the panel
# carrying no provenance, and ticket 19 made it load-bearing: the rocker stops
# being a stepper cap beside a lamp column and becomes the part that *carries*
# the lamps, so its height, its row pitch and the marks on its face are layout
# numbers now. The guess it replaces was 11.0 x 22.0 and it was close — 3.4 %
# and 2.6 % out — which is luck rather than method.
#
# The body is read against the standard cap in the same frame; everything on
# the face is a fraction of the rocker's own width, which needs no scale at all
# and is therefore read off all five rockers over two photographs rather than
# only the one frame that has a cap in it.
ROCKER = (11.4, 22.6)           # against the 24 mm cap, stage4_piano.webp
ROCKER_ROWS = 3                 # three rows of two marks, on all five
ROCKER_PITCH = 0.335            # of the body height   (0.331 .. 0.343)
# The width is the tight one — 0.250 .. 0.256 over five rockers — and the
# height is not: 0.400 .. 0.467, because a triangle narrows to a point and
# where its ends stop is a judgement the threshold makes. Read it as "about
# half the rocker's width tall", not as three decimals.
ROCKER_MARK = (0.256, 0.432)    # of the body width    (0.250 .. 0.256, 0.400 .. 0.467)
ROCKER_GAP = 0.156              # of the body width    (0.135 .. 0.156)
ROCKER_MARGIN = 0.178           # of the body width    (0.164 .. 0.189)

# **The two windows, and they are sized from what they show rather than from
# hardware.** Nothing has measured a Nord display and the punch list is where
# their size is declared, so it is a choice: the main window carries a program
# name, its bank and page on three lines of legend with room round them, and
# the envelope window carries a curve with three values along its foot. Both
# were half this and both were the thing on the panel you actually read.
#
# **Sized on the part, not on the sweep.** 560 x 132 came from sweeping the
# display against a hole in the 900 mm band, and both the band and its hole are
# gone — a sweep's answer dies with its objective. The hardware's number
# survives instead: the two Stage 4 displays are one OLED part. Measured
# 2026-08-19 as dark components against the caps in the same frame (a cap is
# 24 mm wide): `stage4_program.webp`, seven isolated caps at 157..160 px,
# median 159 -> 6.625 px/mm, display 554 x 286 px = 83.6 x 43.2 mm; and
# `stage4_synth.webp`, caps 76..81 px, median 80 -> 3.33 px/mm, display
# 268 x 145 px = 80.5 x 43.5 mm. The two frames agree within 4 %; the cleaner
# isolation (program) sets the number, on the grid.
DISPLAY_MAIN = (84.0, 43.5)    # the browser, and it is what picks a program
DISPLAY_ENV = (84.0, 43.5)     # the same physical part on the synth section

# **The grid.** Every space on this panel is a multiple of one number, and the
# number is not invented: `GAP` is the 1.5 mm measured between two caps on the
# hardware. A layout whose gutters are 1.6 here, 2.5 there and 4.0 somewhere
# else reads as unresolved however carefully each one was chosen, and those
# three numbers were each chosen carefully.
#
# So there are four spacings and nothing else, and each is a whole number of
# the measured gap. Anything that wants a fifth is a question about the layout,
# not about a number.
# **The grid, and it is the measured gap.** Every footprint on this panel is a
# whole number of `GRID`, and every gap is too, so every plate edge and every
# packing boundary lands on the same lattice by construction — not by snapping
# afterwards, which can only be done by moving something into something else.
# Footprints round **up**: a cell can gain a fraction of a millimetre and never
# lose one, so no clearance this file guarantees can be eaten by the grid.
#
# `PLATE_GRID` is the coarse one. A plate's own size lands on 6 mm, which is
# four of the fine grid, so plate edges line up across the panel at a pitch the
# eye can actually see — 1.5 mm is fine enough to be invisible as alignment.
GRID = GAP
PLATE_GRID = GAP * 4

STEP = GAP                      # 1.5 mm — the measured gap between two caps
TIGHT = STEP * 1                # inside a cluster: caps, a part and its legend
SNUG = STEP * 2                 # a part and something it belongs to
NEAR = STEP * 4                 # between stacked cells
WIDE = STEP * 6                 # between packed columns, and panel margins

# **The spacing rules, by role.** One value per relationship, and a site never
# picks its own. This is the table to argue with — every gap on the panel is one
# of these six and nothing composes a distance by hand.
#
#   SECTION_PAD   inside a panel, and between its bands
#   BLOCK_GAP     between blocks, and between the roles inside one
#   CONTROL_GAP   between two controls doing the same job — knob to knob
#   CLUSTER_GAP   between two caps that act as one control
#   LABEL_GAP     a part to its own legend
#   LIST_PITCH    one lamp-and-name to the next
SECTION_PAD = WIDE
BLOCK_PAD = NEAR
# MOD 1's bottom rule to MOD 2's top rule is 7 px on the same frame, **2.0 mm**
# — a third of what this was.
#
# **Scaled by the legend, because that is what it absorbs.** A knob's cell is
# the knob and its caption overhangs, which is a decision this file records
# twice; the gap beside it is what the overhang lands in. This panel's legend
# is 1.55x the hardware's, so its captions overhang 1.55x further and the
# hardware's own 2.0 mm collides — measured: DRY / WET against ROOM 1 at
# -1.98 mm, FEEDBACK against DRY / WET at -1.96, and DRY / WET out of REVERB's
# box altogether. 2.0 x LEGEND / 2.90 is the same gap in the same units.
# **And it cannot be taken, which is the finding.** A caption overhangs its
# knob's cell by half the difference between them: DRY / WET is 26.6 mm of ink
# on a 17.3 mm knob, so 4.65 mm hangs out each side and the neighbouring block
# has to be at least that far away. The hardware's 2.0 mm works there because
# its legend is 2.90 mm and its captions barely overhang; ours is 4.50 and they
# overhang by a quarter of a cap. Scaling the gap by the legend — 3.1 mm — is
# not enough either: measured, DRY / WET still lands on ROOM 1 at -1.98 mm.
#
# Applied for the same reason: with the caption inside its cell there is no
# overhang for this gap to absorb.
BLOCK_GAP = 2.0
CONTROL_GAP = SNUG
CLUSTER_GAP = TIGHT
LABEL_GAP = TIGHT
# Two blocks each carrying their own edge can touch — Discovery's density
# comes from that more than from anything else.
BLOCK_BUTT = TIGHT

LEGEND_GAP = TIGHT              # a part to its own legend
# **And one that was too tight.** A lamp's right edge to its name's first ink
# measures 3.02 and 3.73 mm on `stage4_piano.webp` — median 3.4 against the
# 1.5 typed here, so the panel was crowding the one gap the hardware is
# generous with. Measuring cuts both ways.
TEXT_GAP = 3.4                  # a lamp to its name
LAMP_ROCKER_GAP = SNUG          # a rocker to the lamps either side of it
FADER_LADDER_GAP = SNUG         # a fader to its ladder
ROW_GAP = NEAR
COL_GAP = WIDE
# **Measured at last, by `tools/spacing_check.py`.** Every part on this panel
# carried a provenance comment and none of the space between them did — `NEAR`,
# `SNUG` and the four gaps below were typed. They are what decides how much
# metal sits between two controls, so they are what decides the panel's
# density, and eleven swept levers failed to move it because not one of them
# touched a measured number.
#
# Read off `stage4_layer_effects.webp` against the standard cap in the same
# frame, at 3.542 px/mm: MOD 1's rule to the first ink inside it is 13 px,
# **3.7 mm**, where this was 6.0.
#
# Applied, once a knob's cell was widened to hold its caption — see `c_knob`.
BOX_PAD = 3.7
BOX_TITLE_TOP = TIGHT
# **A title is ranged on its block's own content, not on the block's edge.**
# It was `SNUG` — 3.0 mm — while the content is inset by `BOX_PAD` at 6.0, so
# every one of the panel's 33 blocks printed its name 3 mm to the left of the
# first thing under it, and six of them 8.7 mm because their leftmost part is a
# knob whose body sits in from its cell. `tools/align_check.py` counted 33 of
# 33 and that is what a reader reads as things floating: a caption that belongs
# to nothing directly below it.
BOX_TITLE_SIDE = BOX_PAD
BOX_TITLE_GAP = SNUG
PANEL_PAD = WIDE
PANEL_TITLE_H = HEADING + 2 * TIGHT + NEAR   # the header tab, then air

# A lamp column's pitch is set by the taller of the lamp and the name beside it,
# not by the lamp — which is what put six legends 0.8 mm apart in v24.
LAMP_PITCH = max(LAMP, LEGEND) + SNUG

# Metric scale for measuring text, deliberately finer than any render scale so
# the reserved box does not move when the mockup is rendered at a new size.
METRIC = 32.0

def on_grid(v, grid=None):
    """Round a footprint **up** to the grid."""
    grid = GRID if grid is None else grid
    return math.ceil(v / grid - 1e-9) * grid


items = []
silks = []


# ---------------------------------------------------------------------------
# The face, and its cap height
# ---------------------------------------------------------------------------

_faces = {}
_lines = {}


# **The face is a narrow grotesque, and that is a reading rather than a taste.**
# Every legend on the four photographs is condensed — a Nord fits STRING RES and
# ARPEGGIATOR/GATE into a cap's width, which a normal-width face cannot do at
# any size that stays legible. Arial Narrow is a stand-in for whatever Clavia
# actually uses, and it buys 18 % of width back over Arial on the same word,
# which the packer spends on density rather than on air.
FAMILY = {(False, False): 'ARIALN.TTF', (True, False): 'ARIALNB.TTF',
          (False, True): 'arial.ttf', (True, True): 'arialbd.ttf'}


def face(px, bold=False, wide=False):
    px = max(6, int(round(px)))
    key = (px, bold, wide)
    if key not in _faces:
        for name in (FAMILY[(bool(bold), bool(wide))],
                     'arialbd.ttf' if bold else 'arial.ttf'):
            try:
                _faces[key] = ImageFont.truetype(name, px)
                break
            except OSError:
                pass
        else:
            raise SystemExit('no Arial on this machine; the silkscreen metrics '
                             'and the drawing would disagree silently')
    return _faces[key]


def _cap_ratio(bold):
    """Read the face's cap height off the face rather than assuming 0.72."""
    box = face(400, bold).getbbox('H')
    return (box[3] - box[1]) / 400.0


CAP_RATIO = (_cap_ratio(False), _cap_ratio(True))


def em_for(cap_mm, bold=False):
    return cap_mm / CAP_RATIO[bool(bold)]


NUMERAL = 3.40                  # the printed 0..10 ring round a knob
SWEEP = 300.0                   # degrees, and knob.py's strip already sweeps it
# **Ticks, not numerals, round a value knob** — ruled by the user 2026-08-20.
# The 0..10 ring is what made every knob cell wide enough to carry a two-digit
# number at the arc's widest point; a tick is a hairline just off the body, so
# the cell shrinks to the body plus the tick's own reach and the whole section
# tightens toward the hardware's width. Drawn by each renderer from the knob's
# own `scale` flag — the mockup here, `panel.py` on the sheet, `PanelPainter`
# in the plugin — so nothing new is emitted into the table.
SCALE_TICKS = 11                # one per 0..10 position, over the 300 deg sweep
TICK_GAP = 0.6                  # mm, body edge to a tick's inner end
TICK_LEN = 1.6                  # mm, a tick's length
TRACK_TITLE = 0.55              # a group title is letterspaced on the hardware


def text_ink(text, cap_mm=LEGEND, bold=False, track=0.0):
    """Ink box of *text* in mm: ``(dx, dy, w, h)``.

    ``dx, dy`` is the ink's offset from the origin PIL draws at with
    ``anchor='la'``, so a caller wanting ink at ``(x, y)`` draws at
    ``(x - dx, y - dy)``. Everything downstream reserves the ink box, which is
    why a legend with no descender takes exactly its cap height.
    """
    if not text:
        return (0.0, 0.0, 0.0, 0.0)
    f = face(em_for(cap_mm, bold) * METRIC, bold)
    x0, y0, x1, y1 = f.getbbox(text)
    w = (x1 - x0) / METRIC + track * max(0, len(text) - 1)
    return (x0 / METRIC, y0 / METRIC, w, (y1 - y0) / METRIC)


def text_size(text, cap_mm=LEGEND, bold=False, track=0.0):
    _, _, w, h = text_ink(text, cap_mm, bold, track)
    return (w, h)


def line_h(cap_mm=LEGEND):
    """The height a single line of silkscreen **reserves**, which is its cap
    height and not its ink.

    Ink varies with the glyphs: DRY / WET carries a slash that reaches below the
    baseline and AMOUNT does not, so reserving the measured ink made a knob cell
    0.4 mm taller in one effect block than in the next and every rank below it
    drifted. A line is a line. The ink is still what `layout_check` compares,
    so the slash is still checked — it is only the *reservation* that is
    constant, which is what a baseline grid is for.

    Measured off the face rather than set to the cap height, because a round
    letter overshoots it: PIANO and BYPASS stand 0.16 mm taller than HEAVY in
    Arial Narrow, which is 3 % and was enough to eat a fifth of the 1.5 mm the
    legend is meant to clear the cap below by.
    """
    key = round(cap_mm, 3)
    if key not in _lines:
        f = face(em_for(cap_mm) * METRIC)
        box = f.getbbox('HO')
        _lines[key] = (box[3] - box[1]) / METRIC
    return _lines[key]


# ---------------------------------------------------------------------------
# Primitives — they take centres and emit; nothing here decides a position
# ---------------------------------------------------------------------------

def add(kind, **fields):
    fields['kind'] = kind
    items.append(fields)
    return fields


def sil(text, x, y, cap=LEGEND, bold=False, track=0.0, owner=None):
    """Record one piece of silkscreen by its **ink** rect, top-left at x, y."""
    if not text:
        return None
    w, h = text_size(text, cap, bold, track)
    entry = {'text': text, 'x': x, 'y': y, 'w': w, 'h': h,
             'cap': cap, 'bold': bold, 'track': track, 'owner': owner}
    silks.append(entry)
    return entry


def panel(name, x, y, w, h, tone='slate'):
    """A band. **Not drawn** — it positions its blocks and nothing else.

    Nodal draws no band at all: every plate sits straight on the red. This panel
    keeps the band as a name, silkscreened on the body beside its blocks, because
    PIANO and SYNTH are two engines and the eye needs to know which plates belong
    to which. Its plate is gone.
    """
    add('panel', id=name, x=x, y=y, w=w, h=h, tone=tone)
    # **The name rides a pale tab, which is what a Nord does.** Six photographs
    # over four instruments — `ns4_piano.jpg`, `NP6_piano1.jpg`,
    # `ne7_pianocrop.jpg`, the two Stage 3 frames and `stage4_piano.webp` — set
    # the section name in a small light plate at the band's top left rather
    # than printing it on the metal. Printed bare it reads as a caption over a
    # picture; on its own tab it reads as a label the instrument carries.
    # **The tab sits inside its band, and the name sits inside the tab.** Placed
    # from the name's own position minus its padding, the plate's top edge
    # landed 1.05 mm *above* the band — TIGHT is 1.5 and the padding 2.55 — so
    # the red chassis cut it, which is what the user saw. The tab is placed
    # first now and the name follows it.
    tw, th = text_size(name, HEADING, True, TRACK_TITLE)
    pad_x, pad_y = HEADING * 0.55, HEADING * 0.34
    tab_x, tab_y = x + PANEL_PAD, y + TIGHT
    add('tab', id=f'{name}.tab', x=tab_x, y=tab_y,
        w=tw + pad_x * 2, h=th + pad_y * 2)
    sil(name, tab_x + pad_x, tab_y + pad_y, HEADING, True, TRACK_TITLE,
        owner=f'{name}.tab')


def box(title, x, y, w, h, plate=False, rule=False):
    """A block: **one grey plate on the red body**, its name printed inside it.

    Read off Nodal Red 2X, which the user pointed at and which is on their
    screen. Its whole panel is red carrying grey-blue plates — `lfo 1`,
    `oscillators`, `amplifier`, `filter` — with the name in small type at the
    plate's top left and *nothing else structural inside*. No title bar, no rule
    around a sub-group, no box within a box.

    **That is one level of grouping where this panel had three**: red body, grey
    band panel, ruled box, control. Nodal has red body, grey plate, control. The
    middle level was doing no work the eye could use and was most of what made
    this read as a dashboard rather than as an instrument.

    So the band is no longer drawn — it stays as the row that positions its
    blocks — and `plate` no longer picks a treatment, because there is only one.
    """
    add('plate', id=title, x=x, y=y, w=w, h=h, label=title)
    # **A rule round the compound groups, and only those.** `ns4_piano.jpg` and
    # `NP6_piano1.jpg` draw a thin light rounded outline round PIANO SELECT and
    # nothing else on the section — ACOUSTICS, KB TOUCH and TIMBRE are bare.
    # What the two ruled groups have in common is that they are *compound*: a
    # selector, the knob that names what it selected, and the button that opens
    # the list. That is the distinction the plate-versus-rule treatment used to
    # carry and lost, and the photographs put it back on a footing.
    if rule:
        add('rule', id=f'{title}.rule', x=x, y=y, w=w, h=h)
    sil(title, x + BOX_TITLE_SIDE, y + BOX_TITLE_TOP, LEGEND, True, TRACK_TITLE)
    SMALLEST.append((w, h))


def knob(id, x, y, label='', large=False, scale=True):
    return add('knob', id=id, x=x, y=y, d=KNOB_LARGE if large else KNOB,
               label=label, scale=scale, measured=not large)


def button(id, x, y, label='', tint='black', turned=False):
    w, h = (CAP[1], CAP[0]) if turned else CAP
    return add('button', id=id, x=x, y=y, w=w, h=h, label=label, tint=tint,
               orientation='portrait' if turned else 'landscape')


def lamp(id, x, y, label='', hue='red', shape='round', d=LAMP, owner=None):
    """An indicator. Round beside a name, or a **triangle on a rocker's face**.

    The triangle is not decoration on top of a lamp: on the hardware it *is*
    the lamp, and the rocker it sits on is the switch that steps to it. So it
    stays a lamp opening — the plugin lights it, `emit_layout` publishes it as
    the same parameter it always was — and only its shape and its owner change.

    `owner` is what keeps the pair on one face from reading as a collision:
    `layout_check` exempts two rectangles that declare the same owner, and two
    marks 1.8 mm apart on a 11.4 mm cap are placed against each other on
    purpose.
    """
    return add('lamp', id=id, x=x, y=y, d=d, label=label, hue=hue,
               shape=shape, owner=owner)


def rocker(id, x, y, label=''):
    return add('rocker', id=id, x=x, y=y, w=ROCKER[0], h=ROCKER[1], label=label)


def fader(id, x, y, label=''):
    return add('fader', id=id, x=x, y=y, w=FADER[0], h=FADER[1], label=label)


def ladder(id, x, y):
    # **14, measured.** Counting lit-and-dark runs on the photographs gave 4, 7
    # and 9 on ladders of one length — a ladder half lit merges its cells into
    # one run — so it is read as a *pitch* instead, by autocorrelating the
    # ladder's own luminance profile: the cells repeat whether they are lit or
    # not. `tools/fader_check.py` reads 14.2 over its length, 13.7 to 14.7 over
    # four ladders. The 11 that stood here came from nobody.
    return add('ladder', id=id, x=x, y=y, w=LADDER[0], h=LADDER[1], segments=14)


def display(id, x, y, w, h):
    return add('display', id=id, x=x, y=y, w=w, h=h)


# ---------------------------------------------------------------------------
# The algebra: a cell knows its footprint, and only cells know positions
# ---------------------------------------------------------------------------

class Cell:
    """A rectangle of panel that knows how to fill itself.

    ``place(x, y)`` is given the **top-left of the footprint**, and the
    footprint includes the silkscreen. That is the whole trick: a knob is 17.3
    mm of hole and 24 mm of cell, so nothing can be packed against it in the
    space its own legend occupies.
    """

    # `title` is the block's own name where it has one, so an arrangement can
    # ask for a block by the word printed on it rather than by its index in
    # whatever list built it. Everything else is anonymous and stays None.
    __slots__ = ('w', 'h', 'place', 'grow', 'anchor', 'title')

    def __init__(self, w, h, place, grow=None, anchor='centre', title=None):
        self.w = on_grid(w)
        self.h = on_grid(h)
        self.place = place
        # **How this cell sits when a slot is wider than it is.** A knob centres
        # in its slot; a lamp column does not. Its lamps are the left edge of a
        # line that reads rightwards, so centring it puts the lamps of four
        # identical plates at four different x — which is what happened, and
        # what made the caps line up while the lamps did not.
        self.anchor = anchor
        self.title = title
        # How a cell answers "be at least this big". A part cannot grow — a cap
        # is 24 x 13 — so the default keeps its own size and lets the packer
        # centre it in the space. A pale box can, and does, which is what makes
        # six effect blocks one shape instead of six.
        self.grow = grow or (lambda w, h: self)


def _uniform(cells):
    w = max(c.w for c in cells)
    h = max(c.h for c in cells)
    return [c.grow(w, h) for c in cells]


def col(*cells, gap=ROW_GAP, align='left', uniform=False):
    cells = [c for c in cells if c is not None]
    if uniform:
        cells = _uniform(cells)
    w = max(c.w for c in cells)
    # A column offers its width to the rows that asked for it — the justified
    # ones, which put their tail on the edge. Everything else keeps its own
    # size: a box offered a width it did not need becomes an empty box.
    cells = [c.grow(w, c.h) if c.anchor == 'stretch' else c for c in cells]
    h = sum(c.h for c in cells) + gap * (len(cells) - 1)

    def place(x, y):
        cy = y
        for c in cells:
            cx = x if align == 'left' else x + (w - c.w) * 0.5
            c.place(cx, cy)
            cy += c.h + gap

    # A column passes a width down to its rows. Without it a justified row
    # inside a box never learns the box grew, and its tail stops short of the
    # edge it is supposed to sit on.
    return Cell(w, h, place, anchor='left',
                grow=lambda gw, gh: col(*[c.grow(gw, c.h) for c in cells],
                                        gap=gap, align=align))


def spread(*cells, h, gap=ROW_GAP, align='left'):
    """A column asked to stand a stated height: the slack goes into its
    gutters, evenly.

    This is the hardware's own habit, not an invention — `stage4_piano.webp`
    spaces its right-hand groups down the section so the column ends where the
    fader column does. It is not the box inflation this file refused three
    times: the boxes keep their size and the *distance between groups* carries
    the difference, which is what a photograph of a Nord shows between groups.
    The caller owns the arithmetic that keeps each gutter under the hole
    threshold; `layout_check` reports it when that fails."""
    cells = [c for c in cells if c is not None]
    n = len(cells) - 1
    slack = h - sum(c.h for c in cells) - gap * n
    if n > 0 and slack > 0:
        gap += slack / n
    return col(*cells, gap=gap, align=align)


def row(*cells, gap=COL_GAP, align='top', uniform=False, fill=0.0):
    """Pack left to right. `fill` is a band width to spend: the slack goes
    into the boxes rather than into the gutters, because the gutters are the
    grid and six blocks stopping at two thirds of a panel is what a band of
    unfilled grid looks like."""
    cells = [c for c in cells if c is not None]
    if uniform:
        cells = _uniform(cells)
    # `fill` is accepted and ignored. It used to spend a band's slack by
    # growing the boxes, which is not filling a band — it is manufacturing
    # whitespace inside every box on it, and it made a six-block band of
    # 125.8 x 108.8 mm boxes holding two knobs, a rocker and a cap each. A band
    # with room left over is a band whose content is not finished; the answer is
    # the content, or a shorter panel, never a bigger empty box.
    w = sum(c.w for c in cells) + gap * (len(cells) - 1)
    h = max(c.h for c in cells)

    def place(x, y):
        cx = x
        for c in cells:
            cy = y if align == 'top' else y + (h - c.h) * 0.5
            c.place(cx, cy)
            cx += c.w + gap

    return Cell(w, h, place)


def stretch(cell, w, align=None):
    """Hold a cell at a stated width so the same column starts at the same x in
    every box beside it.

    `rank` does this for heights; this is its other half, and its absence was a
    real defect. Four plates of identical size held a lamp column and a cap
    each, and because the longest name in each differed — STRING RES against
    BRIGHT against 3 — centring dumped the difference into the margins and put
    the four caps at 66.9, 60.1, 59.0 and 50.9 mm from their own left edge.
    Sixteen millimetres of spread inside frames that lined up exactly, which
    reads worse than frames that do not line up at all.
    """
    if cell.w >= w - 1e-9:
        return cell
    align = align or cell.anchor
    if align == 'left':
        return Cell(w, cell.h, lambda x, y: cell.place(x, y), anchor=align)
    return Cell(w, cell.h,
                lambda x, y: cell.place(x + (w - cell.w) * 0.5, y), anchor=align)


def ranked(cells, align=None):
    """Stretch a list of cells to their common width."""
    w = max(c.w for c in cells)
    return [stretch(c, w, align) for c in cells]


def slots(instances):
    """Give every instance of a repeated pattern the **same** internal grid.

    `instances` is a list over instances of a list of cells forming one rank —
    six effect blocks' knob rows, say. Column *i* takes the widest cell *i* over
    all instances, so the third block's first knob sits exactly where the first
    block's does.

    **This is the mechanism, and it replaces guessing per site.** `uniform` and
    `rank` equalise the frame a pattern sits in; they do nothing about what is
    inside it, and a centred cell redistributes any width difference into its
    own margins. Six effect blocks of identical size held their first knob at
    47.07, 45.90 and 46.57 mm, their rocker across 5.4 mm of spread, and their
    rows drifting 0.4 mm in y — because DRY / WET is wider than RATE. Nothing
    about that was decided; it was arithmetic nobody had constrained.

    A repeated pattern gets built once with declared slots and filled per
    instance. Not equalised afterwards.
    """
    n = len(instances[0])
    widths = [max(inst[i].w for inst in instances) for i in range(n)]
    return [[stretch(c, widths[i]) for i, c in enumerate(inst)]
            for inst in instances]


def same(cells, align=None):
    """One rank of a repeated pattern: common width *and* common height, so the
    rank sits at the same y in every instance as well as the same x."""
    w = max(c.w for c in cells)
    h = max(c.h for c in cells)
    return [rank(stretch(c, w, align), h) for c in cells]


def justified(head, tail, gap=CONTROL_GAP):
    """Head flush left, tail flush right, the slack between them.

    A stepper belongs at its plate's edge, the same distance in on every plate.
    Packed after its list it lands wherever the list happens to end, so four
    plates of one width had their caps at four depths — which reads as four
    buttons dropped where they fell.
    """
    # The tail is placed on the row's **true** extent, not on the cell's width.
    # A Cell rounds its footprint up to the grid, and a tail placed at
    # `x + self.w - tail.w` inherits that rounding — which walked five ON caps
    # off the line the sixth sat on, by exactly the 1.5 mm they had each gained.
    extent = head.w + gap + tail.w
    h = max(head.h, tail.h)

    def place(x, y):
        # Both hang from the top, not from the middle. Centred, a tail beside a
        # taller head sits at half the difference — six ON caps at six heights,
        # because six blocks hold different numbers of names.
        head.place(x, y)
        tail.place(x + extent - tail.w, y)

    # Marked `stretch`, which is what a column offers its width to. A box is
    # not: offered the width of the display row below it, PRESET LIBRARY grew
    # into a title bar across half the band with two caps in it.
    return Cell(extent, h, place, anchor='stretch',
                grow=lambda gw, gh: justified(head, tail,
                                              max(gap, gw - head.w - tail.w)))


def band(cells, width=0.0, gap=None):
    """Lay a band's plates: **one height, and the width spent.**

    Two rules, and both are the answer to empty panel rather than to a
    misalignment. A band is as tall as its tallest plate, so any plate shorter
    than that leaves red under it — they take the band's height instead. And a
    band that stops short of its own edge leaves red beside it, so the leftover
    width goes into the plates that can take it.

    This is the same treatment the effects band already had; nothing else on the
    panel had it, which is where the rest of the emptiness was.
    """
    # Pass one measures; only pass two spends. Filling to the measuring pass's
    # 4000 mm made the panel 4000 mm wide, which is the two-pass fit's one
    # sharp edge: whatever a band is told in pass one, it is told again.
    gap = BLOCK_BUTT if gap is None else gap
    if MEASURING:
        width = 0.0
    cells = [c for c in cells if c is not None]
    # Heights are **not** equalised either, for the same reason widths are not
    # spent: a plate stretched to a band's height is a plate with empty metal
    # under its content. HOSTED, MASTER and UTILITY each came out three times
    # taller than what they hold. Plates keep their own height and hang from the
    # top of the band; a short one leaves red under it, and a real instrument
    # does too. What fills a band is stacking, not stretching.
    # `width` is accepted and not spent. Growing plates to fill a band is how
    # PRESET LIBRARY became a title bar with two caps under it and SYNTH SELECT
    # a plate half of which was empty — the same mistake, made twice, and it is
    # written in this file both times. A band that stops short of its edge is a
    # band whose *content* stops short; the answer is what is on it, or a
    # narrower panel.
    return row(*cells, gap=gap, align='top')


def wrap(cells, width, gap=None):
    """Pack plates into rows of at most `width`, greedily, and stack the rows.

    **This is what a front panel does and what this composer did not.** Every
    band used to be as wide as its own content and the panel as wide as the
    widest band, so the two narrow bands rendered the difference as bare
    chassis: plates covered 32.4 % of the face where Discovery and Nodal cover
    nearly all of it. The width is a decision now and a band fills it, taking as
    many rows as that needs.
    """
    gap = BLOCK_BUTT if gap is None else gap
    cells = [c for c in cells if c is not None]
    rows, line, used = [], [], 0.0
    for c in cells:
        step = c.w if not line else gap + c.w
        if line and used + step > width:
            rows.append(line)
            line, used = [c], c.w
        else:
            line.append(c)
            used += step
    if line:
        rows.append(line)
    return col(*[row(*r, gap=gap, align='top') for r in rows],
               gap=BLOCK_BUTT, align='left')


def into_columns(cells, height, gap=None):
    """Pack plates into **columns** of at most `height`, then place the columns
    left to right.

    This is how both references are actually built. Nodal stacks `lfo 1`,
    `lfo 2` and `mod env` into one column the height of `oscillators` beside it;
    Discovery stacks `AMPLITUDE` over `FILTER` beside a taller `OSCILLATORS`.
    Rows fill a band's width and leave red under every plate shorter than the
    tallest — which is most of them, and which is why this panel still showed
    two thirds chassis after its rows were made to fill.

    A column is filled until the next plate would overflow the band, then a new
    column starts. Nothing is stretched: what fills the band is **stacking**,
    which is the one thing this file has said three times and not done.
    """
    gap = BLOCK_BUTT if gap is None else gap
    return row(*[col(*c, gap=gap, align='left')
                 for c in _pack_columns(cells, height, gap)],
               gap=gap, align='top')


def _pack_columns(cells, height, gap):
    """Greedy fill: a column takes plates until the next would overflow."""
    cells = [c for c in cells if c is not None]
    cols, line, used = [], [], 0.0
    for c in cells:
        step = c.h if not line else gap + c.h
        if line and used + step > height:
            cols.append(line)
            line, used = [c], c.h
        else:
            line.append(c)
            used += step
    if line:
        cols.append(line)
    return cols


def fit_columns(cells, width, gap=None):
    """Pack into columns, choosing the column height that makes the band fit.

    The height target is not a number anyone picks: it starts at the tallest
    plate — a column must hold at least that — and grows a grid step at a time
    until the packed columns fit the band's width. First height that fits wins,
    so the band is as short as it can be while filling its width.

    What comes back **spreads** rather than packs left: see `_tiled`.
    """
    gap = BLOCK_BUTT if gap is None else gap
    cells = [c for c in cells if c is not None]
    # **The band's height is what is minimised, and that is the whole of it.**
    # The plates are what they are, so their total area is fixed; a band is
    # `width x height`, and the bare metal on it is that rectangle less the
    # plates. With the width chosen, the only number left to fight over is the
    # height, and the shortest band that still fits the width is the emptiest
    # one there is.
    #
    # Two packings at that height, and they answer different questions. The
    # first merges as hard as it legally can — that is the feasibility test,
    # "can this height fit the width at all". The second merges as little as it
    # can get away with, because merged columns are what leaves width unspent:
    # nine plates packed into five columns held 738 mm of a 942 mm band and put
    # the other 204 into four gutters of 51.
    limit = max(c.h for c in cells)
    for _ in range(64):
        tight = _merge(cells, limit, gap)
        if _packed_w(tight, gap) <= width:
            loose = _merge(cells, limit, gap, stop=width)
            # Cheapest-first can dead-end: three cheap merges make a column too
            # tall for the fourth, and the pack stops 15 mm over the band with
            # no legal move left. The tight packing at the same height is known
            # to fit, so it is the floor rather than an overflow.
            return _tiled(loose if _packed_w(loose, gap) <= width else tight,
                          width, 0.0, gap)
        limit = on_grid(limit + PLATE_GRID, PLATE_GRID)
    return _tiled([[c] for c in cells], width, 0.0, gap)


def _merge(cells, limit, gap, stop=None):
    """Adjacent columns merge until the pack fits `stop`, or as far as it can.

    Only **adjacent** ones: the order of a band is the order it reads in, and
    STORE landing between MASTER and MODE because they happened to pack well is
    not a layout anyone decided. A merge costs the narrower of the two lanes,
    so `stop` takes the cheapest merge available and merging-to-fit takes the
    dearest.
    """
    cols = [[c] for c in cells]
    while stop is None or _packed_w(cols, gap) > stop:
        best = None
        for i in range(len(cols) - 1):
            if _col_h(cols[i], gap) + gap + _col_h(cols[i + 1], gap) > limit + 1e-9:
                continue
            loss = min(_lane(cols[i]), _lane(cols[i + 1]))
            key = loss if stop is not None else -loss
            if best is None or key < best[0]:
                best = (key, i)
        if best is None:
            break
        i = best[1]
        cols[i:i + 2] = [cols[i] + cols[i + 1]]
    return cols


def _lane(col):
    return max(c.w for c in col)


def _col_h(col, gap):
    return sum(c.h for c in col) + gap * (len(col) - 1)


def _packed_w(cols, gap):
    return sum(_lane(col) for col in cols) + gap * (len(cols) - 1)


def _gutters(sizes, extent, gap, cap):
    """Gutters that share a band's slack, in grid steps, none past `cap`.

    **Distributing is not stretching, and the difference is the whole point.**
    Growing a plate to fill a band manufactures empty metal *inside* a group —
    made three times in this file and reverted three times. Moving the groups
    apart puts the same slack *between* them, where the hardware puts it: on
    the PIANO photograph ACOUSTICS, KB TOUCH and PIANO SELECT sit on bare metal
    with a gap between them, and nothing is stretched to touch.

    `cap` is where it stops, and it is not a taste: a gutter as wide as the
    smallest group on the panel **is a hole** by `layout_check`'s own
    definition, so distribution stops one grid step short of that.

    Tightening it further — to ink-to-ink, subtracting the padding either side
    — was tried and is worse: the columns then stop short of the band and the
    residue pools at one edge instead, which took PIANO's worst hole from 16.0
    to 21.8 %. Slack a band cannot place inside itself is better spread than
    collected. Whatever is
    left over is the band's content being short, and it stays at one edge —
    visible, and measured by the checker — rather than hidden in five gutters
    that each read as a seam.
    """
    n = len(sizes)
    if n < 2:
        return []
    slack = extent - sum(sizes) - gap * (n - 1)
    if slack <= 0.0:
        return [gap] * (n - 1)
    spend = min(slack, (cap - gap) * (n - 1))
    steps = int(spend / GRID + 1e-9)
    base, extra = divmod(steps, n - 1)
    return [gap + (base + (1 if i < extra else 0)) * GRID for i in range(n - 1)]


def _tiled(cols, width, height, gap):
    """Columns across the band, plates down each column, the slack between.

    Both axes, because a band leaves bare metal on both: a column shorter than
    its neighbour left a strip under it — 349 x 48 mm of it under PIANO, the
    biggest hole on the panel — and the band's own leftover width left 220 mm
    down the right of PROGRAM. Neither is a plate being too small; both are
    groups packed against each other at one corner of a rectangle sized for
    more than they are.

    The height is not known when the columns are packed — a band is measured
    before it is placed — so it arrives through `grow`, which is the same door
    every other cell answers a size on.
    """
    lanes = [max(c.w for c in col) for col in cols]
    packed_w = sum(lanes) + gap * (len(cols) - 1)
    packed_h = max(sum(c.h for c in col) + gap * (len(col) - 1) for col in cols)
    w = max(width, packed_w)
    h = max(height, packed_h)
    gx = _gutters(lanes, w, gap, HOLE_W - GRID)

    def place(x, y):
        cx = x
        for i, col in enumerate(cols):
            sizes = [c.h for c in col]
            gy = _gutters(sizes, h, gap, HOLE_H - GRID)
            cy = y
            for j, c in enumerate(col):
                c.place(cx, cy)
                cy += c.h + (gy[j] if j < len(gy) else 0.0)
            cx += lanes[i] + (gx[i] if i < len(gx) else 0.0)

    return Cell(packed_w if MEASURING else w, packed_h if MEASURING else h,
                place, anchor='left',
                grow=lambda gw, gh: _tiled(cols, gw, gh, gap))


def rank(cell, h):
    """Hold a cell at a stated height so the same control sits at the same
    height in every box beside it. COMP has no rocker; without this its ON cap
    rides two rows higher than the other five, and a row of ON caps that nearly
    lines up is worse than one that does not pretend to."""
    if cell.h >= h - 1e-9:
        return cell
    return Cell(cell.w, h, lambda x, y: cell.place(x, y + (h - cell.h) * 0.5),
                anchor=cell.anchor)


def boxed(title, inner, pad=BOX_PAD, min_w=0.0, min_h=0.0, plate=False,
          rule=False):
    """A pale sub-panel sized by what it holds, and never smaller.

    This is the fix for a box being shorter than the caps inside it — the box
    has no typed size. `grow` is what lets a row of them settle on one shape:
    the content stays where it was packed and the box extends under it.
    """
    tw = text_size(title, LEGEND, True, TRACK_TITLE)[0]
    th = line_h()
    w = max(inner.w + 2 * pad, tw + 2 * BOX_TITLE_SIDE, min_w)
    # On a rule the title straddles the top edge, so only its lower half is
    # inside; on a pale plate it sits wholly within, as the photographs show.
    head = BOX_TITLE_TOP + th + BOX_TITLE_GAP
    h = max(head + inner.h + pad, min_h)

    def place(x, y):
        box(title, x, y, w, h, plate, rule)
        # The content takes the box's full inner width rather than being
        # centred in it. A box that grows and centres its content moves every
        # part in it by half the growth, which is how a stepper that is meant to
        # sit 6 mm from its plate's edge ended up at 12.7 in the plate beside it.
        room = w - 2 * pad
        body = inner.grow(room, inner.h) if room > inner.w else inner
        # **Flush, not centred**, even when the box is wider than its content.
        # A title bar wider than what it titles is the common case — MORPH
        # ASSIGN and PRESET LIBRARY are both named longer than they are wide —
        # and centring the content there put it 6.92 and 7.42 mm from two edges
        # that every other block starts 6.00 from. Nothing chose 6.92.
        body.place(x + pad, y + head)

    w, h = on_grid(w, PLATE_GRID), on_grid(h, PLATE_GRID)
    return Cell(w, h, place, title=title,
                grow=lambda gw, gh: boxed(title, inner, pad, max(min_w, gw),
                                          max(min_h, gh), plate))


def caption(text, cap=LEGEND, bold=False):
    """Free silkscreen — a legend for a pair of parts rather than for one.

    **It centres on what it names.** A caption under two caps is the label of
    both, so flush-left under the pair reads as the label of the left one —
    OCTAVE looked like it belonged to the down cap alone. The column that holds
    a caption is the one place `align='centre'` is right, and it is right for
    the same reason flush is right everywhere else: the thing the eye lines up
    on is what the label refers to.
    """
    w, h = text_size(text, cap, bold)
    return Cell(w, h, lambda x, y: sil(text, x, y, cap, bold))


def spacer(w=0.0, h=0.0):
    return Cell(w, h, lambda x, y: None)


def chassis(inner, pad=NEAR):
    """Put a cell on a strip of the red body.

    The three focus caps are not part of any effect — they choose which section
    the whole band is editing. On the hardware they sit on the red chassis for
    exactly that reason, and a global control drawn like a local one is the kind
    of thing a panel gets judged on without anyone being able to say why.
    """
    w, h = inner.w + 2 * pad, inner.h + 2 * pad

    def place(x, y):
        add('chassis', id='fx.focus', x=x, y=y, w=w, h=h)
        inner.place(x + pad, y + pad)

    return Cell(w, h, place)


# ---------------------------------------------------------------------------
# Leaf cells
# ---------------------------------------------------------------------------

def dial_ticks(cx, cy, d):
    """The tick marks round a value knob, as (x0, y0, x1, y1) segments.

    One shared generator so the mockup, `panel.py` and `PanelPainter` draw the
    same crans from the same geometry — a knob's `scale` flag is all any of them
    needs. The arc is `knob.py`'s own 300 degrees with 0 at the lower left, so a
    tick lines up with the pointer at every value.
    """
    r0 = d * 0.5 + TICK_GAP
    r1 = r0 + TICK_LEN
    out = []
    for step in range(SCALE_TICKS):
        theta = math.radians(-SWEEP * 0.5 + step * SWEEP / (SCALE_TICKS - 1))
        s, c = math.sin(theta), math.cos(theta)
        out.append((cx + r0 * s, cy - r0 * c, cx + r1 * s, cy - r1 * c))
    return out


def _dial(id, cx, cy, d):
    """No silkscreen: a value knob's scale is ticks now, and the ticks are
    geometry each renderer draws from the knob's `scale` flag. Kept as the seam
    `c_knob` calls when `scale` is set, in case the arc ever needs a piece in the
    table again."""
    return None


def _dial_extent(d):
    """How much room a ticked knob needs: its body plus the tick's reach, the
    same on every side because a tick ring is symmetric. The 0..10 numerals this
    replaces reached `NUMERAL` further and made the cell wide enough to be most
    of why the effects section ran 80 mm over the hardware's width."""
    reach = d * 0.5 + TICK_GAP + TICK_LEN
    return reach, reach, reach


def _knob_cell_w(label, d, scale):
    """The width of a knob's cell: its ring if it has one, else its body, and
    never narrower than the caption it holds."""
    return max(2 * _dial_extent(d)[0] if scale else d, text_size(label)[0])


def _knob_inset(label, d, scale):
    """How far a knob's cell reaches left of the knob's own body.

    A knob is centred in a cell that is wider than it twice over: a ringed knob
    starts at the widest numeral on the arc, and a ringless one at whichever is
    wider, the body or the caption under it. Anything ranged flush with that
    cell is ranged on ink that is not the part — which is what put four shift
    lamps on lines their blocks do not have. Read off the same expression
    `c_knob` builds its width from, so a change to the numeral size, the sweep
    or the legend carries here without being typed twice.

    REVERB is the case that needed the second half: its knob is DRY / WET, a
    percentage, and this panel prints no ring on a blend — so its overhang is
    not the ring's 5.70 mm but the caption's 4.65.
    """
    return (_knob_cell_w(label, d, scale) - d) * 0.5


def c_knob(id, label='', large=False, scale=True):
    d = KNOB_LARGE if large else KNOB
    tw = text_size(label)[0]
    th = line_h()
    if scale:
        half_w, above, below = _dial_extent(d)
    else:
        half_w, above, below = d * 0.5, d * 0.5, d * 0.5
    # **A knob's cell is the knob, not its legend.** Widening it for a long word
    # made DRY / WET's cell 0.99 mm wider than RATE's and moved every knob after
    # it, so REVERB's second knob missed MOD 1's by exactly that. A legend wider
    # than its knob overhangs, centred, and `layout_check` still compares its
    # ink against everything around it.
    # **The cell is the knob, ringed or not.** Widening it to fit the word
    # underneath centres the body inside its own legend, so MODEL's knob sat
    # 7.57 mm from its box edge while every lamp above it sat at 6.00 — and the
    # eye lines up bodies, not the boxes nobody can see. The legend overhangs
    # instead, and `layout_check` still compares its ink with everything near
    # it, which is what keeps RELEASE off DECAY.
    # **The cell holds the caption now, and the objection to that is measured
    # rather than argued.** It was the knob alone, twice, on the grounds that a
    # wider cell centres the body inside its own legend and "the eye lines up
    # bodies". That is an alignment claim, and `tools/align_check.py` measures
    # alignment — lefts with lefts, middles with middles — so it can be tested
    # instead of asserted. What the narrow cell costs is the hardware's own
    # spacing: a caption overhanging by 4.65 mm forces `BOX_PAD` and
    # `BLOCK_GAP` to stay at 6.0 where `tools/spacing_check.py` measures 3.7
    # and 2.0. Holding the caption inside the cell is what lets those in.
    w = _knob_cell_w(label, d, scale)
    h = above + below + (LEGEND_GAP + th if label else 0.0)

    def place(x, y):
        cx, cy = x + w * 0.5, y + above
        knob(id, cx, cy, label, large, scale)
        if scale:
            _dial(id, cx, cy, d)
        if label:
            sil(label, x + (w - tw) * 0.5, y + above + below + LEGEND_GAP,
                owner=id)

    return Cell(w, h, place)


def c_button(id, label='', tint='black', turned=False, lamp_above=False):
    bw, bh = (CAP[1], CAP[0]) if turned else CAP
    tw, th = text_size(label)[0], line_h()
    w = max(bw, tw)
    top = (LAMP + LEGEND_GAP) if lamp_above else 0.0
    h = top + bh + (LEGEND_GAP + th if label else 0.0)

    def place(x, y):
        if lamp_above:
            lamp(f'{id}.lamp', x + w * 0.5, y + LAMP * 0.5)
        button(id, x + w * 0.5, y + top + bh * 0.5, label, tint, turned)
        if label:
            # **A caption declares its part.** Without it `align_check` sees
            # 188 legends of 295 and cannot ask whether a cap's own name sits
            # under the cap — which is the misalignment a reader finds first.
            sil(label, x + (w - tw) * 0.5, y + top + bh + LEGEND_GAP, owner=id)

    return Cell(w, h, place)


def c_lamp_column(prefix, names, hue='red'):
    tw = max(text_size(n)[0] for n in names)
    rows = [max(LAMP, line_h()) for _ in names]
    w = LAMP + TEXT_GAP + tw
    h = (len(names) - 1) * LAMP_PITCH + rows[-1]

    def place(x, y):
        for index, name in enumerate(names):
            cy = y + index * LAMP_PITCH + rows[index] * 0.5
            slug = f'{prefix}.{_slug(name)}'
            lamp(slug, x + LAMP * 0.5, cy, name, hue)
            th = text_size(name)[1]
            # **owned by its own lamp**, so the calque trace carries the name with
            # the indicator it labels instead of leaving it on the packed grid.
            sil(name, x + LAMP + TEXT_GAP, cy - th * 0.5, owner=slug)

    return Cell(w, h, place, anchor='left')


def c_lamp_row(prefix, names, hue='red'):
    """A horizontal run of indicator lamps, each named beneath it.

    The FX FOCUS column shows a section's layers as a row of lamps — PIANO A/B,
    SAMPLE A/B/C, the counts the user set for each section (ticket 05). This is
    `c_lamp_column`'s other axis: layer letters read left to right, and the lamps
    sit over them, not down a list.
    """
    cell_w = [max(LAMP, text_size(n)[0]) for n in names]
    pitch = max(cell_w) + SNUG
    w = (len(names) - 1) * pitch + cell_w[-1]
    h = LAMP + LEGEND_GAP + line_h()

    def place(x, y):
        for index, name in enumerate(names):
            cx = x + index * pitch + cell_w[index] * 0.5
            lamp(f'{prefix}.{_slug(name)}', cx, y + LAMP * 0.5, '', hue)
            tw = text_size(name)[0]
            sil(name, cx - tw * 0.5, y + LAMP + LEGEND_GAP)

    return Cell(w, h, place, anchor='left')


def c_switch_column(prefix, names, hue='red'):
    """A cap and a lamp per name, stacked — **switches, not a list.**

    `stage4_piano.webp` shows ACOUSTICS with **STRING RES and PED NOISE lit at
    the same time**, which no one-of-N control can be in. So they are three
    independent switches sharing a title, and the shape has to say so: a list
    has one cap for all of it, and this has one each.

    The hardware puts a single cap under ACOUSTICS and steps combinations with
    it. That order is not knowable from four photographs and a cycle nobody can
    predict is worse on a screen than three switches, so this is a **declared
    departure** — the same trade the legend size and the printed scale already
    made, legibility over density.
    """
    tw = max(text_size(n)[0] for n in names)
    row_h = max(LAMP, CAP[1], line_h())
    w = CAP[0] + SNUG + LAMP + TEXT_GAP + tw
    h = (len(names) - 1) * (row_h + TIGHT) + row_h

    def place(x, y):
        for index, name in enumerate(names):
            cy = y + index * (row_h + TIGHT) + row_h * 0.5
            slug = _slug(name)
            button(f'{prefix}.{slug}', x + CAP[0] * 0.5, cy)
            lx = x + CAP[0] + SNUG
            lamp(f'{prefix}.{slug}.lamp', lx + LAMP * 0.5, cy, '', hue)
            th = text_size(name)[1]
            sil(name, lx + LAMP + TEXT_GAP, cy - th * 0.5)

    return Cell(w, h, place, anchor='left')


def c_rocker(id, left, right, label=''):
    """The Stage's list selector: **one part**, its six lamps on its own face
    and the names in two columns either side of it.

    Ticket 19, ruled by the user 2026-08-18 after the four shapes were drawn at
    panel scale beside the photograph. The hardware's PIANO SELECT is one black
    rocker carrying three rows of two triangles, one lit; this panel had drawn
    a lamp column *and* a separate stepper cap, six times over — two parts where
    the instrument has one, which is a bigger visible difference than the lamp
    encoding ticket 17 argued about.

    **The width objection was real and it was measured wrong.** v25 dropped the
    two-column form because three names either side cost ~70 mm per block and
    six of those made the effects band the widest thing on the panel. What that
    argument never said is that the same block is *half the height*: three rows
    against six. Drawn at scale the two-column form is 64.8 x 25.2 mm against
    47.1 x 45.2 — 38 % wider and 44 % shorter, and the smallest of the four
    shapes by area. Width is still the scarce axis, so this is a trade rather
    than a free win, and `layout_check` is what says whether the packer can
    spend it.

    Every number on the face comes from `tools/rocker_check.py`, over five
    rockers in two photographs.
    """
    # **The list runs up the left column, and that is measured now.** Ticket 19
    # left this open because which half of a rocker steps forward is a
    # decision. It is not: `Stage3_Piano_Section_close.jpg`, `ns4_piano.jpg`
    # and `NP6_piano1.jpg` are three instruments over three generations and all
    # three read ELECTRIC / UPRIGHT / GRAND downward — the list's *first* entry
    # at the bottom, against the rocker's lower half.
    left, right = list(left)[::-1], list(right)
    rows = max(len(left), len(right))
    lw = max(text_size(n)[0] for n in left)
    rw = max(text_size(n)[0] for n in right)
    body_w, body_h = ROCKER
    mark_w, mark_h = body_w * ROCKER_MARK[0], body_w * ROCKER_MARK[1]

    # **The rocker's own pitch sets the rows, and the names follow it.** The
    # part is 22.6 mm of moulding with three marks on it; stretching the rows
    # to this panel's 8.0 mm lamp pitch would stretch the *part*, and the part
    # is measured. A 5.16 mm line in a 7.57 mm pitch clears its neighbour by
    # 2.4 mm, which is over `layout_check`'s 1.5 mm touch.
    pitch = body_h * ROCKER_PITCH
    list_h = (rows - 1) * pitch + line_h()
    body = max(list_h, body_h)
    lh = line_h()
    w = lw + TEXT_GAP + body_w + TEXT_GAP + rw
    h = body + (LEGEND_GAP + lh if label else 0.0)

    def place(x, y):
        rx = x + lw + TEXT_GAP
        rocker(id, rx + body_w * 0.5, y + body * 0.5, label)
        top = y + (body - list_h) * 0.5
        # the marks sit in from the rocker's edges, and their pair leaves a
        # gutter down the middle: margin, mark, gap, mark, margin
        cx = {'l': rx + body_w * ROCKER_MARGIN + mark_w * 0.5,
              'r': rx + body_w * (1.0 - ROCKER_MARGIN) - mark_w * 0.5}
        for index in range(rows):
            cy = top + index * pitch + lh * 0.5
            for side, names in (('l', left), ('r', right)):
                if index >= len(names):
                    continue
                name = names[index]
                lamp(f'{id}.{_slug(name)}', cx[side], cy, name,
                     shape=f'tri-{side}', d=max(mark_w, mark_h), owner=id)
                nw, nh = text_size(name)
                # the left column is set against the rocker, so it is ranged
                # right; the right column is ranged left. The names point at
                # the triangle that points at them.
                tx = rx - TEXT_GAP - nw if side == 'l' else rx + body_w + TEXT_GAP
                sil(name, tx, cy - nh * 0.5, owner=id)
        if label:
            sil(label, x + (w - text_size(label)[0]) * 0.5,
                y + body + LEGEND_GAP, owner=id)

    return Cell(w, h, place, anchor='left')


def c_fader(id, label=''):
    tw, th = text_size(label)[0], line_h()
    # **The knob's width, not the slot's.** The slot is 4.5 mm and the knob that
    # runs in it is 16.6, so a cell sized on the cut packs its neighbour into
    # the travel — the one place on this panel where the opening and the
    # footprint are not the same rectangle.
    body_w = FADER_KNOB[0] + FADER_LADDER_GAP + LADDER[0]
    body_h = max(FADER[1], LADDER[1])
    w = max(body_w, tw)
    h = body_h + (LEGEND_GAP + th if label else 0.0)

    def place(x, y):
        inner = x + (w - body_w) * 0.5
        fader(id, inner + FADER_KNOB[0] * 0.5, y + FADER[1] * 0.5, label)
        ladder(f'{id}.ladder',
               inner + FADER_KNOB[0] + FADER_LADDER_GAP + LADDER[0] * 0.5,
               y + LADDER[1] * 0.5)
        if label:
            # **Centred on the fader, not on its cell.** The cell holds the
            # slot *and* the ladder beside it, so centring the caption in the
            # cell put A and B 5.85 mm to the right of the fader they name —
            # `align_check` found it once every caption declared its part. A
            # name belongs over its own control.
            sil(label, inner + FADER_KNOB[0] * 0.5 - tw * 0.5,
                y + body_h + LEGEND_GAP, owner=id)

    return Cell(w, h, place)


# **What a window shows, so that both painters can show the same thing.**
#
# A display drawn as a filled rectangle is 74 000 mm2 of black on this panel —
# 17 % of the sheet — and it reads as a hole rather than as a screen. The
# content is *furniture*, not data: column rules, a header, a row pitch and a
# selected row. Inventing plausible program names would put a fiction on the
# panel that no measurement supports, and the rows are what has to be sized
# anyway.
#
# It lives here because `painter_check` compares the two painters pixel for
# pixel: content defined in one of them is a guaranteed disagreement, and
# content defined twice is one waiting to happen. The composer states it, the
# punch list carries it, `emit_layout` publishes it, and both painters read it.
BROWSER_HEADER = ('NAME', 'CATEGORY', 'SIZE')
BROWSER_COLUMNS = (0.52, 0.34, 0.14)    # of the window's width
BROWSER_ROWS = 6                        # what fits at the legend's own size
BROWSER_SELECTED = 2

# The envelope window shows the curve its three knobs make. The shape is the
# panel's own model — A / D / R with the sustain implied, ticket 16 — so the
# window draws what the section already declares rather than a fourth stage
# nobody can reach. The values are a resting pose, not a measurement: a curve
# has to be drawn at *some* setting and this one shows all three segments.
ENVELOPE_POSE = (0.22, 0.38, 0.30)      # attack, decay, release, of the width
ENVELOPE_SUSTAIN = 0.55                 # of the height, where decay lands


def browser_layout(w, h):
    """Header band, row pitch and column edges for the program window, in mm
    from its top left. One function, two callers, no second opinion."""
    pad = LEGEND * 0.6
    head = LEGEND + pad * 1.6
    pitch = (h - head - pad) / BROWSER_ROWS
    edges, x = [], pad
    for share in BROWSER_COLUMNS:
        edges.append(x)
        x += (w - pad * 2) * share
    # **A heading stops short of the next column's rule** by the clearance the
    # rule keeps on its other side. At 0.30, CATEGORY ran 0.14 mm into SIZE's
    # column and through the rule between them.
    ends = [edge - pad * 0.8 for edge in edges[1:]] + [w - pad]
    for text, start, end in zip(BROWSER_HEADER, edges, ends):
        need = text_size(text, LEGEND * 0.82)[0]
        if start + need > end:
            raise SystemExit(f'browser heading {text} needs {need:.2f} mm, '
                             f'its column leaves {end - start:.2f}')
    return {'pad': pad, 'head': head, 'pitch': pitch, 'edges': edges}


def c_display(id, w, h):
    return Cell(w, h, lambda x, y: display(id, x + w * 0.5, y + h * 0.5, w, h))


def _slug(name):
    return name.lower().replace(' ', '_').replace('.', '').replace('/', '_').replace('-', '_')


# ---------------------------------------------------------------------------
# The five panels
# ---------------------------------------------------------------------------

# The window, and it follows from the content rather than being chosen. Every
# panel is sized on what it holds — the first draft fixed the heights first and
# every box then hung out of its panel, PIANO walked into SYNTH, and FILTER and
# VOICE ran off the right edge entirely.
W, H = 866.0, 400.0
M = 9.0

BAND_A = (M, 106.0)                     # program and plugin        (y, h)
BAND_B = (123.0, 130.0)                 # the two engines
BAND_C = (261.0, H - 261.0 - M)         # layer effects
ENGINE_W = 420.0
PIANO_W = 420.0
SYNTH_X = M + ENGINE_W + 8.0

# **Two columns, not three rows.** PROGRAM over PIANO on the left, SYNTH over
# LAYER EFFECTS on the right. The three-row stack left the sheet's whole right
# half as bare chassis above and below the one full-width row (PIANO+SYNTH):
# bands covered 61.7 % of a 633 x 684 portrait. Pairing the four into two
# height-matched columns — left 174+265.5, right 222+208.5, a 9 mm difference —
# fills a 660 x 466.5 landscape at 86.7 %, the red body showing only in the
# BAND_GAP between sections, which is what a Nord does with the difference.
SYNTH_Y = M                             # top of the right column
EFFECTS_X = SYNTH_X                     # right column, under SYNTH

# Band A is split where its content falls rather than down the middle. PROGRAM
# holds eight program caps in a row — 202.5 mm of them — and PLUGIN holds two
# small boxes; splitting the band evenly gave the first too little and left the
# second two thirds empty.
PROGRAM_W = 520.0
PLUGIN_X = M + PROGRAM_W + 8.0
PROGRAM_X = M           # PROGRAM's left edge; compose() moves it to the right column


CONTENT = {}
CONTENT_W = {}
MEASURING = False

# **Where distributing stops**, and it is the checker's number rather than a
# taste: `layout_check` calls a bare rectangle a hole once the panel's own
# smallest group would fit in it, so a gutter is allowed to grow to one grid
# step under that and no further. Measured in pass one from the plates the
# panel actually built, so adding a smaller group tightens it by itself.
HOLE_W, HOLE_H = 42.0, 30.0
SMALLEST = []


def lay(name, cell, x, y, w, h, valign='top'):
    """Drop a composed cell into a panel rect, under its title band.

    Left-aligned, not centred. Centring reads as a mistake on a panel whose
    neighbours are flush — the PLUGIN panel holds the least and centring hung
    it in the middle of its own plate with a hand's width of empty slate either
    side.

    The cell's height is recorded under the panel's name so a band can be sized
    from what it holds instead of from a number someone typed. That is what the
    `tight` arrangement does with it."""
    CONTENT[name] = cell.h
    CONTENT_W[name] = cell.w
    top = y + PANEL_TITLE_H
    inner_h = h - PANEL_TITLE_H - PANEL_PAD
    # **The band is offered its own rectangle, and what it does with it is the
    # cell's business.** A tiler spreads its columns into it; anything else
    # keeps its size and leaves the difference where it was. The natural size
    # is recorded first, because that is what the next pass sizes bands from.
    if not MEASURING:
        cell = cell.grow(w - 2 * PANEL_PAD, inner_h)
    # Top, not centred. Centring a cell taller than its band slides it up
    # under the panel's own name and reads as a collision instead of as the
    # overflow it is — which is exactly how it was found.
    cy = top if valign == 'top' else top + max(0.0, inner_h - cell.h) * 0.5
    cell.place(x + PANEL_PAD, cy)


def program_panel():
    """Red chassis, top left. On the Stage this is the body itself rather than
    a plate, so it is drawn as chassis with its boxes laid on it."""
    # **As wide as it holds, not as wide as the sheet.** A band padded out to
    # the widest band's requirement turns the difference into grey plate no
    # block claims — 38.4 % of this sheet. On a Nord the body shows between the
    # sections instead, which is the same space reading as chassis rather than
    # as an empty section.
    x, y, w, h = PROGRAM_X, BAND_A[0], min(PROGRAM_W,
                                           CONTENT_W.get('PROGRAM', PROGRAM_W)
                                           + 2 * PANEL_PAD), BAND_A[1]
    # Grey like every other section. It was the red chassis itself in v25; the
    # user's arrangement is a red body carrying grey sections, and a section
    # that is the same colour as the body is not a section.
    panel('PROGRAM', x, y, w, h)

    writes = boxed('STORE', col(c_button('program.store', 'STORE', tint='red'),
                                c_button('program.store_as', 'STORE AS'),
                                c_knob('program.select', 'PROGRAM', scale=False),
                                gap=CLUSTER_GAP))

    library = boxed('PRESET LIBRARY',
                    row(c_button('preset.piano', 'PIANO', lamp_above=True),
                        c_button('preset.synth', 'SYNTH', lamp_above=True),
                        gap=GAP))
    browser = boxed('BROWSER',
                    row(c_display('program.display', *DISPLAY_MAIN),
                        col(col(c_button('program.prev', ''),
                                c_button('program.next', ''),
                                gap=CLUSTER_GAP),
                            caption('PAGE'), gap=LABEL_GAP, align='centre'),
                        gap=SNUG))

    morph = boxed('MORPH ASSIGN', plate=True, inner=
                  row(c_button('morph.wheel', 'WHEEL'),
                      c_button('morph.at', 'A.T.'),
                      c_button('morph.ctrlped', 'CTRLPED'), gap=GAP))
    globals_ = boxed('GLOBAL', row(c_button('split.on', 'SPLIT'),
                                   c_button('transp.on', 'TRANSP'),
                                   c_button('clock.tap', 'MST CLK'),
                                   gap=CLUSTER_GAP))
    # **No PROGRAM 1..8.** Ruled 2026-08-18: an integrated browser replaces
    # them, so eight caps and 202.5 mm of panel go back, and the display stops
    # being a readout beside the things that choose a program and becomes the
    # thing that chooses one.
    #
    # **The arrangement is transcribed from `stage4_program.webp`, not packed.**
    # At the level a photograph settles — which column a group is in and what it
    # sits beside: MORPH ASSIGN and the globals run across the top as one strip,
    # and under it stand three columns — the writes at the left edge, the
    # library over the display in the centre, and a utility column at the right.
    # The plugin's own blocks take that utility column, because they are this
    # instrument's utilities and the photograph has no hardware to copy for
    # them.
    # The plugin's blocks stand as one full-height column on the right edge —
    # the shape of the photograph's own utility column (PROG VIEW, SOLO,
    # SECTION EDIT, MON/COPY run the right edge top to bottom).
    content = row(col(row(morph, globals_, gap=BLOCK_GAP),
                      row(writes, col(library, browser, gap=BLOCK_GAP,
                                      align='centre'),
                          gap=BLOCK_GAP, align='top'),
                      gap=BLOCK_GAP),
                  col(*plugin_block(), gap=BLOCK_GAP),
                  gap=BLOCK_GAP, align='top')
    lay('PROGRAM', content, x, y, w, h)


def plugin_block():
    """What a plugin has and a keyboard does not, as plates on the same band as
    PROGRAM rather than as a panel of its own.

    **One continuous band, which is what the brief asked for and what Nodal
    does.** Splitting band A into two panels left the shorter one's leftover as
    red, and there is no reason for a seam there: STORE, the browser, MORPH,
    HOSTED and MASTER are all global, all reached between songs, and all belong
    on one row.
    """
    hosted = boxed('HOSTED',
                   col(row(c_button('host.piano', 'PIANO'),
                           c_button('host.fxa', 'FX A'), gap=CLUSTER_GAP),
                       row(c_button('host.fxb', 'FX B'),
                           c_button('host.fxc', 'FX C'), gap=CLUSTER_GAP),
                       gap=CLUSTER_GAP))
    # The knob's middle on the middle of the two caps beside it, the figure
    # `stage4_synth.webp` shows. Top-aligned, the ring put the body 2.6 mm
    # above it: the caps' span ends at the lower cap, its caption hangs below.
    caps = col(c_button('plugin.bypass', 'BYPASS'),
               c_button('plugin.size', 'SIZE'), gap=CLUSTER_GAP)
    span = caps.h - (LEGEND_GAP + line_h())
    drop = span * 0.5 - _dial_extent(KNOB_LARGE)[1]
    master = boxed('MASTER',
                   row(col(spacer(h=drop),
                           c_knob('master.level', 'LEVEL', large=True), gap=0.0),
                       caps))
    utility = boxed('UTILITY', row(c_button('plugin.panic', 'PANIC'),
                                   c_button('plugin.midi', 'MIDI'),
                                   gap=CLUSTER_GAP))
    # Stacked, not stretched: two short plates in a column read as full where
    # one short plate in a row reads as a hole.
    return [hosted, utility, master]


# **The arrangement is transcribed from the instrument, not searched for.**
#
# Until 2026-08-19 the engine sections were handed to `fit_columns`, which chose
# an arrangement by packing, and two constants — `OCTAVE_AT` and `PEDALS_AFTER` —
# picked a reading order by enumerating ninety of them and keeping whichever
# closed the holes. That is a search standing in for a design, and it announced
# itself: the winning order *reversed* when the content changed, which is what a
# result means when it means nothing. The density the section never reached came
# from the same place. A Nord section is dense because Clavia placed its groups;
# a packer that conserves area cannot arrive there.
#
# So the arrangement is read off the photographs, at the level a photograph
# actually settles: **which column a group is in and what it sits beside.** Not
# its coordinates — this panel's legends are 1.55x the hardware's, so millimetre
# positions transcribed from a 115 x 187 mm section would overlap. Positions stay
# the composer's, computed from parts and clearances that are themselves
# measured; the *structure* is the instrument's.
#
# `stage4_piano.webp`, cap anchor 6.25 px/mm, section 115 x 187 mm — two columns:
#
#     left    faders A/B · AUX KB A/B · SUSTPED + PSTICK · TIMBRE · OCTAVE · KB ZONE
#     right   ACOUSTICS + UNISON · KB TOUCH + DYN COMP · PIANO SELECT
#
# `stage4_synth.webp` is the same shape turned: its faders lead, the sound
# selector and the envelope share the top, and FILTER, VOICE and VIBRATO stack
# down the right with UNISON and KB ZONE under them.


def engine_panel(name, x, y, w, h, sounds, extra):
    panel(name, x, y, w, h)
    key = name.lower()

    # **Layer count is per section, not shared.** PIANO carries two layers (A/B);
    # SAMPLE (the SYNTH panel in SAMPLES mode) carries three (A/B/C), the count the
    # hardware shows and the user set in ticket 05, so its FX FOCUS lamps and its
    # own LAYER box agree. The strip pattern is `slots`, one rank per layer, so a
    # third layer is one more instance and every rank stays on the same grid.
    letters = ['A', 'B', 'C'] if name == 'SYNTH' else ['A', 'B']
    strips = slots([[c_fader(f'{key}.{ell.lower()}.level', ell),
                     c_button(f'{key}.{ell.lower()}.on', 'ON')] for ell in letters])
    layers = boxed('LAYER', row(*(col(*strip) for strip in strips),
                                gap=CONTROL_GAP))

    # **PIANO SELECT is a portrait box, and that is the photograph's word.**
    # `stage4_piano.webp` stacks it — the rocker, then MODEL, then LIST — down
    # a box that reaches the section's foot, and that stack is what lets the
    # right column stand as tall as the fader column beside it. SYNTH has no
    # hardware twin (its selector exists for SAMPLES mode), so it keeps the
    # compact shape its wide section wants.
    if name == 'PIANO':
        # WIDE between the stacked rows, because the hardware's box spends its
        # height that way — the rocker, MODEL and LIST sit apart, not packed.
        inner = col(c_rocker(f'{key}.select', sounds[0], sounds[1]),
                    c_knob(f'{key}.model', 'MODEL', scale=False),
                    c_button(f'{key}.list', 'LIST'),
                    gap=WIDE, align='centre')
    else:
        # Centred, so that when the box is grown to its row's width the rocker
        # splits the slack instead of leaving all of it on one side.
        inner = col(c_rocker(f'{key}.select', sounds[0], sounds[1]),
                    justified(c_knob(f'{key}.model', 'MODEL', scale=False),
                              c_button(f'{key}.list', 'LIST')),
                    align='centre')
    select = boxed(f'{name} SELECT', rule=True, inner=inner)
    octave = boxed('OCTAVE', row(c_button(f'{key}.octave.down', ''),
                                 c_button(f'{key}.octave.up', ''),
                                 gap=CLUSTER_GAP))
    # Both engine sections on the hardware put SUSTPED and PSTICK beside their
    # faders — the sustain pedal's reach into this section and the pitch stick's,
    # per section rather than global. Two independent switches, so
    # `c_switch_column` and not a list: a player can have neither, either or both.
    pedals = boxed('PEDALS', plate=True, inner=c_switch_column(
        f'{key}.pedal', ['SUSTPED', 'PSTICK']))

    named = {'LAYER': layers, f'{name} SELECT': select, 'OCTAVE': octave,
             'PEDALS': pedals}
    for cell in extra(key) + (MORE[name]() if FILLED and name in MORE else []):
        named[cell.title] = cell

    content = ARRANGE[name](named)
    lay(name, content, x, y, w, h)


def _piano_arrangement(b):
    """PIANO, as `stage4_piano.webp` lays it out: the fader cluster with AUX KB
    and the pedals under it, TIMBRE below, OCTAVE and KB ZONE at the foot;
    ACOUSTICS, the touch pair and the portrait PIANO SELECT down the right,
    spread so the two columns end together — which is how the hardware's own
    right column reaches the section's foot."""
    pairs = [row(b.get('AUX KB'), b['PEDALS'], gap=BLOCK_GAP),
             b['TIMBRE'],
             row(b['OCTAVE'], b.get('KB ZONE'), gap=BLOCK_GAP)]
    lw = max(c.w for c in pairs)
    left = col(stretch(b['LAYER'], lw, align='centre'), *pairs, gap=BLOCK_GAP)
    tops = [row(b['ACOUSTICS'], b.get('UNISON'), gap=BLOCK_GAP),
            row(b['KB TOUCH'], b['DYN COMP'], gap=BLOCK_GAP)]
    rw = max(max(c.w for c in tops), b['PIANO SELECT'].w)
    right = spread(*tops, stretch(b['PIANO SELECT'], rw, align='centre'),
                   h=left.h, gap=BLOCK_GAP)
    return row(left, right, gap=BLOCK_GAP)


def _synth_arrangement(b):
    """SYNTH, as `stage4_synth.webp` lays it out: the faders lead, the display
    tops the centre with the selector beside it the way MODE sits beside the
    hardware's screen, and the voicing blocks fill the rows beneath — FILTER
    and UNISON on the hardware's bottom band, KB ZONE at the foot with them.
    The selector is grown to close the top row because it is the one box in
    the row whose inner spread survives growing."""
    lead = col(b['LAYER'], b['PEDALS'], b['OCTAVE'], gap=BLOCK_GAP)
    # The filter envelope, KBD TRK and VEL (analog-port ticket 04) take a row
    # of their own under FILTER: beside it they widened the section by 120 mm,
    # and the band under the voicing rows was empty.
    # Four rows (analog-port tickets 04 to 06): the oscillator first, as the
    # hardware reads top down, then the filter, its envelope, and the voicing,
    # each row as wide as FILTER and UNISON so the section keeps its width.
    lower = [row(b.get('OSCILLATORS'), gap=BLOCK_GAP),
             row(b['FILTER'], b.get('UNISON'), gap=BLOCK_GAP),
             row(b.get('FILTER ENV'), b.get('KBD TRK'), b.get('VEL'), gap=BLOCK_GAP),
             row(b['VOICE'], b.get('VIBRATO'), b.get('KB ZONE'), gap=BLOCK_GAP)]
    cw = max(c.w for c in lower)
    # Centred, for the base variant: without UNISON, VIBRATO and KB ZONE a row
    # is narrower than the column and centring splits the difference under the
    # hole threshold. In `filled` the rows reach the width and this is a no-op.
    lower = [stretch(c, cw, align='centre') for c in lower]
    env = b['ENVELOPE']
    # MODE (SAMPLES / ANALOG) beside the screen, where the hardware has it
    # (analog-port ticket 03)
    mode = b.get('MODE')
    used = env.w + BLOCK_GAP + (mode.w + BLOCK_GAP if mode else 0)
    top = row(env, mode, b['SYNTH SELECT'].grow(cw - used, b['SYNTH SELECT'].h),
              gap=BLOCK_GAP)
    return row(lead, spread(top, *lower, h=lead.h, gap=BLOCK_GAP),
               gap=BLOCK_GAP)


ARRANGE = {'PIANO': _piano_arrangement, 'SYNTH': _synth_arrangement}


def stepped_row(specs, plate=True):
    """Build a set of stepped plates whose lamp columns share a width, so the
    cap lands at the same place in every one of them."""
    # **Same rule, not same width.** Holding the four to one width put DYN
    # COMP's stepper 40 mm from the list it steps, because ACOUSTICS has the
    # longest name in the set and every box was sized for it. The rule that is
    # shared is the internal one — list flush left, stepper one CONTROL_GAP
    # after it — and each plate is as wide as its own longest name. Heights
    # still match, so the row still reads as a row.
    # **The cap stays beside the list, and that was tested rather than
    # assumed.** It looked like the floater `align_check` was reporting, and the
    # hardware does stack: `stage4_piano.webp` puts a cap under ACOUSTICS' names
    # and under KB TOUCH's. Stacked here it cost a hole — four to five, worst
    # 15.3 % to 18.6 % — and the alignment measure did not move: **both layouts
    # report the same three floaters**. The 25 that motivated the change were an
    # artefact of a check that clustered centres only, which calls a 24 mm cap
    # ranged left with a 3.2 mm lamp misaligned because their middles are
    # 10.4 mm apart.
    boxes = [boxed(title, justified(c_lamp_column(prefix, names),
                                    c_button(f'{prefix}.select', ''),
                                    gap=CONTROL_GAP), plate=plate)
             for prefix, title, names in specs]
    tall = max(b.h for b in boxes)
    return [b.grow(b.w, tall) for b in boxes]


def stepped(prefix, title, names):
    """A pale plate holding a list of lamps and the cap that steps them.

    **The cap is blank, and it was not always.** v24 put `SELECT` under each of
    these four because a blank cap on a screen does not announce itself. The
    pale plate does that job now — the title names the group, the lamps name the
    positions, and the only cap inside is unambiguously the one that steps them,
    which is why the hardware leaves it blank too. Four legends that said
    nothing the plate did not already say.
    """
    return boxed(title, row(c_lamp_column(prefix, names),
                            c_button(f'{prefix}.select', '')), plate=True)


def piano_extra(key):
    """Four boxes in a two-by-two, all one shape. They hold three lamps and a
    cap each and would otherwise come out four sizes, because the longest name
    in each differs — STRING RES against MED against 3."""
    # **ACOUSTICS is three switches, not a list.** Ticket 17, read off
    # `stage4_piano.webp`: STRING RES and PED NOISE are lit at the same time,
    # which no one-of-N control can be.
    acoustics = boxed('ACOUSTICS', plate=True, inner=c_switch_column(
        'piano.acoustics', ['SOFT REL', 'STRING RES', 'PED NOISE']))
    # **Five names in two columns, which is how the hardware prints them.**
    # `stage4_piano.webp` and `NP6_piano1.jpg` both draw TIMBRE with DYNO 1 and
    # DYNO 2 in a second column beside BRIGHT / MID / SOFT, not under them — a
    # single column of five was a reading of the lamp count, not of the block.
    # The same lamp ids either way; only the geometry follows the photograph.
    timbre = boxed('TIMBRE', plate=True, inner=row(
        c_lamp_column('piano.timbre', ['BRIGHT', 'MID', 'SOFT']),
        c_lamp_column('piano.timbre', ['DYNO 1', 'DYNO 2']),
        c_button('piano.timbre.select', ''), gap=CONTROL_GAP))
    four = stepped_row([
        ('piano.touch', 'KB TOUCH', ['LIGHT', 'MED', 'HEAVY']),
        ('piano.dyncomp', 'DYN COMP', ['1', '2', '3'])])
    # Two columns, each straight: the pair stacked in one column shares a
    # width so the grid has edges, while the two columns do not — which is what
    # keeps DYN COMP's stepper next to its list instead of next to ACOUSTICS'.
    def column(a, b):
        # `grow` on the box itself, not a stretch wrapped round it: a stretched
        # cell pads the space the box is placed in and leaves the box its own
        # size, which is why one plate in each column stayed visibly narrower
        # than the one above it with nothing to explain the difference.
        w = max(a.w, b.w)
        return col(a.grow(w, a.h), b.grow(w, b.h))

    return [timbre, acoustics] + list(four)



def synth_extra(key):
    envelope = col(c_display('synth.envelope', *DISPLAY_ENV),
                   row(c_knob('synth.attack', 'ATTACK', scale=False),
                       c_knob('synth.decay', 'DECAY', scale=False),
                       c_knob('synth.release', 'RELEASE', scale=False),
                       gap=SECTION_PAD))
    # **Every list gets the cap that steps it.** These two were drawn as lamp
    # columns beside a knob and nothing else, so FILTER's type and VOICE's mode
    # were two lists on a panel with no control able to change them — found by
    # the parameter model, which emits a choice for a column *and its stepper*
    # and had nothing to name these. A list nobody can move is a label.
    # **A filter with a type and a frequency and nothing else is not a filter.**
    # RES and ENV AMT are named in ticket 10 and drawn on every Nord synth
    # section in the reference set, and the block carried neither. They also
    # break the pairing with VOICE, which `slots` existed to hold: two blocks
    # read as one repeated pattern only while they *are* one, and FILTER now has
    # five controls where VOICE has three. Each sizes itself instead.
    # The six types of the ANALOG filter, in the firmware's kFltType order
    # (analog-port ticket 04), two columns of three as the hardware lists them.
    pair = [[c_lamp_column('synth.filter.type', ['LP 12', 'LP 24', 'LP M']),
             c_lamp_column('synth.filter.type', ['LP+HP', 'BP', 'HP']),
             c_button('synth.filter.type.select', ''),
             c_knob('synth.filter.freq', 'FREQ'),
             c_knob('synth.filter.res', 'RES'),
             c_knob('synth.filter.env', 'ENV AMT')],
            [c_lamp_column('synth.voice', ['MONO', 'LEGATO']),
             c_button('synth.voice.select', ''),
             c_knob('synth.glide', 'GLIDE')]]
    # **Centred, not top-ranged, and the hardware is what says so.** A knob's
    # cell carries its printed ring above the body and its caption below, so a
    # row ranged on cell tops puts the body 5.3 mm below the caps beside it,
    # and `align_check` reported both of these knobs agreeing with nothing in
    # their own block. Measured on `stage4_synth.webp` against the 24 mm cap in
    # the same frame: the hardware's GLIDE knob sits 1.2 mm off the middle of
    # the MONO / LEGATO / cap / LO / HI column beside it, and ENV AMT 2.2 mm off
    # the cap in FILTER. It centres. Passed here rather than made `row`'s
    # default because the same flip swept over the whole panel trades these two
    # for BROWSER, whose button column carries a caption under it and is
    # therefore not centred on its own ink either.
    filt = boxed('FILTER', row(*pair[0], align='middle'), plate=True)
    voice = boxed('VOICE', row(*pair[1], align='middle'), plate=True)
    # The filter envelope on knobs of its own, and KBD TRK and VEL as stepped
    # lists (analog-port ticket 04, the user's choice of separate knobs).
    fenv = boxed('FILTER ENV', row(c_knob('synth.fenv.attack', 'ATTACK', scale=False),
                                   c_knob('synth.fenv.decay', 'DECAY', scale=False),
                                   c_knob('synth.fenv.release', 'RELEASE', scale=False),
                                   gap=SECTION_PAD), plate=True)
    trk, vel = stepped_row([('synth.filter.kbd', 'KBD TRK', ['OFF', '1/3', '2/3', '1']),
                            ('synth.filter.vel', 'VEL', ['OFF', 'ON'])])
    # WAVEFORM SELECT and OSC CTRL (analog-port ticket 05). The cap lights its
    # lamp and turns the three dials under the display from the envelope to
    # TYPE / CAT / WAVE, as on the hardware (the user's choice of contextual
    # dials); OSC CTRL moves the wave's shape.
    # The oscillator envelope (ticket 06), contextual the same way: its ENVELOPE
    # cap takes the dials for ATTACK / DECAY / RELEASE; ENV AMT is bipolar, and
    # ENV TO PITCH and VELOCITY, Shift functions on the hardware, are caps here.
    osc = boxed('OSCILLATORS', row(c_button('synth.waveform', 'WAVEFORM', lamp_above=True),
                                   c_knob('synth.osc.ctrl', 'OSC CTRL'),
                                   c_button('synth.osc.env', 'ENVELOPE', lamp_above=True),
                                   c_knob('synth.osc.env.amt', 'ENV AMT'),
                                   c_button('synth.osc.env.pitch', 'TO PITCH', lamp_above=True),
                                   c_button('synth.osc.env.vel', 'VELOCITY', lamp_above=True),
                                   gap=SECTION_PAD, align='middle'), plate=True)
    # The envelope is a bare display over three knobs — no plate, so no title to
    # take a name from. Named here, because the arrangement asks for blocks by
    # the word on them and this one's word is on its own display.
    envelope.title = 'ENVELOPE'
    return [envelope, filt, voice, fenv, trk, vel, osc]


# **The LAYER EFFECTS section reproduces the Nord Stage 4, read from the
# manual (v1.6x, chapter 9) and the `stage4_layer_effects` photograph.** The
# user ruled 2026-08-20 to align the whole panel on the Stage 4 rather than the
# Electro 6 — the design reference has been the Stage since 2026-08-17, and this
# extends it from *form* to *function*. The DSP is still a hosted owned plugin
# per block, so the panel is the Stage's controls over this project's engines;
# `docs/effects-spec.md` records the mapping.
#
# **This overrides the Electro basis and ticket 12.** The Electro's one-knob
# units left the section at 15 % ink against a hardware section's 42 %, which
# read as missing silkscreen — it was. WAH and VIBE return (they are Stage
# types), each MOD unit gets its RATE *and* AMOUNT, the amp and EQ merge as the
# Stage draws them, and COMP is its own block.
#
# **No Control Pedal anywhere.** The user does not use one (ruled 2026-08-20),
# so CTRLPED and every PED shift-mode are off. VARIATION is a *sound* variant
# reached by Shift on the hardware, not a pedal, so it stays — as its own cap,
# because this panel has no Shift key for a mouse.
#
# Types read top-to-bottom off the photograph; `c_rocker` reverses its left
# column (measured on the SELECT lists), so a left list is passed bottom-first.
MOD1_TYPES = (['A-PAN', 'TREM', 'RM'], ['A-WAH', 'WAH', 'PUMP'])
MOD2_TYPES = (['PHAS', 'FLANG', 'CHOR'], ['VIBE', 'ENS', 'SPIN'])
DELAY_FX = (['ENS', 'VIBE', 'CHOR'], ['FLAM', 'SPACE'])
AMP_MODELS = (['TWIN', 'JC', 'SMALL'], ['TO ROTARY', 'LP FILTER', 'HP FILTER'])
REVERB_TYPES = (['SPRING', 'BOOTH', 'ROOM'], ['STAGE', 'HALL', 'CATH'])


def _on(prefix):
    return c_button(f'{prefix}.on', 'ON', tint='light', lamp_above=True)


def _variation(prefix, label='VARIATION'):
    return c_button(f'{prefix}.variation', label)


# **The internal layout of each block is transcribed from
# `stage4_layer_effects.webp`, not grouped by convenience.** The photograph
# settles which control sits above which and beside which; the packer places
# them but chooses nothing. Read block by block against the frame.


def fx_mod(prefix, title, lists):
    """**MOD 1 / MOD 2**, left to right as the photograph draws them: a RATE
    knob with its MST CLK indicator beneath, an AMOUNT knob, the six-way type
    rocker with a VARIATION cap beneath it, and the ON cap. Manual chapter 9.

    The ON cap is returned separately so `effects_panel` right-anchors it: same
    among all the blocks whose box comes out the same width, which is what keeps
    `layout_check` from reading three ON lamps at three x."""
    rate = col(c_knob(f'{prefix}.rate', 'RATE'),
               c_lamp_column(prefix, ['MST CLK']), gap=CONTROL_GAP)
    sel = col(c_rocker(f'{prefix}.type', *lists),
              _variation(prefix), gap=CONTROL_GAP)
    return (title, row(rate, c_knob(f'{prefix}.amount', 'AMOUNT'), sel,
                       _on(prefix), gap=BLOCK_GAP, align='top'))


def fx_delay(prefix='delay'):
    """**DELAY**, the photograph's three columns: TEMPO over TAP/SET on the left,
    the EFFECTS selector over DRY/WET in the middle, and FEEDBACK over the FILTER
    and the ON cap on the right. Manual chapter 9 — FEEDBACK is a knob here, and
    the feedback loop carries its own effect selector and filter."""
    left = col(col(c_knob(f'{prefix}.tempo', 'TEMPO'),
                   c_lamp_column(prefix, ['MST CLK']), gap=CONTROL_GAP),
               col(c_button(f'{prefix}.tap', 'TAP / SET', lamp_above=True),
                   c_lamp_column(f'{prefix}.analog', ['ANALOG']),
                   gap=CONTROL_GAP), gap=BLOCK_GAP)
    mid = col(col(c_rocker(f'{prefix}.effects', *DELAY_FX),
                  _variation(prefix), gap=CONTROL_GAP),
              c_knob(f'{prefix}.mix', 'DRY / WET', scale=False), gap=BLOCK_GAP)
    right = col(c_knob(f'{prefix}.feedback', 'FEEDBACK'),
                col(c_lamp_column(f'{prefix}.filter', ['HP', 'BP', 'LP']),
                    c_lamp_column(f'{prefix}.pp', ['PING PONG']),
                    gap=CONTROL_GAP),
                _on(prefix), gap=BLOCK_GAP)
    # ON is baked into the right column where the photograph puts it (bottom
    # right).
    return ('DELAY', row(left, mid, right, gap=BLOCK_GAP, align='top'))


def fx_amp_eq(prefix='amp'):
    """**AMP SIM / EQ**, the photograph's two rows: DRIVE, FREQ and the amp/filter
    model rocker (VARIATION beneath) across the top, BASS / MID / TREBLE across
    the bottom, the ON cap to their right. Manual chapter 9 merges the amp and
    the EQ; RES is the mid knob's shift label, not a separate control, and Rotary
    DSP stays out of scope so TO ROTARY is only a routing position."""
    top = row(c_knob(f'{prefix}.drive', 'DRIVE'),
              c_knob(f'{prefix}.freq', 'FREQ'),
              col(c_rocker(f'{prefix}.model', *AMP_MODELS),
                  _variation(prefix), gap=CONTROL_GAP),
              gap=BLOCK_GAP, align='top')
    bottom = row(c_knob(f'{prefix}.bass', 'BASS'),
                 c_knob(f'{prefix}.mid', 'MID'),
                 c_knob(f'{prefix}.treble', 'TREBLE'),
                 gap=BLOCK_GAP)
    return ('AMP SIM / EQ',
            row(col(top, bottom, gap=CONTROL_GAP), _on(prefix),
                gap=BLOCK_GAP, align='top'))


def fx_comp(prefix='comp'):
    """**COMP**, the photograph's single column: an ACTIVE indicator, the AMOUNT
    knob, a FAST indicator, and the ON cap beneath. Its own block on the Stage,
    not folded into the amp. Manual chapter 9."""
    return ('COMP',
            col(c_lamp_column(prefix, ['ACTIVE']),
                c_knob(f'{prefix}.amount', 'AMOUNT'),
                c_lamp_column(f'{prefix}.fast', ['FAST']),
                _on(prefix), gap=CONTROL_GAP, align='center'))


def fx_reverb(prefix='reverb'):
    """**REVERB**, the photograph's arrangement: a BRIGHT / DARK tone switch on
    the left, the six-way type selector with VAR / CHORALE beneath it, a DRY/WET
    knob and the ON cap on the right. Manual chapter 9 — the left types carry a
    VARIATION and the right types a CHORALE."""
    sel = col(c_rocker(f'{prefix}.type', *REVERB_TYPES),
              _variation(prefix, 'VAR / CHORALE'), gap=CONTROL_GAP)
    return ('REVERB',
            row(c_lamp_column(prefix, ['BRIGHT', 'DARK']), sel,
                c_knob(f'{prefix}.mix', 'DRY / WET', scale=False),
                _on(prefix), gap=BLOCK_GAP, align='top'))


# **The effects blocks are placed by tracing, not packing.** The six blocks build
# with the same cell helpers as everything else — that is what keeps a knob's
# legend and a rocker's marks measured — but where they *land* comes from the flat
# Stage 4 art, not from `col`/`row`. `tools/effects_calque.json` carries the traced
# centre of every anchor, normalised on the art (0..1); this scales it into the
# section by width (`mm = origin + n·W`, `H = 0.826·W` isotropic, ticket 04) and
# moves the box-packed controls onto it. Dependents ride: a lamp or legend with a
# calque'd owner, or the nearest block anchor, takes that anchor's shift and keeps
# its box offset. Three anchors matched a wrong blob (`delay.effects` the phantom
# rocker, `mod1.on`, `amp.variation`) and ride a named block anchor instead. See
# `.scratch/stage4-3d/map.md`.
_FX_BLOCKS = ('mod1', 'mod2', 'amp', 'delay', 'comp', 'reverb')
_calque_cache = None


def _calque_data():
    global _calque_cache
    if _calque_cache is None:
        p = Path(__file__).resolve().parent / 'effects_calque.json'
        _calque_cache = json.loads(p.read_text(encoding='utf-8'))
    return _calque_cache


def _half_h(i):
    if i['kind'] == 'knob':
        return i.get('d', KNOB) * 0.5
    if i['kind'] == 'lamp':
        return i.get('d', LAMP) * 0.5
    return i.get('h', 0.0) * 0.5


def _half_w(i):
    if i['kind'] in ('knob', 'lamp'):
        return i.get('d', KNOB if i['kind'] == 'knob' else LAMP) * 0.5
    return i.get('w', 0.0) * 0.5


_BLOCK_TITLES = {'MOD 1': 'mod1', 'MOD 2': 'mod2', 'AMP SIM / EQ': 'amp',
                 'DELAY': 'delay', 'COMP': 'comp', 'REVERB': 'reverb'}


def _calque_effects(px, py):
    """Trace the LAYER EFFECTS controls onto the flat art. Returns the section's
    content height (mm below the title), which the band is then sized from."""
    data = _calque_data()
    W = data['W']
    H = W * data['art_h_over_w']          # isotropic by width, ticket 04
    x0, y0 = px + PANEL_PAD, py + PANEL_TITLE_H

    box = {i['id']: (i['x'], i['y']) for i in items
           if i.get('id') and i['id'].split('.')[0] in _FX_BLOCKS}
    delta = {}
    for pid, a in data['anchors'].items():
        if pid in box:
            delta[pid] = (x0 + a['nx'] * W - box[pid][0],
                          y0 + a['ny'] * H - box[pid][1])
    for bad, ride in data['bad'].items():
        if ride in delta:
            delta[bad] = delta[ride]
    by_block = {}
    for pid in delta:
        by_block.setdefault(pid.split('.')[0], []).append(pid)
    all_anchors = list(delta)

    def shift(pid, owner, cx, cy):
        if pid in delta:
            return delta[pid]
        if owner in delta:
            return delta[owner]
        # an unowned dependent — a lamp, an unowned legend — rides the nearest
        # anchor of its own block, or the nearest anchor anywhere if it names no
        # block at all.
        cands = by_block.get((pid or owner or '').split('.')[0]) or all_anchors
        near = min(cands, key=lambda a: (box[a][0] - cx) ** 2
                   + (box[a][1] - cy) ** 2)
        return delta[near]

    # Shift every block control and remember the shift by id, so a legend can take
    # exactly its own part's delta rather than guess an anchor of its own — a
    # guess that lands one lamp's name on the next lamp.
    item_delta = {}
    for i in items:
        pid = i.get('id')
        if not pid or pid.split('.')[0] not in _FX_BLOCKS:
            continue
        d = shift(pid, i.get('owner'), i['x'], i['y'])
        item_delta[pid] = d
        i['x'] += d[0]
        i['y'] += d[1]
    for s in silks:
        owner = s.get('owner')
        if owner in item_delta:          # a legend owned by a control it names
            d = item_delta[owner]
        elif (owner or '').split('.')[0] in _FX_BLOCKS:
            cx, cy = s['x'] + s['w'] * 0.5, s['y'] + s['h'] * 0.5
            d = shift(owner, owner, cx, cy)
        else:
            continue                     # a block title — the plate rebuild moves it
        s['x'] += d[0]
        s['y'] += d[1]

    # **One card for the whole section, not one per block** (ticket 07). The
    # packer gave each block its own plate; after the trace MOD 2's and AMP's
    # overlapped where their controls interleave — MOD 2's VARIATION sits at the
    # height AMP's DRIVE does — so `layout_check` read AMP's knobs as out of
    # MOD 2's box, and no plate arrangement separates controls that share a height.
    # The section's own slate panel is the card; each block keeps only its printed
    # name, carried above the controls it titles.
    for p in list(items):
        if p['kind'] != 'plate' or p.get('id') not in _BLOCK_TITLES:
            continue
        pref = _BLOCK_TITLES[p['id']]
        xs, ys = [], []
        for i in items:
            pid = i.get('id')
            if i['kind'] == 'plate' or not pid or pid.split('.')[0] != pref:
                continue
            xs += [i['x'] - _half_w(i), i['x'] + _half_w(i)]
            ys += [i['y'] - _half_h(i), i['y'] + _half_h(i)]
        if xs:
            for s in silks:
                if s.get('text') == p['id'] and s.get('owner') is None:
                    s['x'] = min(xs)
                    s['y'] = min(ys) - line_h() - BOX_TITLE_GAP
                    break
        items.remove(p)

    in_le = [i for i in items if i.get('id')
             and i['id'].split('.')[0] in _FX_BLOCKS + ('fx',)]
    bottom = max((i['y'] + _half_h(i) for i in in_le), default=y0)
    return bottom - y0 + PANEL_PAD


EFFECTS_ART_PX = (937, 654)             # flat_layer_effects.png, the whole section


def effects_panel():
    # **Reproduced from the flat art, not composed.** The Stage 4's own diagram
    # carries the exact cards, borders, silkscreen and control layout — so it is laid
    # down as the section's background (`effects_repro.png`, our knob and paddle
    # sprites already blit into the holes it draws) and nothing here is packed. Every
    # earlier attempt rebuilt the section from our own parts and argued them into
    # matching the art; that came out a soup. The art's own scale sets the size: its
    # 60 px knob is our measured 17.3 mm, so the crop is 279.7 x 231 mm. The FX FOCUS
    # column (ORGAN / SHIFT out of scope, SYNTH -> SAMPLE) is a red-chassis patch on
    # the art's left edge, done in `effects_repro.py` later.
    x, y = EFFECTS_X, BAND_C[0]
    s = KNOB / 60.0
    aw, ah = EFFECTS_ART_PX[0] * s, EFFECTS_ART_PX[1] * s
    add('artpanel', id='LAYER EFFECTS', x=x, y=y, w=aw, h=ah,
        asset='effects_repro.png', art_px=list(EFFECTS_ART_PX))
    CONTENT_W['LAYER EFFECTS'] = aw - 2 * PANEL_PAD
    CONTENT['LAYER EFFECTS'] = ah - PANEL_TITLE_H - PANEL_PAD
    effects_controls(x, y, s)


# **The controls the plugin plays, over the art that draws them.** The art carries
# every cap, knob and legend; an opening is laid exactly over its drawing, at the
# position `tools/effects_holes.py` measures on the same image (`effects_holes.json`),
# so that a knob turns, a lamp lights and a press lands where the art shows the part.
# A cap the art draws completely is tint `art`: a place to press, painted by nobody.
#
# **MOD 1, MOD 2, AMP SIM/EQ and FX FOCUS so far** (ticket 21). Their controls
# drive the layer FX FOCUS chooses (`emit_layout.FOCUSED`): one set of parts, two
# layers of parameters. Each type list runs in the order the effect reads, VARIATION
# adding one: A-PAN, TREM, RM, A-WAH, WAH, PUMP is kFx1Type / 2, PHAS, FLANG, CHOR,
# VIBE, ENS, SPIN kFx2Type / 2. AMP's list can be off (no model, `emit_layout`'s
# CAN_BE_OFF), then SMALL, JC, TWIN, LP and HP FILTER: `fx::Amp`'s model numbers.
# TO ROTARY is not on it: this panel has no Rotary. The marks are the art's own
# arrows.
EFFECTS_HOLES = Path(__file__).resolve().parent / 'effects_holes.json'
TYPE_MARKS = {
    'mod1': (('apan', 'A-PAN', 'l'), ('trem', 'TREM', 'l'), ('rm', 'RM', 'l'),
             ('awah', 'A-WAH', 'r'), ('wah', 'WAH', 'r'), ('pump', 'PUMP', 'r')),
    'mod2': (('phas', 'PHAS', 'l'), ('flang', 'FLANG', 'l'), ('chor', 'CHOR', 'l'),
             ('vibe', 'VIBE', 'r'), ('ens', 'ENS', 'r'), ('spin', 'SPIN', 'r')),
    'amp': (('small', 'SMALL', 'l'), ('jc', 'JC', 'l'), ('twin', 'TWIN', 'l'),
            ('lp', 'LP FILTER', 'r'), ('hp', 'HP FILTER', 'r')),
    # fx::Reverb's type numbers, the manual's reading order
    'reverb': (('spring', 'SPRING', 'l'), ('booth', 'BOOTH', 'l'), ('room', 'ROOM', 'l'),
               ('stage', 'STAGE', 'r'), ('hall', 'HALL', 'r'), ('cath', 'CATH', 'r')),
}
# Each block's knobs, by the art's printed names. AMP's GAIN is the EQ's MID.
EFFECT_KNOBS = {
    'mod1': (('rate', 'RATE'), ('amount', 'AMOUNT')),
    'mod2': (('rate', 'RATE'), ('amount', 'AMOUNT')),
    'amp': (('drive', 'DRIVE'), ('freq', 'FREQ'), ('bass', 'BASS'), ('mid', 'GAIN'),
            ('treble', 'TREBLE')),
    'delay': (('tempo', 'TEMPO'), ('feedback', 'FEEDBACK'), ('mix', 'DRY WET')),
    'comp': (('amount', 'AMOUNT'),),
    'reverb': (('mix', 'DRY WET'),),
}
# DELAY's lists light round lamps, three for five effects and two for three filters:
# BETWEEN gives every name in reading order, LAMPLESS those printed between two lamps
# (Nord's encoding, `emit_layout` and `lampShows`). Switches with a lamp: VARIATION and
# ON everywhere, and the SHIFT functions (DELAY's PING
# PONG and ANALOG, COMP's FAST) are pressed on their printed words. The lamps the art
# prints lit for what this panel does not play (TAP/SET, MST CLK, GLOBAL, COMP's
# ACTIVE meter) are drawn dark.
BETWEEN = {'delay.effects': ['chor', 'flam', 'vibe', 'space', 'ens'],
           'delay.filter': ['hp', 'bp', 'lp'],
           # VIBRATO (analog-port ticket 12): the hardware's WHEEL and PEDAL have no lamp on the
           # Stage 4's three; shown as the two lamps they sit between (ASSUMED display)
           'synth.vibrato': ['on', 'wheel', 'dly', 'pedal', 'at']}
LAMPLESS = ('flam', 'space', 'bp')
# (list, cap label, its names in reading order); REVERB's colours both have lamps
ROUND_LISTS = (('delay.effects', 'EFFECTS', BETWEEN['delay.effects']),
               ('delay.filter', 'FILTER', BETWEEN['delay.filter']),
               ('reverb.color', 'COLOR', ['bright', 'dark']))
_VARIATION_ON = (('variation', 'VARIATION'), ('on', 'ON'))
SWITCHES = {'mod1': _VARIATION_ON, 'mod2': _VARIATION_ON, 'amp': _VARIATION_ON,
            'delay': (('variation', 'VARIATION'), ('pingpong', 'PING PONG'), ('analog', 'ANALOG'),
                      ('on', 'ON')),
            'comp': (('fast', 'FAST'), ('on', 'ON')),
            'reverb': (('variation', 'VAR CHORALE'), ('on', 'ON'))}
UNPLAYED = {'delay': (('tap', 'red'), ('mstclk', 'red'), ('global', 'yellow')),
            'comp': (('active', 'red'), ('global', 'yellow')),
            'reverb': (('global', 'yellow'),)}



def effects_controls(x0, y0, s):
    holes = json.loads(EFFECTS_HOLES.read_text(encoding='utf-8'))['holes']

    def at(id):
        h = holes[id]
        return x0 + h['cx'] * s, y0 + h['cy'] * s, h['w'] * s, h['h'] * s

    def art_cap(id, label=''):
        cx, cy, w, h = at(id)
        add('button', id=id, x=cx, y=cy, w=w, h=h, label=label, tint='art',
            orientation='portrait' if h > w else 'landscape')

    def art_lamp(id, label='', **kw):
        cx, cy, _, _ = at(id)
        lamp(id, cx, cy, label, **kw)

    for block, knobs in EFFECT_KNOBS.items():
        for name, label in knobs:
            cx, cy, _, _ = at(f'{block}.{name}')
            knob(f'{block}.{name}', cx, cy, label)
    for block, marks in TYPE_MARKS.items():
        for name, label, side in marks:
            cx, cy, w, h = at(f'{block}.type.{name}')
            lamp(f'{block}.type.{name}', cx, cy, label, shape=f'tri-{side}',
                 d=max(w, h), owner=f'{block}.type')
        art_cap(f'{block}.type.select', 'TYPE')
    # The art prints every arrow lit. TO ROTARY's is no position of AMP's list, so it
    # gets a lamp of its own that nothing lights: drawn dark, as a mode not chosen.
    cx, cy, w, h = at('amp.rotary.lamp')
    lamp('amp.rotary.lamp', cx, cy, 'TO ROTARY', shape='tri-r', d=max(w, h), owner='amp.type')
    for list_, label, names in ROUND_LISTS:
        for name in names:
            if name not in LAMPLESS:
                art_lamp(f'{list_}.{name}', name.upper())
        art_cap(f'{list_}.select', label)
    # VARIATION and the SHIFT functions have no cap on the art (SHIFT reaches them):
    # their place to press is the printed word; a box round lamp and word would
    # cover the type cap
    for block, switches in SWITCHES.items():
        for name, label in switches:
            art_lamp(f'{block}.{name}.lamp')
            art_cap(f'{block}.{name}', label)
    for block, lamps in UNPLAYED.items():
        for name, hue in lamps:
            art_lamp(f'{block}.{name}.lamp', hue=hue)
    for layer in ('piano', 'synth'):
        art_lamp(f'fx.focus.{layer}', layer.upper(), hue='yellow')
        art_cap(f'fx.focus.{layer}.pick', layer.upper())


FILLED = False

# What `--mode=` accepts. A tuple rather than a comment, because the switch
# that reads it is a boolean and cannot refuse what it does not know.
MODES = ('base', 'filled')


def program_more():
    """**Nothing.** Ticket 14 took MODE and LAYER SCENE off.

    LIVE MODE exists on hardware so the last state survives a power cut with no
    explicit save; a DAW saves the plugin's state with the project and there is
    nothing left for the cap to mean. SHIFT / EXIT is a modifier for reaching
    menus from a panel with no mouse. LAYER SCENE is the Stage's four-scene
    feature on an instrument with two layers per section and no scenes.

    Kept as a function rather than deleted, because `filled` is the mode that
    asks *what else does the Stage carry here* and the answer being "nothing
    this project can use" is worth being able to read.
    """
    return []


def piano_more():
    # AUX KB is off this panel (2026-11-29, the user's scope decision): an
    # auxiliary keyboard routes a second MIDI source, which a host does
    return stepped_row([('piano.unison', 'UNISON', ['1', '2', '3']),
                        ('piano.zone', 'KB ZONE', ['1', '2', '3', '4'])])


def synth_more():
    # **KB ZONE on both sections, or on neither.** It was on PIANO alone, which
    # cannot express a split: a zone names which part of the keyboard a section
    # answers to, and one section owning a part says nothing about where the
    # other one plays. Ticket 15.
    # MODE switches the section between SAMPLES and ANALOG (analog-port ticket 03;
    # EXTERN, its Shift function, is out of scope); the arrangement sets it
    # beside the display, where the hardware has it.
    return stepped_row([('synth.mode', 'MODE', ['SAMPLES', 'ANALOG']),
                        # the Stage 4's three lamps (analog-port ticket 12); WHEEL and PEDAL are
                        # Nord's lampless names between two of them (BETWEEN)
                        ('synth.vibrato', 'VIBRATO', ['ON', 'DLY', 'A.T.']),
                        ('synth.unison', 'UNISON', ['1', '2', '3']),
                        ('synth.zone', 'KB ZONE', ['1', '2', '3', '4'])])


MORE = {'PIANO': piano_more, 'SYNTH': synth_more}
BAND_GAP = GAP * 6              # 9.0, on the grid like everything else

# **The panel has no chosen width any more.** `BAND_W = 900.0` lived here, swept
# three times and re-swept twice, and every sweep existed to serve one packing:
# six effect blocks in a single row. The row was never the hardware's shape —
# `stage4_layer_effects.webp` stacks its units in two columns — so the number it
# forced was the cost of an arrangement the instrument does not have. With every
# section transcribed, each band has a natural width and the sheet takes the
# widest; the red body shows beside the narrower bands, which is what a Nord
# does with the difference.
#
# Filled in by `compose`, after pass one has measured what each engine holds.
ENGINE_INNER = {}
ENGINE_H = {}
EFFECTS_W = 1800.0


def _build():
    items.clear()
    silks.clear()
    SMALLEST.clear()
    CONTENT.clear()
    CONTENT_W.clear()
    program_panel()
    engine_panel('PIANO', M, BAND_B[0], PIANO_W, ENGINE_H.get('PIANO', BAND_B[1]),
                 (['GRAND', 'UPRIGHT', 'ELECTRIC'], ['DIGITAL', 'CLAV', 'MISC']),
                 piano_extra)
    engine_panel('SYNTH', SYNTH_X, SYNTH_Y, ENGINE_W,
                 ENGINE_H.get('SYNTH', BAND_B[1]),
                 (['STRINGS', 'BRASS', 'PADS'], ['VOICES', 'PERC', 'MISC']),
                 synth_extra)
    effects_panel()


def compose(mode='filled'):
    """Compose the panel, and let it be the size its content needs.

    **No dimension of this panel is typed any more.** Every band is as tall as
    what it holds and every panel as wide, and the window follows. The fixed
    866 x 400 that came before spent its slack by inflating boxes, which is not
    a filled band — it is whitespace manufactured in every box on it, and it was
    the first thing anyone looking at the panel said.

    Two passes, because a band cannot be measured before its content exists.
    `mode` now chooses **what is on the panel**, not how it is spaced:

      `base`    what this project has decided it needs
      `filled`  plus the controls the Stage 4 carries on the same sections

    **Two, and an unknown name is refused.** There were three for a while:
    `tight` survived from the scheme where the mode chose *spacing*, and after
    that scheme went it fell through `FILLED = mode == 'filled'` and composed
    `base` under another name. So the gate ran three modes, two of them the
    same panel, and wrote `v25-var-density-tight.*` beside `-base.*` byte for
    byte — 49 buttons, 61 lamps, 271 legends, 978 x 454 mm, twice. Nothing said
    so, because a boolean cannot report a name it did not recognise.
    """
    global W, H, BAND_A, BAND_B, BAND_C, PROGRAM_W, PLUGIN_X, SYNTH_X, ENGINE_W
    global FILLED, MEASURING, PIANO_W, EFFECTS_W, SYNTH_Y, EFFECTS_X, PROGRAM_X
    if mode not in MODES:
        raise SystemExit(f'unknown mode {mode!r}; this panel has '
                         + ' and '.join(repr(m) for m in MODES))
    FILLED = mode == 'filled'

    # Pass one exists only to be measured, so nothing may overflow in it.
    W, H = 4000.0, 4000.0
    PROGRAM_W = ENGINE_W = 1800.0
    PLUGIN_X = SYNTH_X = M + 1808.0
    ENGINE_INNER.clear()
    BAND_A, BAND_B, BAND_C = (M, 1200.0), (1220.0, 1200.0), (2430.0, 1200.0)
    MEASURING = True
    _build()
    MEASURING = False

    global HOLE_W, HOLE_H
    HOLE_W = min(w for w, _ in SMALLEST)
    HOLE_H = min(h for _, h in SMALLEST)

    def panel_w(name):
        return CONTENT_W[name] + 2 * PANEL_PAD

    def band_h(*names):
        return max(CONTENT[n] for n in names) + PANEL_TITLE_H + PANEL_PAD

    PROGRAM_W = CONTENT_W['PROGRAM'] + 2 * PANEL_PAD
    PLUGIN_X = M + PROGRAM_W + BAND_GAP

    # **Each engine takes the width its own arrangement needs.** It used to take
    # a share of a fixed span, split by the area each packed — which made sense
    # while `fit_columns` chose the arrangement, because a packer will spread
    # into whatever width it is offered. The arrangement is transcribed from the
    # instrument now and has a natural width; offering it more leaves the
    # difference as bare plate, which is what a 46 % hole in PIANO was.
    ENGINE_INNER['PIANO'] = on_grid(CONTENT_W['PIANO'], PLATE_GRID)
    ENGINE_INNER['SYNTH'] = on_grid(CONTENT_W['SYNTH'], PLATE_GRID)
    PIANO_W = ENGINE_INNER['PIANO'] + 2 * PANEL_PAD
    ENGINE_W = ENGINE_INNER['SYNTH'] + 2 * PANEL_PAD
    SYNTH_X = M + PIANO_W + BAND_GAP

    # **Measure again at the width the engines actually get.** Pass one packs
    # every band at 1800 mm to find out how much each holds, and the split
    # above then hands the engines a third of that. Their *height* was still
    # the one measured at 1800 — so a narrower engine packed into more columns
    # than its band was tall enough for, and its controls walked out of it:
    # at half the span `layout_check` returns 45 collisions, 23 overflows and
    # 32 orphans. The band cannot be sized from a measurement taken at a width
    # it does not have.
    #
    # This is also what made the engines' width look like a dead lever. It is
    # not: narrowing PIANO from 444 to 294 mm lifts its part coverage from
    # 10.4 % to 13.6 %, and the band grows to hold it instead of spilling.
    MEASURING = True
    _build()
    MEASURING = False

    EFFECTS_W = CONTENT_W['LAYER EFFECTS'] + 2 * PANEL_PAD

    # **The two engines side by side at one height, the effects above them, the
    # program beside the effects — a 2×2 with one gap between every section**
    # (the user's arrangement, 2026-08-21, once the calque made LAYER EFFECTS the
    # tall section). Reasons in order:
    #   * PIANO and SYNTH read as a pair — the instrument's two sound sections —
    #     so they stand as a row at a shared height, the taller setting both, and
    #     neither leaves the other a bare-plate foot.
    #   * LAYER EFFECTS is now 340 × 281 from the trace, taller than it is wide;
    #     it takes the top-left, PROGRAM the top-right (scaled to fit later, in
    #     the perspective pass — for now it sits native in its cell).
    #   * one gap `G` between LAYER EFFECTS and the engine row, between PIANO and
    #     SYNTH, and between the two columns, so the padding reads even.
    G = BAND_GAP
    engine_h = max(band_h('PIANO'), band_h('SYNTH'))
    ENGINE_H['PIANO'] = ENGINE_H['SYNTH'] = engine_h

    left_w = max(PROGRAM_W, PIANO_W)
    right_w = max(EFFECTS_W, ENGINE_W)
    right_x = M + left_w + G
    top_h = max(band_h('PROGRAM'), band_h('LAYER EFFECTS'))
    bottom_y = M + top_h + G

    PROGRAM_X = M                                            # PROGRAM, top left
    BAND_A = (M, band_h('PROGRAM'))
    EFFECTS_X = right_x                                      # LAYER EFFECTS, top right
    BAND_C = (M, band_h('LAYER EFFECTS'))
    BAND_B = (bottom_y, engine_h)                            # PIANO, bottom left (x = M)
    SYNTH_X = right_x                                        # SYNTH, bottom right
    SYNTH_Y = bottom_y

    W = M + left_w + G + right_w + M
    H = M + top_h + G + engine_h + M
    # Land the sheet on a whole pixel at the render scale (4 px/mm): H×4 was
    # 2321.567, which the mockup floored to 2321 and the plugin rounded to 2322,
    # and `painter_check` refuses two sheets of different size. Rounding to the
    # 0.25 mm pixel makes both agree.
    W = round(W * 4.0) / 4.0
    H = round(H * 4.0) / 4.0

    _build()
    return list(items)

# ---------------------------------------------------------------------------
# Emit
# ---------------------------------------------------------------------------

OPENING_KINDS = ('knob', 'button', 'lamp', 'display', 'fader', 'ladder', 'rocker')


def emit_json(controls, path):
    openings = [c for c in controls if c['kind'] in OPENING_KINDS]
    path.write_text(json.dumps({
        'note': 'composed by tools/compose_panel.py in the Nord Stage 4 idiom; '
                'every size measured on hardware, every position packed here by '
                'the column model — check it with tools/layout_check.py',
        'panel_mm': [W, H],
        'legend_cap_mm': LEGEND,
        'openings': openings,
        'panels': [c for c in controls if c['kind'] == 'panel'],
        'artpanels': [c for c in controls if c['kind'] == 'artpanel'],
        'headers': [c for c in controls if c['kind'] == 'header'],
        'boxes': [dict(c, plate=True) for c in controls if c['kind'] == 'plate'],
        'chassis': [c for c in controls if c['kind'] == 'chassis'],
        'tabs': [c for c in controls if c['kind'] == 'tab'],
        'rules': [c for c in controls if c['kind'] == 'rule'],
        'silkscreen': silks,
    }, indent=2), encoding='utf-8')
    return openings


# **The plate colour is the measured one, converted rather than picked.**
# `tools/panel_check.py` read it off press photographs as a ratio against a cap
# beside it — the one statistic exposure cannot spoil — and it lives in linear
# light because that is what the renderer wants. The mockup wants sRGB, so the
# conversion is written here instead of a second, eyeballed number being typed:
# the repository already held four different answers for this colour and none of
# them was measured.
PLATE_LINEAR = (0.0853, 0.1082, 0.1425)


def srgb8(linear):
    def one(v):
        v = 12.92 * v if v <= 0.0031308 else 1.055 * v ** (1 / 2.4) - 0.055
        return int(round(min(1.0, max(0.0, v)) * 255))
    return tuple(one(v) for v in linear)


SLATE = srgb8(PLATE_LINEAR)

# **Half measured, and the half that is not says so.** `panel_check.py` reads
# these two off the four Stage 4 photographs and settles their **direction**
# only: taken as a ratio against the slab beside them — the statistic that
# works for a cap — the pale plastic comes out at an albedo of 1.09 to 1.20 and
# the red at 0.92 to 1.10, and a paint that reflects everything falling on it
# is a failed assumption rather than a colour. The ratio needs two surfaces
# that share an irradiance *and* a gloss; a matte slab beside glossy red
# plastic under a key light shares only the first.
#
# A direction survives that, being a ratio inside one surface rather than
# between two, and it is steady across the four frames: 0.008 of spread in the
# red's green channel, 0.054 in the pale's. So the hue comes from the
# photographs and **the level is still the one chosen by eye**, kept exactly
# where it was so that this change moves one thing.
#
# What it moves: Nord's red carries less green and more blue than the eye had
# put there — deeper, less orange — and the pale is cooler.
BODY_CHROMA = (1.000, 0.016, 0.029)     # panel_check.py, four photographs
PALE_CHROMA = (0.794, 0.899, 1.000)


def _linear(srgb):
    v = [c / 255.0 for c in srgb]
    return tuple(c / 12.92 if c <= 0.04045 else ((c + 0.055) / 1.055) ** 2.4
                 for c in v)


def _lum(linear):
    return sum(c * k for c, k in zip(linear, (0.2126, 0.7152, 0.0722)))


def _recolour(srgb, chroma):
    """Keep a colour's luminance, take its direction from the photographs."""
    k = _lum(_linear(srgb)) / max(_lum(chroma), 1e-9)
    return srgb8(tuple(c * k for c in chroma))


RED = _recolour((176, 30, 26), BODY_CHROMA)
PALE = _recolour((168, 172, 176), PALE_CHROMA)   # header tabs, light caps
RULE = (150, 158, 166)          # the thin light line a control group is drawn with
SEAM = (40, 45, 52)             # the shadow a plate casts on the body
CATCH = (126, 136, 148)         # the lit edge on a plate's lower right
BAR = (36, 41, 48)              # a block's title bar
BAR_H = GAP * 6                 # 9.0, on the grid
CHASSIS = GAP * 3               # 4.5 mm of red round the sheet's edge
INK_LIGHT = (238, 241, 244)
INK_DARK = (28, 30, 33)

# **The parts' own colours, named rather than typed at the point of use.** They
# were literals inside the mockup painter, which was fine while the mockup was
# the only thing painting this panel. It is not: `tools/emit_layout.py` hands
# the whole palette to the plugin, and a cap that is (22, 24, 27) in one
# painter and (24, 26, 30) in the other is the same class of drift as the two
# disagreeing about a position. Unmeasured, like RED and PALE were — they are
# read off the photographs by eye and none of them has been through an
# instrument.
CAP_BLACK = (22, 24, 27)
CAP_RED = (176, 40, 32)
CAP_LIGHT = (196, 199, 202)
CAP_CUT = (30, 34, 39)          # the sheet's cut edge in shadow, above a cap
CAP_CHAMFER = (104, 113, 124)   # and the chamfer catching the key below it
KNOB_BODY = (26, 28, 32)
LAMP_OFF = (74, 34, 34)
ARROW = (168, 172, 178)         # a rocker's two tips, before ticket 19

# **The lens on a rocker's face, measured rather than typed.** It was `ARROW`,
# a colour chosen by eye while the marks were arrow tips; ticket 19 makes them
# lamps, and a lamp's unlit level is a reading. `tools/rocker_check.py` takes
# it as a ratio against the moulding in the same frame — the only statistic a
# photograph supports, since it cancels the exposure — over five rockers in two
# photographs: **13.1x the moulding in linear light** (12.9 .. 15.5), at chroma
# 1.000 0.962 0.808, which is warm rather than the neutral grey the eye had put
# there. The lit one is the same lens with the LED behind it on.
def _brighter(srgb, times, chroma):
    lin = [c * times for c in _linear(srgb)]
    k = _lum(lin) / max(_lum(chroma), 1e-9)
    return srgb8(tuple(min(1.0, c * k) for c in chroma))


MARK_OFF = _brighter(CAP_BLACK, 13.1, (1.000, 0.962, 0.808))
MARK_ON = (186, 66, 63)         # the lit triangle, median of four
FADER_SLOT = (24, 26, 30)
FADER_CAP = (16, 18, 21)
LADDER_ON = (90, 190, 60)
LADDER_OFF = (46, 52, 48)
DISPLAY_INK = (10, 13, 16)
# The window's own furniture. Unmeasured — nothing has photographed a Nord
# display close enough to read a row rule off it — and named here so the two
# painters cannot disagree about it.
DISPLAY_RULE = (26, 34, 40)
DISPLAY_ROW = (28, 52, 60)
DISPLAY_HEAD = (120, 148, 158)


def _browser(g, x0, y0, w_mm, h_mm, scale):
    """The program window's furniture: a header, six rows, three columns and
    one row selected. Sized by `browser_layout`, which the plugin reads too."""
    lay = browser_layout(w_mm, h_mm)
    px = lambda mm: mm * scale

    # the selected row first, so the rules and the text land on top of it
    top = y0 + px(lay['head'] + BROWSER_SELECTED * lay['pitch'])
    g.rectangle([x0 + px(lay['pad'] * 0.5), top,
                 x0 + px(w_mm - lay['pad'] * 0.5), top + px(lay['pitch'])],
                fill=DISPLAY_ROW)

    rule = max(1, int(0.2 * scale))
    for index in range(BROWSER_ROWS + 1):
        y = y0 + px(lay['head'] + index * lay['pitch'])
        g.line([x0 + px(lay['pad'] * 0.5), y, x0 + px(w_mm - lay['pad'] * 0.5), y],
               fill=DISPLAY_RULE, width=rule)
    # and down the column edges, so six empty rows read as a table rather than
    # as six empty rows
    for edge in lay['edges'][1:]:
        x = x0 + px(edge - lay['pad'] * 0.4)
        g.line([x, y0 + px(lay['pad'] * 0.6), x, y0 + px(h_mm - lay['pad'] * 0.5)],
               fill=DISPLAY_RULE, width=rule)

    face = face_for(LEGEND * 0.82, scale)
    for text, edge in zip(BROWSER_HEADER, lay['edges']):
        dx, dy, _, _ = text_ink(text, LEGEND * 0.82)
        g.text((x0 + px(edge - dx), y0 + px(lay['pad'] - dy)), text,
               font=face, fill=DISPLAY_HEAD)


def envelope_points(w_mm, h_mm):
    """The A / D / R polyline in mm from the window's top left.

    One function, two painters. The foot and the head are inset by the same
    padding the browser uses, so the two windows read as one family.
    """
    pad = LEGEND * 0.6
    x0, y0 = pad, pad
    w, h = w_mm - pad * 2, h_mm - pad * 2
    a, d, r = ENVELOPE_POSE
    sustain = y0 + h * (1.0 - ENVELOPE_SUSTAIN)
    hold = 1.0 - (a + d + r)
    return [(x0, y0 + h),
            (x0 + w * a, y0),
            (x0 + w * (a + d), sustain),
            (x0 + w * (a + d + hold), sustain),
            (x0 + w, y0 + h)]


def _envelope(g, x0, y0, w_mm, h_mm, scale):
    """The window's curve, its baseline, and the three stages named at the
    foot — the same furniture-not-fiction rule the browser follows."""
    px = lambda mm: mm * scale
    pts = [(x0 + px(x), y0 + px(y)) for x, y in envelope_points(w_mm, h_mm)]
    rule = max(1, int(0.2 * scale))

    g.line([pts[0][0], pts[0][1], pts[-1][0], pts[-1][1]],
           fill=DISPLAY_RULE, width=rule)
    g.line([c for p in pts for c in p], fill=DISPLAY_HEAD,
           width=max(1, int(0.35 * scale)), joint='curve')


def face_for(cap_mm, scale):
    return face(em_for(cap_mm) * scale)


def emit_png(controls, path, scale=PX_PER_MM * 2.0):
    img = Image.new('RGB', (int(W * scale), int(H * scale)), RED)
    g = ImageDraw.Draw(img)

    def rect(c, fill, radius=2.0):
        g.rounded_rectangle([c['x'] * scale, c['y'] * scale,
                             (c['x'] + c['w']) * scale, (c['y'] + c['h']) * scale],
                            radius=int(radius * scale), fill=fill)

    # **The band is the plate, and a group inside it has no plate of its own.**
    # Twenty-nine small plates left 55.7 % of the face showing body against
    # Discovery's 27.4 %: each one costs two paddings and a gutter, and the sum
    # of those gutters *is* the bare chassis. Nodal's plates are section-sized —
    # `oscillators` is one plate holding two waveform lists, five knobs and four
    # buttons — and the PIANO photograph draws ACOUSTICS, TIMBRE and KB TOUCH
    # with no enclosure at all, a title and their controls on the section's own
    # metal. Both say the same thing and this panel was doing neither.
    plates = [c for c in controls if c['kind'] == 'panel']

    for c in controls:
        if c['kind'] == 'chassis':
            rect(c, RED, 1.5)
    # **An art-backed section is blitted, not drawn.** LAYER EFFECTS is reproduced
    # from the flat art; its `artpanel` carries the asset and its rect, and here the
    # asset is scaled into the rect. The parts that used to be composed are gone.
    for c in controls:
        if c['kind'] == 'artpanel':
            asset = Image.open(ROOT / 'content' / 'skin' / 'rendered'
                               / c['asset']).convert('RGB')
            tw, th = max(1, int(c['w'] * scale)), max(1, int(c['h'] * scale))
            img.paste(asset.resize((tw, th)),
                      (int(c['x'] * scale), int(c['y'] * scale)))
    # **The plate's edge does the separating, because its colour cannot.**
    # Measured on `stage4_piano.webp`: the hardware's own red chassis against
    # its slate panel is **1.18 : 1**, so the two fields have almost the same
    # luminance on the real instrument too. Nothing is wrong with the colours —
    # a saturated red cannot leave slate's luminance without desaturating, and
    # lightening it drops the white silkscreen below 3.5 : 1. What separates
    # them on the object is that the plate is *mounted proud*: a shadow on its
    # top and left, a lit edge on its bottom and right. That is a real
    # luminance step at the boundary with both fields left at their measured
    # values, which is what the eye actually reads.
    for c in plates:
        x0, y0 = c['x'] * scale, c['y'] * scale
        x1, y1 = (c['x'] + c['w']) * scale, (c['y'] + c['h']) * scale
        r = int(2.0 * scale)
        d = max(1, int(0.6 * scale))
        g.rounded_rectangle([x0 - d, y0 - d, x1 + d, y1 + d], radius=r, fill=SEAM)
        g.rounded_rectangle([x0, y0 + d, x1 + d, y1 + d], radius=r, fill=CATCH)
        rect(c, SLATE, 2.0)

    # The rules round the compound groups, over their plate. A thin light line,
    # broken where the title crosses it, which is how both photographs draw it.
    for c in [x for x in controls if x['kind'] == 'rule']:
        x0, y0 = c['x'] * scale, c['y'] * scale
        x1, y1 = (c['x'] + c['w']) * scale, (c['y'] + c['h']) * scale
        top = y0 + BOX_TITLE_TOP * scale + line_h() * 0.5 * scale
        wide = max(1, int(0.3 * scale))
        g.rounded_rectangle([x0, top, x1, y1], radius=int(2.0 * scale),
                            outline=RULE, width=wide)
        # the title's own gutter, painted back in the plate's colour
        tw = text_size(c['id'].rsplit('.', 1)[0], LEGEND, True, TRACK_TITLE)[0]
        g.rectangle([x0 + (BOX_TITLE_SIDE - TIGHT) * scale, top - wide,
                     x0 + (BOX_TITLE_SIDE + tw + TIGHT) * scale, top + wide],
                    fill=SLATE)

    # The section tabs, over the plates they label and under every control.
    for c in [x for x in controls if x['kind'] == 'tab']:
        x0, y0 = c['x'] * scale, c['y'] * scale
        x1, y1 = (c['x'] + c['w']) * scale, (c['y'] + c['h']) * scale
        r = int(1.2 * scale)
        d = max(1, int(0.4 * scale))
        g.rounded_rectangle([x0 - d, y0 - d, x1 + d, y1 + d], radius=r, fill=SEAM)
        g.rounded_rectangle([x0, y0, x1, y1], radius=r, fill=PALE)

    for c in controls:
        x, y = c['x'] * scale, c['y'] * scale
        if c['kind'] == 'knob':
            r = c['d'] * 0.5 * scale
            if c.get('scale'):
                tw = max(1, int(0.35 * scale))
                for x0, y0, x1, y1 in dial_ticks(c['x'], c['y'], c['d']):
                    g.line([x0 * scale, y0 * scale, x1 * scale, y1 * scale],
                           fill=INK_LIGHT, width=tw)
            g.ellipse([x - r, y - r, x + r, y + r], fill=KNOB_BODY)
            g.line([x, y, x, y - r * 0.82], fill=INK_LIGHT,
                   width=max(1, int(0.5 * scale)))
        elif c['kind'] == 'button':
            # A black cap on slate is 2.62 : 1 and that is the hardware's own
            # number — what reads round a Nord button is not the cap against the
            # panel but **the panel's cut edge**: 0.14 mm of clearance in shadow
            # and a chamfer catching the key. `panel.py` models exactly that and
            # the mockup was drawing a rectangle with no opening at all.
            w, h = c['w'] * scale, c['h'] * scale
            fill = {'red': CAP_RED, 'light': CAP_LIGHT}.get(
                c['tint'], CAP_BLACK)
            cut = max(1, int(0.5 * scale))
            g.rounded_rectangle([x - w / 2 - cut, y - h / 2 - cut,
                                 x + w / 2 + cut, y + h / 2 + cut],
                                radius=int(1.1 * scale), fill=CAP_CUT)
            g.rounded_rectangle([x - w / 2 - cut, y - h / 2,
                                 x + w / 2 + cut, y + h / 2 + cut],
                                radius=int(1.1 * scale), fill=CAP_CHAMFER)
            g.rounded_rectangle([x - w / 2, y - h / 2, x + w / 2, y + h / 2],
                                radius=int(0.8 * scale), fill=fill)
        elif c['kind'] == 'lamp':
            shape = c.get('shape', 'round')
            if shape.startswith('tri'):
                # **A lamp on a rocker's face**, and it is the hardware's own
                # marking: the apex points outward, at the name it selects.
                mw = ROCKER[0] * ROCKER_MARK[0] * scale
                mh = ROCKER[0] * ROCKER_MARK[1] * scale
                sign = -1.0 if shape.endswith('l') else 1.0
                g.polygon([(x + sign * mw * 0.5, y),
                           (x - sign * mw * 0.5, y - mh * 0.5),
                           (x - sign * mw * 0.5, y + mh * 0.5)],
                          fill=MARK_OFF)
            else:
                r = c['d'] * 0.5 * scale
                g.ellipse([x - r, y - r, x + r, y + r], fill=LAMP_OFF)
        elif c['kind'] == 'rocker':
            # Portrait, and **blank**: the marks on its face are lamps now, so
            # they are drawn by the lamp branch above and the moulding carries
            # nothing of its own. Until ticket 19 this drew two pale arrow tips
            # — a legitimate reading of the same marking, and the wrong one.
            #
            # It also drew a flat rectangle where every cap beside it got the
            # sheet's cut edge and its chamfer, which is what reads as hardware
            # at crop scale. Same three passes as `button`, same numbers: a
            # rocker sits in a punched opening exactly as a cap does.
            w, h = c['w'] * scale, c['h'] * scale
            cut = max(1, int(0.5 * scale))
            g.rounded_rectangle([x - w / 2 - cut, y - h / 2 - cut,
                                 x + w / 2 + cut, y + h / 2 + cut],
                                radius=int(1.8 * scale), fill=CAP_CUT)
            g.rounded_rectangle([x - w / 2 - cut, y - h / 2,
                                 x + w / 2 + cut, y + h / 2 + cut],
                                radius=int(1.8 * scale), fill=CAP_CHAMFER)
            g.rounded_rectangle([x - w / 2, y - h / 2, x + w / 2, y + h / 2],
                                radius=int(1.5 * scale), fill=CAP_BLACK)
        elif c['kind'] == 'fader':
            w, h = c['w'] * scale, c['h'] * scale
            g.rounded_rectangle([x - w * 0.18, y - h / 2, x + w * 0.18, y + h / 2],
                                radius=int(0.6 * scale), fill=FADER_SLOT)
            cap_h = h * 0.14
            g.rounded_rectangle([x - w / 2, y - cap_h / 2, x + w / 2, y + cap_h / 2],
                                radius=int(0.8 * scale), fill=FADER_CAP)
        elif c['kind'] == 'ladder':
            w, h = c['w'] * scale, c['h'] * scale
            n = c['segments']
            step = h / n
            for i in range(n):
                top = y + h / 2 - (i + 1) * step + step * 0.15
                g.rectangle([x - w / 2, top, x + w / 2, top + step * 0.7],
                            fill=LADDER_ON if i < n * 0.6 else LADDER_OFF)
        elif c['kind'] == 'display':
            w, h = c['w'] * scale, c['h'] * scale
            g.rounded_rectangle([x - w / 2, y - h / 2, x + w / 2, y + h / 2],
                                radius=int(0.8 * scale), fill=DISPLAY_INK)
            if c['id'] == 'program.display':
                _browser(g, x - w / 2, y - h / 2, c['w'], c['h'], scale)
            elif c['id'] == 'synth.envelope':
                _envelope(g, x - w / 2, y - h / 2, c['w'], c['h'], scale)

    # The silkscreen last, and its colour is read off what it sits on rather
    # than stored: dark only where it lands on a pale header tab, white
    # everywhere else — which is now everywhere except five section names,
    # because the groups stopped being pale fills.
    for s in silks:
        cx, cy = s['x'] + s['w'] * 0.5, s['y'] + s['h'] * 0.5
        # **Dark on a tab, light on metal.** The rule had nothing pale left to
        # find and was a constant; the section tabs bring one back.
        pale = str(s.get('owner') or '').endswith('.tab')
        dx, dy, _, _ = text_ink(s['text'], s['cap'], s['bold'], s['track'])
        f = face(em_for(s['cap'], s['bold']) * scale, s['bold'])
        ink = INK_DARK if pale else INK_LIGHT
        px, py = (s['x'] - dx) * scale, (s['y'] - dy) * scale
        if not s['track']:
            g.text((px, py), s['text'], font=f, anchor='la', fill=ink)
        else:
            for ch in s['text']:
                g.text((px, py), ch, font=f, anchor='la', fill=ink)
                px += f.getlength(ch) + s['track'] * scale

    img.save(path)
    return img.size


def main():
    argv = sys.argv[1:]
    mode = 'filled'
    if argv and argv[0].startswith('--mode='):
        mode = argv.pop(0).split('=', 1)[1]
    controls = compose(mode)
    out = Path(argv[0]) if argv else None

    if mode == 'filled':
        json_name, png_name = 'panel_openings.json', 'v24-layout.png'
    else:
        json_name = f'v25-var-density-{mode}.json'
        png_name = f'v25-var-density-{mode}.png'

    # The punch list the faceplate is cut from goes to tools/blender; a variant
    # goes beside the design docs. The condition named the wrong mode after the
    # default moved, so `--mode=base` wrote a variant into the cutter's folder.
    json_path = (out / json_name) if out else (
        BLENDER / json_name if mode == 'filled' else DESIGN / json_name)
    png_path = (out / png_name) if out else DESIGN / png_name

    openings = emit_json(controls, json_path)
    size = emit_png(controls, png_path)

    counts = {}
    for control in openings:
        counts[control['kind']] = counts.get(control['kind'], 0) + 1

    print(f'  panel {W:.0f} x {H:.0f} mm, {W / H:.2f} : 1')
    print(f'  window {W * PX_PER_MM:.0f} x {H * PX_PER_MM:.0f} px at 1x, '
          f'legend {LEGEND * PX_PER_MM:.1f} px cap height '
          f'({LEGEND / LEGEND_HARDWARE:.2f}x hardware, '
          f'em {em_for(LEGEND):.2f} mm at cap ratio {CAP_RATIO[0]:.3f})')
    for kind, n in sorted(counts.items()):
        print(f'  {kind:9} x{n}')
    print(f'  silk      x{len(silks)}')
    print(f'  -> {json_path}')
    print(f'  -> {png_path}  {size[0]} x {size[1]} px')


if __name__ == '__main__':
    main()
