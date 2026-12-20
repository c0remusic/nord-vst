# 30: NATURAL, the sample's built-in dynamics

Status: after v1 (the features are frozen, the user, 2026-12-16)
Blocked by: 28

The manual (v1.6X p. 28): with NATURAL the sample uses "the built-in dynamic behaviour" of its preset, velocity to the
filter among it, which no panel control shows; NO DYN turns it off; FAST ATK starts the sample later.

The plugin's NATURAL has none of it. The bytes of the 4.x `sty` (version 17, 92 or 108 bytes) that ticket 28 does not
read are where to look; it reads 3, 4, 7, 79 to 81 and 90. `sty[6]` is 0 or 0x7F and goes with the vibrato: the writer
sets VIBRATO AMOUNT to 25, its default, when it is 0x7F.

To do: find the voice's reads of the loaded `sty` in OS v1.66 (the record the loader fills: byte k at 0x154 + 4k for k
1 to 42, byte 0 at 0x150), port them, hold them to runs of patched copies.
