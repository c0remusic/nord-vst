# 04: MENU screen: header, rows, side arrows

Status: done, Standalone check pending (2026-12-14)
Blocked by: 03

**What to build:** the MENU screen (`NordVstEditor::paintMenu`, `mouseDown`) shows:
- a header `Source · A:21 White Grand`, with ◄ ► at its ends for the previous and next bank;
- five rows centred on the current program (as now, with addresses), a click loads the row;
- a column of ▲ ▼ on the right of the screen for the previous and next program;
- a click on the header text or on BROWSE opens the browser.

No mouse wheel. Stage import notes keep their lines under the rows. Spec, decision 7.

- [x] `rack-render` draws the screen with the arrows; each arrow's hit box measured against its drawn glyph in px (no overlap with the rows)
- [ ] Clicking each arrow in the Standalone moves as ticket 03 says
- [x] `layout_check.py` or the panel gate: no new collision on the screen

Done 2026-12-14 (`NordVstEditor::menuParts`, one geometry for paint and press):
- `editor_steps` renders the editor at 1600 px and measures each arrow's glyph against its hit
  box: ◄ hit 17×17 at (33,1060), glyph 10×9 at (37,1064); ► hit 17×17 at (448,1060), glyph 10×9;
  ▲ hit 17×43 at (448,1077), glyph 9×10; ▼ hit 17×43 at (448,1120), glyph 9×10. No hit box meets a
  row or the header's text. `layout_check.py` reads the panel's openings, not what a display
  draws, so the screen's collisions are this test's geometric checks instead.
- the same test presses ▼ ▲ ► ◄ on the real editor and checks each lands where `stepPatch` /
  `stepBank` go (each load off the message thread). Known-bad, seen failing: ▲ ▼ swapped (two
  FAILs on the landing), glyphs drawn at twice the size (four FAILs on the hit boxes).
- the Standalone hand check is still to do.
