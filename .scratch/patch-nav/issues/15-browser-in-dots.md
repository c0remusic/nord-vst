# 15: The browser window in the displays' dots

Status: done (2026-12-15), to check by hand in the Standalone
Blocked by: 14

**What to build:** the window BROWSE opens (ticket 05) drawn as the rack's displays are, on the mock-up
the user approved on 2026-12-15 ("Oui, code-la"): 430 x 342 of the MENU display's dots, its small font,
its inverted keys and titles, opaque over the rack.

- Header: `Program | Piano | Sample`, the one shown lit; `FOLDER` and `EXIT` at the right.
- Left column: the groups (sources or categories) and how many items each has.
- Program: bank keys A..H, and the bank's 64 places in two columns of four pages, `A:13 Felt Upright`,
  `A:34 -` when empty; the loaded one framed. The 8 x 8 grid goes away.
- Piano and Sample: the group's items in two columns of 31.

**The plugin's own choices** (the mock-up did not draw them):

- A list longer than two columns has ◄ ►, a column at a time, with `1-62 / 204` beside them; the wheel
  does the same.
- More groups than the column's 28 rows: ▲ ▼ on its last row, and the wheel.
- A click on the source that holds the loaded program opens its bank; on another, bank A.
- The underscores of a file's name are shown as spaces.

Checks:

- [x] `browser`: a dot is the MENU display's; no factory name cut; no part over another; a click on A:13
      loads Felt Upright and the window stays; the banks, the tabs, a long list's columns, the groups'
      arrows; FOLDER; the patch dropped while open
- [x] `rack_render --browse=0|1|2` looked at beside the mock-up
- [ ] By hand in the Standalone
