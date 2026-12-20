# `.nordprog` carries the whole model

Type: grilling
Status: resolved
Blocked by: 03

## Question

Today a `.nordprog` holds the host state of the panel's 84 parameters (ticket 14). How does it change to carry the whole model, so that importing a Programme Stage, storing it and reloading it gives back every field?

What happens to the `.nordprog` files already written, and what is the round-trip test over the factory corpus?

## Answer

Resolved 2026-11-25 (grilling with the user).

- **One state format.** The model lives in an `ns4` child node of the same
  `ValueTree` that `getStateInformation` writes (`PluginProcessor.cpp`), and
  holds the 24 raw blocks as a binary property. A `.nordprog` stays the exact
  bytes the host is given, and `saveProgram` does not change.
- **No sync with today's panel.** Until the redesign, the 84 panel parameters
  and the model live side by side. The model is stored and restored, and
  nothing translates between the two: that code would be thrown away when the
  redesigned panel binds to the model.
- **Old `.nordprog` files** (no `ns4` node) load as they do today. The model
  then takes a fixed factory program, "Royal Grand 3D" (bank C), because a
  factory program is valid by construction and an all-zero state may not be.
- **The round-trip test:** import every Programme Stage of the RevK backup and
  of the 9 Signature Sound Banks, STORE each as a `.nordprog`, reload it, and
  compare the 24 blocks with the source. 3.13 files must match the source byte
  for byte; older versions must match their converted bytes. Known-bad input:
  a flipped bit in a stored block must be caught.
- **Writing a `.ns4p` back for a real Nord is out of this map.** The raw blocks
  keep that door open.
