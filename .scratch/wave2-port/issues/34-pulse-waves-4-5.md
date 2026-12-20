# 34 Bank 0 waves 4 and 5

Type: task
Status: resolved
Blocked by: 33

## Question

Waves 4 and 5 (types 4 and 5) share wave 3's routine `0x1216B0` (ticket 33). Which words do their
edits write, and does the pulse port play them as the oracle does?

## Answer

Detail: `docs/research/wave2-firmware.md` 2.2.31 (2026-12-09, run).

- Wave 4: routine word `0x851216B0`, width `DM(0xC1D46)` = `0x2AAAAAC0` (`w = 0x55555580`, a third
  of the cycle), output gain of channels 0..2 = 0.2.
- Wave 5: routine word `0x861216B0`, width `0x0CCCCCD0` (`w = 0x199999A0`, a tenth), output gain
  0.25 (written, equal to the boot's).
- So the three pulse waves differ only in width and gain. `osc.json`: 207 cases (34 `wave4,*`, 34
  `wave5,*` added), 0 failed, with no change to the port.

Not done: bank 0's other types.
