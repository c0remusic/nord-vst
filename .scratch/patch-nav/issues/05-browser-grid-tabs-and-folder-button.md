# 05: Browser window: tabs, sources, bank grid, DOSSIER

Status: done (2026-12-14), the DOSSIER check in the Standalone pending
Blocked by: 02

**What to build:** `source/plugin/ProgramBrowser.h` grows from groups + list into:
- tabs PROGRAMMES / PIANO / SYNTH;
- the sources in the left column;
- bank tabs on top (A–H for programs, 1..n for presets);
- an 8 × 8 grid in the middle, rows = pages, columns = positions, each cell the patch name, empty cells greyed, the loaded one marked;
- a DOSSIER button in the header that opens Explorer on `Documents\Nord VST\` (`juce::File::startAsProcess` on the folder, or `revealToUser`).

A click on a cell loads it and leaves the window open; Escape or CLOSE puts it away, and closing rescans (ticket 02). The category groups of commit 83b4c51 (samples by category, pianos by type) stay for the raw sound lists, which the sections' own LIST dials walk. Spec, decision 8.

- [x] `rack-render --browse` draws each tab; names fit their cells at the rack's 1x scale (measured in px, longest RevK name)
- [ ] DOSSIER opens Explorer on the folder in the Standalone
- [x] A file dropped while the window is open appears after closing it

Done 2026-12-14 (the window kept, by the user's choice of the same day over browsing on the screen):
- PROGRAMMES: the sources on the left, bank tabs A..H, the 8 x 8 grid (rows pages, columns
  positions), empty slots "—" greyed, the loaded one filled. A click loads and leaves it open.
- PIANO and SYNTH: the raw pianos and samples in their category lists, as before, until the
  section presets load (tickets 06, 07); their bank tabs 1..n come with them. The SYNTH tab lists
  the samples even when the focused layer is ANALOG (named in review, left for ticket 07).
- `rack-render --browse=0|1|2` draws a tab. `tests/browser_test.cpp` at the rack's 1x
  (3195 x 2594): widest factory name "Supreme Mdrn Whl" 204 px at 25.6 px high, in a 244 px room
  (cell 270 x 248 px); a click on A:13 loads Felt Upright, the window stays; bank tab B; the tabs;
  a patch dropped into a new folder while open is a new source after Escape. Known-bad, each seen
  failing: the font at 0.15 of the cell width (the fit), no rescan on close (the drop).
