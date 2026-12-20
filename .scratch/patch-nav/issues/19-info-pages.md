# 19: INFO, the piano and the sample

Status: done (2026-12-16), to check by hand in the Standalone
Blocked by: none

Asked by the user on 2026-12-15 ("go pour ceux qui attendent ma décision et les inertes"), from ticket
13's list of the Shift functions with nothing behind them. Manual pages are those of the Nord Stage 4
User Manual v1.6x; lamp numbers are `tools/emit_rack.py`'s.

**On the Stage 4:** Shift + PIANO SELECT "displays some additional info about the currently selected model,
such as its version number and its exact size" (p. 25); Shift + the left dial on the SAMPLE LIBRARY page
"toggles the screen to show information about the sample, such as its size and version, in place of the
category name" (p. 28).

**What the plugin has:** the file's size, and its header (`npno.hpp`, `category.hpp`), version included.

**What to build:** lamp 23 (PIANO's INFO) opens the page on the MENU display. The rack has no INFO words for
the sample; its page can take the left dial, which does nothing today in SAMPLE LIBRARY.
A new page: shown to the user before any code (approved on 2026-12-15, "Oui, code-les").
