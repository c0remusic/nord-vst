# 22: KEYBOARD SPLIT and SET KEY

Status: done (2026-12-16)
Blocked by: none

Asked by the user on 2026-12-15 ("go pour ceux qui attendent ma décision et les inertes"), from ticket
13's list of the Shift functions with nothing behind them. Manual pages are those of the Nord Stage 4
User Manual v1.6x; lamp numbers are `tools/emit_rack.py`'s.

**On the Stage 4** (p. 39): SPLIT held opens KEYBOARD SPLIT, where the three points (Low, Mid, High) take one of
11 notes, C2 to C7, or go off, and their crossfade is off, 6 or 12 semitones each side. Shift + SET KEY "shifts the
position of the currently selected split point".

**What the plugin has:** the split and its crossfades are played and imported (`ZoneTable.h`, `setSplit`); SPLIT ON
switches them; nothing on the panel edits them. Lamps 93 and 94 (two of the three over ON/SET) are dark.

**What to build:** the page on the MENU display, opened by a hold of SPLIT's key and by SET KEY (lamp 95); the
three lamps over ON/SET lit for the points in use. Shown to the user before any code.

**Built:** the page as mocked up and approved on 2026-12-15 (`MenuPages.h` splitScreen). Holding SPLIT or a click on
SET KEY opens it; ▲ ▼ and the PROGRAM dial move the inverted cell; Low, Mid, High choose a point, and pressed again
turn it off or on (the user's "Oui", 2026-12-16). Lamps 93, 88 and 94 show the points in use.
