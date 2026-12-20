# Glossary

**Programme** — A plugin program: a `.nordprog` file in the program directory, written by STORE and read back in any project.
_Avoid_: preset, patch.

**Programme Stage** — A program from a Nord Stage 4: a `.ns4p` file, as Clavia's factory banks ship it. It is imported into the plugin; it is never a Programme itself.
_Avoid_: Nord program, ns4p (in prose).
**Preset Stage** — A one-section preset from a Nord Stage 4: a piano preset (`.ns4n`) or a synth preset (`.ns4y`). It sets one section's layer, where a Programme Stage sets the whole instrument.
_Avoid_: preset (alone), library entry.
**Sound reference** — The 32-bit hash by which a Programme Stage or Preset Stage layer names the piano or sample it plays, computed from the sound's file name. A synth layer in oscillator mode keeps a stale one that names nothing it plays.
_Avoid_: sound id, sample link.
