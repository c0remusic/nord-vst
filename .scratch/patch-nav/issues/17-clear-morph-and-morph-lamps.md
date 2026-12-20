# 17: CLEAR MORPH, and the lamps that show a Morph

Status: done
Blocked by: none

Asked by the user on 2026-12-15 ("go pour ceux qui attendent ma décision et les inertes"), from ticket
13's list of the Shift functions with nothing behind them. Manual pages are those of the Nord Stage 4
User Manual v1.6x; lamp numbers are `tools/emit_rack.py`'s.

**On the Stage 4:** "Hold SHIFT and press a MORPH ASSIGN button to CLEAR all Morphs for this source - for
all Layers" (p. 39). Every morphable knob has a lamp lit "after a morph source has been assigned" (p. 39).

**What the plugin has:** a program's Morphs are imported and played (`morph_`, `setMorphDepth`). Nothing
shows that there are any, nothing removes one, and MORPH ASSIGN's keys light and assign nothing.

**What to build:**
- Shift + WHEEL, A.T. or CTRLPED clears that source for every layer, and the MENU display says which.
- A click on CLEAR MORPH (lamp 92) clears the sources whose key is lit; with none lit it says to light
  one first. The plugin's own gesture: the Stage has one Shift for the three keys, a mouse has one lamp.
- The 19 lamps under the morphable knobs light while their parameter, for the focused layers, has a
  Morph: 38, 42, 61, 62, 68, 71, 76, 77, 78, 119, 120, 123, 124, 127, 128, 133, 134, 140, 149 green as
  the Stage's; every one of their parameters takes a Morph (`kMorphs`, `kFxMorphs`).

Not here: assigning a Morph by hand (hold the key, move the knob), which is a ticket of its own.

- [x] A source cleared everywhere, the two others kept; the lamps follow
- [ ] By hand in the Standalone, on a factory program named Whl
