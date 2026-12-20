# 01 A Wave 2 program to load: is one in the OS image?

Type: research
Status: resolved

## Question

No Wave 2 program file or factory bank exists on this machine. Does the OS v1.24 update carry a
usable program anyway: a default / init program in the ARM image (`bank0_CODE.bin`), the second
image `bank1_CODE.bin` (976,960 bytes, never read so far), the SRAM blocks, or the SPI flash
content the boot reads at `0xC014D8xx` (board id `0x14`)? If one exists: where, in which format
(the v7 schema of `docs/research/wave2-firmware.md` section 1.4, ids `0x6A..0xEB`), and how the
firmware loads it (routine, address). If none does: what a minimal hand-built v7 program needs
(the field layout the loader `0xC01106B8` registers), so ticket 04 can choose.

## Answer

No stored program is in the update: not in `bank0_CODE` (`nw2p` there names a storage volume),
not in `bank1_CODE` (the factory test firmware, "NW2 Test v%d.%02d" at `0xC00936C4`, no `Edt_`
strings), not in the SRAM blocks or the container; the SPI flash that holds programs is not shipped.
But the v7 schema routine `0xC01106B8`, run in unicorn, registers 240 fields with
`{min, max, default, flags}` (default at `+0x18` of the `0xD0`-byte field object built by
`0xC00A5ED0`): the firmware's own default program, field by field (for example `kAmpEnvSus`
default 127). That these defaults are what a blank store boots into is verified on the Stage 4
(nd-matrix-1) and only inferred on the Wave 2. A minimal program for the oracle is therefore every
field at its default, set through the edit framework by id; the byte format of a stored record
(0xA3E bytes per program location) is not known and not needed for that route.

Detail, the 240-field table and what was not checked:
[research/01-programme-par-defaut.md](../research/01-programme-par-defaut.md).
