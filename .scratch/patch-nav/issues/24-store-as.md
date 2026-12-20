# 24: STORE AS

Status: done
Blocked by: none

Asked by the user on 2026-12-15 ("go pour ceux qui attendent ma décision et les inertes"), from ticket
13's list of the Shift functions with nothing behind them. Manual pages are those of the Nord Stage 4
User Manual v1.6x; lamp numbers are `tools/emit_rack.py`'s.

**On the Stage 4** (p. 41): Shift + STORE asks for a name (and a category), then for the place, then stores.

**What the plugin has:** STORE, which names a new program after its sound (ticket 08). Spec decision 10 left STORE AS
out because "the rack has no key for it"; it has the words STORE AS... and lamp 100.

**What to build:** lamp 100 opens STORE PROGRAM AS on the MENU display, typed on the computer's keyboard; the category
from the firmware's list; then STORE PROGRAM TO, the bank and the place. Amends spec decision 10.
Two new pages: shown to the user before any code.

**Built (2026-12-16)**, from the mock-ups approved on 2026-12-15 (`source/plugin/MenuPages.h`):
- The lamp, its words or Shift + STORE open STORE PROGRAM AS, the lamp lit until the program is stored. The name starts as
  the loaded program's, 16 characters at most (all but one of the Stage 4 programs here fit).
- A character, clicked or typed, replaces the one at the cursor, as on the Stage; at the end it is added. The PROGRAM dial,
  PAGE and the arrow keys move the cursor. Cat lists the firmware's program categories by name.
- STORE opens STORE PROGRAM TO at the first free place of the loaded program's bank (the Stage 4 opens on the program's own
  place, p. 40; a second STORE would then replace it). Dial and ▲ ▼: a place; ◄ ► and BANK: a bank; PAGE: a page.
- STORE again stores there, in "Mes programmes". A program already there is replaced, as the manual says, and goes to the
  Recycle Bin. The same name at another place makes "Name 2".
- The category is in the `.nordprog`, as the firmware's code; STORE keeps it, and the list's Cat sort reads it.
- Not built: storing a section preset (p. 42), which would need a preset file of the plugin's own.

**STORE alone, from a program of the factory (2026-12-16):** the new file took its sound's name, had no category, and the
factory program stayed the one loaded, so a second STORE made a second file. On the Stage 4 the name does not change
(manual p. 13). Firmware (OS v1.66): after STORE, Program 2, STORE, the display shows A:12 and the program's name (run);
STORE takes the name and the category of the loaded program from the program list (disassembly, 0xC014F6D0 and 0xC014BDC4;
not run with a category, the harness has no list to give one). The plugin does the same through STORE AS's own path.

**The other keys during a STORE (2026-12-16):** TAP/SET, TRANSP and a held SPLIT opened their page and lost the name
typed. Firmware (OS v1.66, each key pressed alone, then on STORE PROGRAM AS and on STORE PROGRAM TO): TAP/SET and TRANSP
change and show nothing there, SPLIT flips the split with no page, held or not, and the next STORE goes on with the name.
The plugin does the same. PIANO INFO's lamp does nothing there either (ASSUMED, not on that run).

**Names (2026-12-16, the user):** both displays show a name's `_` as a space. The name typed on STORE PROGRAM AS, the files,
the states and the lists' order keep it.
