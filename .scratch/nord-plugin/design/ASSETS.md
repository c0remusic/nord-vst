# Rendered control assets

What exists, how it is regenerated, and what an integrator has to be told. Not a
handoff — the design is not approved — but the manifest a handoff will carry,
written while the numbers are fresh. The faceplate *is* built now; see below.

## Where they live

`content/skin/rendered/`, inside the ignored `content/` tree with the rest of
the borrowed and generated material. Every call falls through to the painted
part in `ElectroSurface` when a file is missing, so a checkout without them
still builds and still runs.

## Regenerating

```bash
B="/c/Program Files/Blender Foundation/Blender 5.2/blender.exe"
"$B" --background --factory-startup --python tools/blender/render_assets.py -- content/skin/rendered
"$B" --background --factory-startup --python tools/blender/knob.py          -- content/skin/rendered
"$B" --background --factory-startup --python tools/blender/led.py           -- content/skin/rendered
"$B" --background --factory-startup --python tools/blender/fader.py         -- content/skin/rendered
"$B" --background --factory-startup --python tools/blender/panel.py         -- content/skin/rendered/panel.png width=2400
```

The last one is the **sheet**, and it takes about twenty-five minutes at 2400 px
— Cycles over a punched plate carrying 295 text curves. It is what the plugin
blits as its background, and it replaces the bands, their edges and every legend
that `PanelPainter` would otherwise draw.

**Two traps, both paid for.** `primitive_cube_add(size=1.0)` spans one unit, not
two, so scaling by half a dimension builds half the part — the bands came out
480 mm wide on a 960 mm band. And `transform_apply` acts on the *selection*, so
a cube added while the last is still selected carries every scale applied after
it. Both were found in the live Blender session in one call, against the table,
before another twenty-five minutes went into a render of them.

## What the plugin does with them

`nordvst::panel::PanelSkin` loads the directory and `paintPanel` blits: twelve
caps by orientation, tint and state; six lamps; the knob filmstrip, whose frame
count is read from the image rather than typed; the fader cap; and the sheet.
A missing directory is not an error — the flat drawing is the fallback, so a
build with no content still opens, and that fallback is what every headless
check compares.

Checked by `python tools/painter_check.py --table <render.png>`: every opening
must have ink inside its own rectangle. The centroid comparison against the
drawn panel does **not** apply to a skinned render — a rendered knob carries a
contact shadow that a drawn circle does not, which moves its ink centroid by
about a millimetre and fires the class on a difference nobody asked about.

The knob writes 99 numbered frames; they are stacked into the strip afterwards.
The render path **must be absolute**: Blender resolves a relative one against
the open blend file, and under `--factory-startup` there is none, so a whole run
reports `wrote …` and changes nothing.

## The manifest

| asset | frames | size | 2x | used by |
|---|---|---|---|---|
| `btn_horz_{black,light,red}[_down].png` | 1 | 224 x 121 | is 2x | every landscape cap |
| `btn_vert_{black,light,red}[_down].png` | 1 | 122 x 225 | is 2x | PAGE and other portrait caps |
| `knob_medium.png` | 99 | 64 x 64 | `knob_medium@2x.png`, 128 | every rotary |
| `led_{red,green,yellow}_{off,on}.png` | 1 each | 48 x 48 | is 2x | every indicator |

Memory, held as raw bitmaps rather than PNG: the knob strip is 6.2 MB at 2x and
1.5 at 1x. One strip per *control class*, not per parameter — every rotary on
the panel shares it, which is what keeps thirty plugin instances in a DAW
reasonable.

## What the integrator must be told

**Frame 0 of the knob strip is the minimum**, at the lower left. Verified rather
than asserted: `knob.py` measures the marker's world angle at three frames and
prints it — -150, 0, +150 degrees. This is the one convention that silently
produces an inverted control when assumed instead of stated.

**Sweep is 300 degrees**, 99 frames, so 3.06 degrees per frame.

**Buttons are state sprites, not a strip.** The pressed state is *rendered*
pressed, sunk 0.55 mm: a real button travels, and travel changes its shading,
its shadow and its silhouette against the opening. Darkening the off-sprite
gives a button that changes colour without moving, which reads as a light bulb
rather than a mechanism.

**Indicators cross-fade between two sprites.** The halo belongs to the framework
rather than the sprite — a transparent sprite cannot cast a glow onto the panel
under it, and baking one in would stop the plugin dimming an indicator.

