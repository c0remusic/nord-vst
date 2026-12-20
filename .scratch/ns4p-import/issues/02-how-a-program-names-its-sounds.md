# How a program names its sounds

Type: research
Status: resolved

## Question

How does a Programme Stage, or a Preset Stage, point at the piano and the sample it plays? nd-matrix-1 says: piano layer +28..+60, a 32-bit MurmurHash2 over the `.npno` file stem; synth layer +26..+58, a 32-bit `nord_name_hash` over the `.nsmp4` stem.

Confirm or refute this on the factory backup (`Nord Stage 4 Factory Restore RevK v1.66.ns4b`, a zip). It is a closed world: every reference of its 384 programs must resolve to a piano or sample file inside the same archive. Report the count that resolves, the exact hash (seed, case, what exactly the stem is), and what a reference to an absent sound looks like.

## Answer

Confirmed on the RevK v1.66 backup: 1498 of 1498 sound references resolve, with 0 unresolved and no zero hash. Hash: MurmurHash2 with 4-byte blocks read big-endian, seed 0 (`h = len`), over the exact file stem (no extension, case and double spaces kept). Piano bits `+28..+60`, synth bits `+26..+58`, valid only when synth bit `+8` = 0. Oscillator layers keep a stale hash, which may point outside the archive (1119 cases, 6 real Nord samples). An absent sound is therefore an ordinary hash that fails the lookup. Details: [research/02-sound-references.md](../research/02-sound-references.md).
