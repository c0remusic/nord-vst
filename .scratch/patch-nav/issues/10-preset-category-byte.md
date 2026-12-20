# 10: Research: the presets' category

Status: done (2026-12-15)
Type: research
Blocked by: none

**Question:** where a `.ns4n` / `.ns4y` (and a `.ns4p`) keeps the category the Stage 4 sorts presets by ("Cat" soft button, manual p. 13 and p. 42), and the firmware's name table for it. Swept across all 480 RevK presets, never one file. Method as in commit 83b4c51 for samples (the firmware's static tree) and `jun6v-format-preset-decode`.

Not blocking: presets are sorted by number until this is answered (spec, decision 11). An answer opens a ticket for the category sort in the browser and on the screen.

## Answer

2026-12-15: the byte at 0x10 of the CBIN header, for the three kinds; the names are the sets the
firmware's constructor at 0xC0246AAC makes (`patchCategory` in `source/nsmp/category.hpp`, test
`category`; details in `docs/references.md`, Categories). A `.nordprog` has no such header, so no
category. The sort itself (Num / Abc / Cat) is the next ticket, its screen to be approved first.
