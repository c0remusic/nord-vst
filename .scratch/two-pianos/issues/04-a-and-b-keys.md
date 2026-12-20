# 04: The A and B keys

Status: ready-for-agent, built (2026-12-16), the full gate pending
Blocked by: 02, and a slot for `tools/emit_rack.py`, `RackLayout.h` and `PluginEditor.*`, which the effects
and patch-nav sessions edit

**What to build:** the PIANO keys A and B work as SYNTH's layer keys: a press focuses the layer and its
effects, a hold lights it or puts it out, and the focused one's lamp blinks beside another lit one. The
display names the focused layer's piano (the letter comes with patch-nav's PIANO A and B rows); the piano lists and dials step that layer's piano.

- [x] `rack_gesture`: press, hold and lamps of both keys
- [x] `editor_steps`: stepping the piano with B focused loads B's and leaves A's
