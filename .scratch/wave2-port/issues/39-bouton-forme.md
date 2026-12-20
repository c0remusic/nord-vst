# 39 Which control moves the shape base

Type: research
Status: resolved
Blocked by: 38

## Question

The shape word of wave 7 (ticket 38) follows the base `DM(0xC1CF0)`. Which panel control or CC writes
it?

## Answer

Detail: `docs/research/wave2-firmware.md` 2.2.37 (2026-12-09, run + listing).

- **CC 38** (run). `w2_boot.py`, note on, then CCs 1..119 at 100 one per event (9, 12, 13, 14 and
  32 left out): CC 38 alone writes `DM(0xC1CF0)`, `0x3E93264C` = 100 / 127 - 0.5, the scale of CC
  60's word next to it (`DM(0xC1CF1)`, ticket 20). CCs 39, 40, 44, 45, 46, 47, 78, 80 and 109
  write `DM(0xC1CF2)` / `DM(0xC1CF4)` (0 here).
- **Osc Ctrl, inferred.** The ARM's parameter address tables hold `0xC1CF0` at `0xC01AA004` and
  `0xC1CF1` at `0xC01AA6F4`; the editor names list `Edt_Syn_kOscCtrl` after `kOscPos`, and the
  display strings hold "Osc Ctrl". The id-to-table link is not read; the name rests on the CC and
  the naming.

Not done: the scale at other values (one point, as CC 60's), and the knob's mapping on the plugin
panel.
