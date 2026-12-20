# 20: KB SYNC and EXCLUDE

Status: done (2026-12-16), to check by hand in the Standalone
Blocked by: none

Asked by the user on 2026-12-15 ("go pour ceux qui attendent ma décision et les inertes"), from ticket
13's list of the Shift functions with nothing behind them. Manual pages are those of the Nord Stage 4
User Manual v1.6x; lamp numbers are `tools/emit_rack.py`'s.

**On the Stage 4:**
- KB SYNC, Shift + ARP RUN (p. 37): "the arpeggiator or gate will be reset any time a new note is played
  after all keys have been lifted"; off, new notes "conform to the grid".
- EXCLUDE, Shift + KB HOLD (p. 36): KB HOLD "affects all Layers of the Synth Section"; EXCLUDE takes the
  focused layer out of it.

**What the plugin has:** the arpeggiator's clock, never reset at a key (ticket 14's decision 5); KB HOLD as
a toggle of each layer, where the firmware holds one common switch (`synth.kbdHoldEnableCommon`) and one
enable a layer (`kbdHoldEnableLayer`, default on). Both are in the program; the import multiplies the two.

**What to build:** lamps 58 and 57.
- KB SYNC: `synth.<l>.arp.kbsync`, imported from `arpKbdSync`; the reset read in the firmware (the Glue's
  arpeggiator key path, `0xC01DCD04`), not guessed.
- KB HOLD becomes the section's, with `synth.<l>.kb.exclude`; a saved state's three toggles are read as
  before (an old-state test).

## Built (2026-12-16)

**KB SYNC** (`synth.<l>.arp.kbsync`, lamp 58). The reset is not in the arp engine's key path, as this
ticket supposed, but in a filter in front of it (0xC02BBB54) that counts the keys down behind KB HOLD: at
the first one the layer's clock restarts and the sounding step is released (0xC01215C0, 0xC023CA20).
VERIFIED by a unicorn run of the filters, the clock and the player (`tools/ndm1_arp_oracle.py`,
`synth_arp_test`). Under KB HOLD each new chord restarts the pattern: its first key frees the chord held,
which is ASSUMED (analog-port ticket 14).
One departure: on a clock that has not ticked yet the firmware would stay silent until the next point; the
plugin plays step 0, as a bounce starts on such a clock and the Stage 4's has run since its boot.

**EXCLUDE** (`synth.<l>.kb.exclude`, lamp 57). KB HOLD is `synth.kb.hold`, the section's. A program's two
fields are read one for one, and a section preset writes its layer's EXCLUDE. A state from before version 8
keeps which layers hold. Host automation written on the three old KB HOLD parameters finds them gone.

**Found on the way, ported after it:** ARP RUN switched on restarts the clock too, KB SYNC on or off, and
so do ARP and POLY switched under it (the Glue's case 0xC011DD78; its restart 0xC011E6B8 run in unicorn).
