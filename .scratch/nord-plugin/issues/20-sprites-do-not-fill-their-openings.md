# Every rendered part is blitted smaller than its opening

Type: defect
Status: resolved
Opened: 2026-08-18

## What is wrong

`PanelPainter` blits a sprite's whole frame into the opening's rectangle. A
sprite's frame is not the part: the camera leaves room around it, and that room
carries the sheet's cut edge, the chamfer, and the contact shadow on alpha. All
of it is drawn inside the hole, so the part shrinks by the margin.

`tools/sprite_check.py` measures it. The opaque box — the part *plus* its cut
edge — against the frame, at alpha over 200:

    class              frame     opaque box    opening         drawn
    button landscape   224x121   82.1% 86.0%   24.00 x 13.00   19.71 x 11.17
    button portrait    122x225   82.8% 84.0%
    rocker             106x210   82.1% 84.3%   11.40 x 22.60    9.36 x 19.05
    lamp round          48x48    62.5% 66.7%    3.20 x  3.20    2.00 x  2.13
    fader cap          132x80    74.2% 86.2%   16.60 x 10.00   12.32 x  8.62
    mark lit            37x38   100.0% 100.0%   2.92 x  4.92    2.92 x  4.92

So a 24 mm cap draws at 19.7 and a 3.2 mm lamp at 2.0 — a third short. The
error is not even: the same cap turned reads 82.1 x 86.0 landscape and 82.8 x
84.0 portrait, so a horizontal cap and a vertical one are drawn at different
sizes on the same panel.

The one sprite that is right is `mark_l_on.png`, at 100 %: it is a crop taken
with Blender's render border, so its frame *is* the box the punch list carries.

## Why nothing caught it

`painter_check.py` asks whether there is ink inside an opening's rectangle and
whether the plugin and the mockup agree about where it is. Both are true of a
part drawn at four fifths of its size, centred. CLAUDE.md already names this
blind spot; nothing had measured it.

`--skin` is off by default in `tools/panel_render.cpp`, because the checker
compares the plugin's flat painter against the mockup's flat drawing. So the
sheet the gate looks at every run is the one where this defect cannot appear.

## What was tried and did not work

Measuring each sprite's opaque box at load and expanding the destination
rectangle so that box fills the opening. It scales the cut edge and the shadow
with the moulding, because alpha cannot tell them apart — the rocker's sprite
grew 22 % and reached over the names on both sides of it. Reverted.

## What should close it

The renderers know both numbers: `button.camera()` sets the camera's
`ortho_scale`, and the part's size in millimetres is the `BASE` it was built
from. Writing a manifest beside the sprites — sprite name, frame in pixels,
part in millimetres — lets `PanelSkin` scale by arithmetic rather than by an
alpha scan, and lets `sprite_check.py` check the manifest against the sprites
rather than inferring from alpha.

Two things to settle while doing it:

- **Where the contact shadow should land.** On the hardware a cap's shadow
  falls on the panel around it. If the sprite is scaled so the moulding fills
  the opening, the shadow necessarily spills outside it, and the silkscreen is
  placed 1.5 mm from the *opening*. Whether that reads as right or as collision
  is a look, not an arithmetic.
- **Whether the cut edge belongs in the sprite at all.** `tools/blender/panel.py`
  already punches the sheet and renders its own cut edges. A cap sprite that
  carries a second one is drawing the hole twice.

## Resolved 2026-08-18 — and the revert above was a misread

`PanelSkin` measures each sprite's alpha box once at load — `Fit`, carrying the part's
extent over the frame's and where its centre sits — and `drawFitted` scales the destination
so the part lands on the opening. The margin falls outside it, which is where a contact
shadow belongs. Measured on the skinned render afterwards, the rocker lands at **103 %** of
its opening, the 3 % being the shadow's own dark edge.

**"What was tried and did not work" above was wrong, and the reason is worth more than the
fix.** The sprite was never covering the legends. The **sheet** was stale: `panel.png` bakes
its silkscreen, it had been rendered at 978 x 458 mm before ticket 19 moved the panel to
996 x 445.5, and the skinned render was drawing the *previous* layout — six names in one
column — underneath a correctly placed rocker. Every check passed while it did:
`layout_check` reads the table, `painter_check` compares the flat fallback against the
mockup, `verify_assets` counts files. Nothing looked at the sheet.

`tools/sprite_check.py` now checks it: the sheet's aspect against the table's, which cannot
prove a sheet is current but proves when it is not, and that is the whole class of failure
that was silent. It is three lines and it fails the run.

Two things stay open and are not this ticket's:

- The alpha box is a good proxy **because these parts have hard silhouettes**. A part with a
  soft edge — a rubber cap, a diffuser — would need the renderer to declare its size instead.
  The manifest idea is still the right answer there.
- A cap sprite carries a cut edge while `panel.py` also punches and draws the hole. Drawn
  twice, at the same place, so it does not show; still two sources for one edge.
