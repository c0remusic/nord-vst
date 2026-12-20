# 09: Content moves: factory presets in, bundles out

Status: done (2026-12-14)
Blocked by: 02

**What to do:**
- copy the RevK `Piano Preset` and `Synth Preset` folders from `Downloads\Nord Stage 4 Sound Library\Factory Restore\Nord Stage 4 Factory Restore RevK v1.66\` into `content/` beside `content/ns4p/revk` (gitignored; `docs/references.md` says where they came from);
- move the 11 bundles from `content/programs/` to `Documents\Nord VST\`, one subfolder each. **Ask the user before moving**: the user approved the plan on 2026-12-13, not the move itself.

`content/ns4p/revh` stays on disk, unlisted (ticket 02).

Also `tools/ns4pbundle_extract.py`: it still writes programs to `content/programs/<bundle>/` and its docstring still names `availablePrograms`; since ticket 03 the plugin lists `Documents\Nord VST\` instead, so its program destination moves there.

Done already (2026-12-14, ticket 01): the RevK presets copied to `content/ns4n/revk` and `content/ns4y/revk`.

- [x] Usine lists 384 programs, 96 piano and 384 synth presets
- [x] The 11 bundles show as 11 sources with their programs at their header slots

Done 2026-12-14, on the user's go ("09 d'abord"):
- the 11 bundles **copied**, not moved, to `Documents\Nord VST\<bundle>`: 383 files, hashes equal
  to `content/programs`. `content/programs` stays as the fixture of `patch_library`, `patch_slot`
  and `stage_import`; moving it would have turned their bundle checks into silent skips. Both boxes
  are `patch_library`'s corpus checks, on those same bytes;
- `tools/ns4pbundle_extract.py` writes programs to a patch folder argument, by default
  `Nord VST` in the Documents known folder (CSIDL_PERSONAL, as JUCE resolves it); run on `EP Classics Bundle` into a scratch folder, its 64 programs equal the copy;
- `docs/references.md` says where `content/ns4*/revk` and the bundles come from.
