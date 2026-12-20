# A sound the library lacks

Type: grilling
Status: resolved
Blocked by: 02

## Question

What does the plugin do when a Programme Stage names a piano or a sample that is not installed? For example, a program uses a piano that is absent from `content/piano`, or a sample that only exists in a bank the user never downloaded.

The options are: load the program silent for that layer and show it; substitute the nearest sound of the same type; or refuse the program. The repo's `CLAUDE.md` refuses substitutes for content, which weighs against the second.

## Answer

Resolved 2026-11-25 (grilling with the user).

**A missing sound is an anomaly, not a normal state.** On a complete library, no
factory program names a sound that is absent. The 1 498 references that a layer
actually plays all resolve. The 1 119 references that do not resolve are all on
synth layers in oscillator mode: they are leftovers of a previous sample, which
the instrument does not play. Of their 6 distinct hashes, 5 name samples in the
user's `Nord Stage 4 Sound Library/Nord Sample Library` zips. The sixth, 1 088
references, names `SymphStr Legato Amb_ProjectSAM 4.1`, an older version of the
`4.12` that the backup ships.

So:
- **The browser lists every Programme Stage and Preset Stage.** It does not
  filter on installed sounds.
- **A synth layer counts as playing a sample only when its sample-mode bit
  (`+8`) says so.** Otherwise its reference is ignored, never reported.
- **Loading a program whose playing layer names an unresolved sound refuses it.**
  The message names the sound and its bank, from a hash-to-name catalogue built
  from the library's file names (no audio read). For example: "missing
  `Fat Bass 1_Mini CL 4.1` (Synth bank)".
- **The model stores the reference hash raw.** STORE gives it back untouched,
  and nothing about its resolution is kept in the program.
- **Resolution happens at every load**, so a sound installed later and rescanned
  is found without re-saving anything.
