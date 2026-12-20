# 26: LAYER EFFECTS ON

Status: built (2026-12-16), the full gate pending
Blocked by: none

Found on 2026-12-16 by the audit of the rack's lamps (the user: "y'a aussi pleins d'autres leds qui ne
s'allument pas quand la fonction est active"). Lamp and button numbers are `tools/emit_rack.py`'s.

**On the Stage 4** (manual p. 48): "All effects can be turned On or Off at once by pressing Layer Effects
ON." It is one switch of the program, `common.fxEnable` (block 0, bit 307, default 1), not an edit of the
units: their own ON and lamps are not said to change. ALL FX OFF, beside it, is another key (ticket 16).

**What the plugin has:** key 55 and lamp 118, both bound to nothing, and the field, not imported. It is 1
in the 768 factory programs, so only a user's program can hold it off.

**What to build:**
- one toggle, `fx.on`, on by default, on key 55 and lamp 118 (`show`); a state from before opens on it;
- off, no unit of any layer runs, each layer's sound passing as with its six units off, GLOBAL ones too.
  Switched on again, the units come back with their settings. Read in the firmware before writing it: whether
  a GLOBAL unit counts, and whether a delay's tail is cut;
- `common.fxEnable` imported.

- [x] Off: the output is the one of the six units off in every layer; on again, the one before
- [x] The units' own switches are unchanged by it, and an edit of one while it is off is kept
- [x] An old state and a factory program open with it on; a program with the bit at 0 opens with it off
- [x] `rack_gesture`: the key, and the lamp with it

**Built:** `fx.on`, read where the panel's settings reach the rack: off, every unit's ON reads off there,
the GLOBAL ones too, and the parameters keep theirs. "On again" was tested as heard again, not as the same
samples; an edit of a unit while it is off was not, and the import was tested on built programs, not factory
ones. ASSUMED, nothing in nd-matrix-1's notes says who reads the switch: that a GLOBAL unit is among "all
effects" (manual p. 48), and that a delay's tail ends as it does at DELAY's own ON.
