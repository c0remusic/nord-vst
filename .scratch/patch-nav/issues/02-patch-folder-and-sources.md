# 02: The patch folder, its sources, and the scan

Status: done (2026-12-14)
Blocked by: 01

**What to build:** the library model. `Documents\Nord VST\` is created when missing. Sources: "Usine" (the RevK programs and presets in `content/`, read-only, always present), one per first-level subfolder of the patch folder, and "Divers" for files at its root. Each source is scanned recursively and its files sorted by extension into programs (`.ns4p`, `.nordprog`), piano presets (`.ns4n`) and synth presets (`.ns4y`). Each kind is a grid of banks × 64 slots, placed by ticket 01's reader. Spec, decisions 3–5 and 10.

Rules to pin in a framework-free test:
- `content/ns4p/revh` is not listed.
- A file without a slot (a `.nordprog` from before ticket 08, or a header the reader refuses) fills the free slots in name order, from bank A.
- Two files claiming the same slot in one source: the first by name keeps it, the second goes to the first free slot. Nothing is dropped.
- Rescan is a call the editor makes (on open, on browser close); no file watching.

- [x] Test on a temporary folder: sources, types, revh absent, slotless files, a collision
- [x] Seen failing first with the collision rule removed
- moved to ticket 03, where the editor first walks sources: creating `Documents\Nord VST\`, and the state (current source and file key, a missing file opening on nothing loaded and said on the MENU screen)

## Comments

2026-12-14: `source/ns4/patch_library.h` (`scanLibrary(content, patchFolder)`), framework-free; test `patch_library` on a built folder and on the content with `content/programs` standing for the patch folder (384 / 96 / 384 factory, 11 bundles, 383 programs, each at its header's place). Seen failing with the "slot already taken" test removed (four checks red). Two rules added by the review: a scan never throws (unreadable entries skipped), and a preset's header bank is honoured only below 8 (ASSUMED, the manual gives no preset bank count; factory uses 6), others go to the first free slot. Not done here: the plugin does not call it yet, nothing creates the Documents folder (ticket 03). Open for 03: a subfolder named Usine or Divers gives two sources of one name; key the saved state by folder path, not by name.