**Nothing carries text.** Every legend is drawn live as vectors, or it blurs at
the first scale step.

## The parts, as built

All measured off photographs; the tools that did it are named beside each.

### Button — `tools/blender/button.py`

| | mm | source |
|---|---|---|
| block | 24 x 13 x 3.2 | cap against the 19 mm keys beside it |
| plan corner | 0.80 | twelve corners, six caps, sub-pixel fit |
| back roll | 0.35 | seven front walls, where the tone stops grading |
| nose fold | 0.45 | chosen against "rectangular", not measured |
| pad | 15.1 x 7.5, centred | 36 of 61 px across, 17 of 33 down |
| pad height | 1.05 proud | — |
| deck dish | 0.54 | mesh section at eleven stations |
| bead | 0.40 at 62 deg | — |
| skirt | 2.40 across, 3.60 along | slope runs the whole margin on both axes |
| opening | 0.26 clearance per side | corner radius matched to the part's |
| grain | 0.030 | fourteen photographs, RMS above a per-frame floor |

### Knob — `tools/blender/knob.py`, `tools/knob_check.py`

| | | source |
|---|---|---|
| diameter | 17.3 mm | against a cap calibrated in the same frame |
| height | 0.58 of diameter | knobs on the red chassis, seen near side-on |
| flutes | 32 | angular spectrum of the skirt's tone, median 35 |
| taper | 0.87 | side-by-side against the EQ BASS crop |
| marker | 0.30 to 0.98 of the radius | a mask in the body's own material |

### Indicator — `tools/blender/led.py`

| | | source |
|---|---|---|
| lens | 3.2 mm, light pipe | Nord spares part 20860 |
| emission | 1.1 under Standard | 1.5 clipped a channel across the whole face |
| green | lit 129 170 63, unlit 51 93 43 | measured over every frame holding one |
| yellow | lit 197 202 74, unlit 118 148 29 | as above |

## The faceplate — built 2026-08-17, and its layout replaced the next day

`tools/blender/panel.py` punches a punch list into a slate sheet, lights it with
the parts' own rig scaled to the plate, and **checks its own result by area on
both faces** before it renders. That check is not ceremony: four renders came
back looking like a panel and being wrong, and every one was caught by
arithmetic rather than by looking — a material that never applied, openings
filled by the tessellation of a keyhole n-gon, openings cut half way through the
sheet, and two of thirty-three that only Blender 5.2's `MANIFOLD` solver takes
through.

Its colour is measured now rather than assumed. `tools/panel_check.py` reads it
as a ratio against the cap beside it — the cap's plateau is parallel to the
panel, so both take the same irradiance and their ratio is the ratio of their
albedos — over nine boxes in five photographs. **Linear 0.0853 0.1082 0.1425**,
which renders at 71 76 84 and is what a sprite is composited over. It had been
four different unmeasured numbers across the repository while it was only a
proxy catching a shadow.

Grain is the panel's own and no longer the cap's: `tools/grain_check.py` reads
**2.1x the cap's**, median over eight photographs, quartiles 0.9 .. 3.7. Painted
steel is not moulded plastic.

**The layout it was first punched with is gone.** That was the Electro 6's own
arrangement lifted from the manual — Clavia's panel, POWER ON/OFF and SOURCE
switches included. The panel is composed now: `tools/compose_panel.py`, five
panels in the Stage 4's idiom, at `.scratch/nord-plugin/design/v24-layout.png`.

## Not built

- **Faders and their LED ladders.** The Stage puts two of each on every engine
  panel and the composed layout draws four; nothing renders them. This is the
  largest missing asset and the only control class still an outline.
- **The arrow rocker**, which the Stage uses wherever a list has more than three
  entries. The composed panel has seven.
- **The pale sub-panel box.** Not a control — a rounded light plate with its
  title on the top edge, laid on the slate — and it is most of what makes a
  Stage read as organised. Eighteen of them on the composed panel.
- **Switches, and the display bezel.**
- **`master.level` has no strip of its own.** It is the 24.4 mm class against
  the strip's 17.3, currently scaled up.

## Known and unfixed

`punched_panel` in `button.py` mis-places its cutter the way `panel.py` did
before it was fixed: the cutter stands on z = 0 rather than centred, so the
proxy panel under a cap is a 0.8 mm tray rather than a hole. It is a shadow
catcher held out of the image and the assets render straight down, so nothing
that ships changes — but it is the same defect, and it would matter to any view
that is not axial.
