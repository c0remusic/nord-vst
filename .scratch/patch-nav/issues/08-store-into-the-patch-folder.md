# 08: STORE into the patch folder

Status: done (2026-12-14)
Blocked by: 02

**What to build:** `NordVstEditor::storeProgram` changes target:
- current program is a `.nordprog` inside `Documents\Nord VST\`: overwrite it;
- otherwise (factory, a `.ns4p`, nothing loaded): write a new `.nordprog` into `Documents\Nord VST\Mes programmes\` at the first free slot of the current bank (then the next banks), named as today (loaded sound, unique).

The `.nordprog` state gains its bank and slot, so ticket 02 places it without guessing. No STORE AS. Spec, decision 10.

- [x] Test: overwrite keeps the slot; a store from the factory lands in the first free slot; a full bank spills to the next
- [x] A `.nordprog` saved before this ticket still opens (no slot: placed by name)
- [x] Seen failing first with the overwrite branch removed

Done 2026-12-14:
- the place is two properties, `bank` and `slot`, on the tree `saveProgram` writes (the same tree as
  the host's state, `stateTree()`); `setStateInformation` drops them, so the session's own state never carries them and a loaded program
  stored again elsewhere gets its new place. `ns4::scanLibrary` takes a `NordprogSlot` reader (the
  library stays framework-free), which `scanPatches` gives; a place out of range is ignored;
- `ns4::firstFree(grid, bank)`: the bank's first free slot, then the next banks, wrapping past H;
  none when all 512 are full (STORE then does nothing);
- tests: `editor_steps` presses the rack's STORE on the real editor (factory: one new file at the
  first slot of the program's bank; that file loaded: STORE rewrites it, one file, same place; the
  bank full of 64 placed files: the next bank's first slot). `program_store`: a placed file at B:16,
  one without a place by name, both open, the session's state carries no place. `patch_library`:
  `firstFree` cases and the reader. Known-bad, each seen failing: the overwrite branch removed (one
  FAIL), the place never written (two FAILs).
