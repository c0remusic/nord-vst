# 03: Import of both layers

Status: ready-for-agent, built (2026-12-16), the full gate pending
Blocked by: 02

**What to build:** a `.ns4p` sets PIANO A and B from their own blocks, loads each lit layer's piano, and takes
the PIANO focuses and GROUP; the note "PIANO B: one piano, layer A's played" goes. A `.ns4n` goes to the
focused PIANO layer (patch-nav spec, decision 1), as a `.ns4y` to the focused SYNTH layer. PIANO's LEVEL
Morphs are read and played. `decodeAhead` prepares both pianos.

- [x] Every parameter of both layers matches `tools/ns4_decode.py` over the factory programs
- [x] A `.ns4n` onto B changes B alone; seen red with the target forced to A
