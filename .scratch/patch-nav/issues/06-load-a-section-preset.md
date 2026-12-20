# 06: Load a section preset onto the focused layer

Status: ready-for-agent, built (2026-12-15), the full gate pending
Blocked by: 01

**What to build:** opening a `.ns4n` sets the focused PIANO layer, and a `.ns4y` the focused SYNTH layer, from the preset's piano or synth blocks, leaving the other section and the other layer untouched. The sound the preset names is loaded by hash, as `importStageProgram` does. Spec, decisions 1 and 9; `.scratch/ns4p-import/map.md` already decided "a Preset Stage applies to the selected layer of its section".

Known: ns4p-import ticket 01 found that presets carry the program's piano or synth blocks byte for byte. Not known: `source/ns4/program.h` reads `.ns4p` only (tag check), and whether a preset's block is one layer or the whole section (which of its layers goes to the focused one). Find that across all 480 RevK presets before building; that is why this ticket was `needs-triage`.

**Answer (2026-12-15)**, over the 480 RevK presets, the 480 Rev H ones and the OS image; the whole of it in `docs/references.md`, "Section presets":
- A preset is its whole section, every layer in it, always.
- The focused layer takes the first layer scene I lights, A when none is: A for 478 presets, B for two.
- Only the layer's own blocks are copied: LEVEL, PAN and LEVEL's Morphs stay. The target layer lights.
- GROUP (a `.ns4y`) and every GLOBAL go off, as on the Stage (the user's choice, 2026-12-15).
- A preset whose sound the library lacks, or whose wave is not ported (5 of 384), is refused and named, nothing changed.
- The plugin has one piano and no PIANO focus: a `.ns4n` sets that piano.

`openLater` opens `.ns4n` and `.ns4y` files; the keys that call it are ticket 07's.

- [x] The block layout of `.ns4n` / `.ns4y` written down from the whole corpus, with the decoder (`tools/ns4_decode.py`) and a C++ reader test
- [x] Loading a preset changes only the focused layer's parameters: test diffs every parameter before and after
- [x] Seen failing first with the layer index forced to the other layer
