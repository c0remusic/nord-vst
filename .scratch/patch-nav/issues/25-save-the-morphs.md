# 25: The Morphs, saved with the project and by STORE

Status: built (2026-12-16), the full gate pending
Blocked by: 06 (it works in `PluginProcessor.*` at the same time)

Found on 2026-12-15 while building ticket 17. Older than it: `.scratch/analog-port/issues/15` names it
among what it left out.

**What is wrong:** a Stage program's Morphs are read when the program loads and kept in `morph_`, which is
no parameter and is in no saved state. `NordVstProcessor::stateTree()` writes the parameters, the sounds,
the split and the program's name. So a project opened again, or a program kept with STORE, plays with no
Morph: the mod wheel does nothing any more. Loading a `.nordprog` over a program also keeps the Morphs of
the one before, as nothing clears them.

**What to build:** the depths that are not 0 in the state tree, read back with it; a state that holds none
clears them.

- [x] A program with Morphs saved, another loaded, the first opened again: the same depths, and only those
- [x] A state from before: opens with no Morph, as it does today

**Built:** the state tree has a `MORPHS` child, with a child for each control that has a Morph: its id and
its depth from each source. It is read into the processor's own Morphs and taken off the tree, so a depth
cleared since is not saved again. Seen red before the change (`program_store_test`).
