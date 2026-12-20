# 28: PIANO ON and SYNTH ON, held: SOLO

Status: after v1
Blocked by: none

Found on 2026-12-16 while building PIANO ON and SYNTH ON (their press is built; `docs/references.md`, "PIANO ON
and SYNTH ON").

**On the Stage 4** (manual pp. 18, 23, 27): the ON button held for roughly half a second is a SOLO, which
turns this section on and the others off.

**Here** holding either key does what pressing it does. `rack::hold` (`source/plugin/RackGesture.h`) is the
place: the key's section on, the other off.

**Also there, not here:** SYNTH ON moves the focused section: turned on, to SYNTH; turned off, to another that is
on (the firmware run of 2026-12-17, `docs/references.md`, same section). Here the key moves no focus.
