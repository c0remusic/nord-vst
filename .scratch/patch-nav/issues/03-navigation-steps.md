# 03: Navigation steps over a source

Status: done (2026-12-14), hand check pending
Blocked by: 02

**What to build:** framework-free steps over one source's grid, replacing the flat walk of `NordVstEditor::step` and `MenuList.h`: next and previous program, next page, next and previous bank. Empty slots are skipped; stepping past the last filled slot of the last bank wraps to the first. The same steps serve the preset grids. Spec, decision 7.

Rack mapping (`source/plugin/RackLayout.h`): `menu/LIST` = program by program, `menu/PAGE` = next page, `menu/BANK` = next bank. Today PAGE and BANK are `Button::prev` / `Button::next`; they change meaning here.

Also from ticket 02: the editor creates `Documents\Nord VST\` when missing (`juce::File::userDocumentsDirectory`), calls `scanLibrary` on open and when the browser closes, and saves the current source (by folder path: a subfolder may be named Usine or Divers) and file key in the state; a project whose file is gone opens on nothing loaded and says so on the MENU screen.

- [x] Test: skip of empty slots, page step from the middle of a page, bank step into an empty bank (goes to the next bank that has anything), wrap
- [x] Seen failing first with the skip removed
- [ ] Checked by hand in the Standalone: PAGE, BANK, LIST from a factory program (not done: the app access card timed out)

## Comments

2026-12-14: steps `stepPatch`, `stepPage`, `stepBank` and `find` in `source/ns4/patch_library.h`, tested in `patch_library` (seen failing with the empty-slot skip removed: three checks red). The rack generator names the keys `Button::page` / `Button::bank` (`tools/emit_rack.py`), `RackGesture` asks `Command::programPage` / `programBank`. The editor lists every source's programs in place order (`listPrograms`, rescanned when the browser closes), and LIST, PAGE, BANK move inside the loaded program's source; the browser groups programs by source. The processor creates `Documents\Nord VST` (`patchFolder`), STORE writes to its `Mes programmes` (the slot rule stays ticket 08's), a program outside the content is named by its full path (old states' content-relative names still resolve), and a saved program whose file is gone puts "<name>: file not found" on the MENU screen (`program_store`, seen failing while the note was set before the samples reload cleared it). The source is not stored apart: the file's path names it.

Consequence until ticket 09: the 11 bundles still in `content/programs` are no longer listed.
