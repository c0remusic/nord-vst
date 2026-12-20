# Spec: patch menus, navigation, and the patch folder

Status: approved by the user, 2026-12-13 (grilling, four rounds). Tickets in `issues/`.

## Problem

The plugin lists 1151 programs in one flat list sorted by path: the factory twice (`content/ns4p/revh` and `revk`, the same 384 programs) and 11 bundles. Inside a bank, order is alphabetical, so the Nord's own numbering (A:21 White Grand) is lost. The user has no folder of their own to drop patches into, and cannot change the piano without touching the synth, or the reverse, except for the raw sound. Section presets (`.ns4n`, `.ns4y`) are not read at all.

## Decisions

1. **A patch is a program**: the whole panel, a `.ns4p` or a `.nordprog`. Section presets are a separate thing: `.ns4n` (piano) and `.ns4y` (synth), applied to the focused layer of their section.
2. **Nord addressing comes back** (this reopens `.scratch/nord-plugin/issues/14-program-model-scope.md`, point 1). Programs sit in bank A–H, page 1–8, position 1–8, shown as `A:21`. A file's place is read from its CBIN header: bank byte at `0x0C`, slot 0..63 at `0x0E`, page = slot / 8 + 1, position = slot % 8 + 1. Checked against the manual: White Grand is slot 8 = A:21, Felt Upright slot 2 = A:13. Presets carry the same two bytes (RevK: piano banks 1–2, synth banks 1–6). Empty slots stay empty; nothing is compacted.
3. **The patch folder is `Documents\Nord VST\`**, created on first launch. One folder, every type dropped in together; the plugin sorts by extension (`.ns4p`, `.nordprog` → programs; `.ns4n` → piano presets; `.ns4y` → synth presets). The sounds (`.npno`, `.nsmp`) stay in `content/`.
4. **Sources.** Each first-level subfolder of the patch folder is a source (a bundle, "Mes programmes"…); files at the root go to a source "Divers". The factory RevK (programs and presets) stays in `content/`, read-only, always present as source "Usine". Bank addresses are per source, so bundles that all claim Bank G no longer collide. `content/ns4p/revh` is not listed.
5. **Scan**: recursive inside each source, on editor open and when the browser closes (so a file dropped while it was open appears). No disk watching.
6. **The host gets no program list** (no `getNumPrograms`, no VST3 presets). Navigation is on the panel; the host saves state as now.
7. **MENU screen**: a header `Source · A:21 White Grand` with ◄ ► for the previous and next bank; five rows centred on the current program, a click on a row loads it; a column of ▲ ▼ on the right for the previous and next program; a click on the header or on BROWSE opens the browser. No mouse wheel. Rack keys: PAGE = next page, BANK = next bank, LIST = program by program. Empty slots are skipped.
   **Amended 2026-12-14 (ticket 11):** under the header, a PIANO row and a SYNTH row name the focused layers' raw sounds, each with its own ◄ ►; a click on a row's name browses that section's sounds in the list area, on the screen, with no window; the program list shrinks to 3 rows.
8. **Browser window** over the rack: tabs PROGRAMMES / PIANO / SYNTH; sources in the left column; bank tabs A–H (presets: their banks 1..n) on top; an 8 × 8 grid of pages × positions in the middle, empty slots greyed. A click loads and leaves the window open; Escape closes. A DOSSIER button in its header opens Explorer on `Documents\Nord VST\`. **Amended 2026-12-15 (ticket 15):** drawn in the displays' dots, tabs Program / Piano / Sample, keys FOLDER and EXIT; a bank is two columns of four pages, not a grid.
9. **PIANO and SYNTH keys are the Stage's PRESET LIBRARY**: a press turns the MENU screen into the section's preset list, and LIST loads as it turns, onto the focused layer; another press leaves. The screen arrows move through presets the same way while in that mode. No whole-section load (one synth section here; the import already settled on the focused layer). The raw sound walk moves to the sections' own LIST dials: `piano/LIST` already does it for the piano. **Amended 2026-12-14 (ticket 11):** and to the MENU screen's PIANO and SYNTH rows.
10. **STORE**: if the current program is a `.nordprog` in the patch folder, STORE overwrites it. Otherwise (factory, a `.ns4p`, a new program) STORE writes into source "Mes programmes" at the first free slot of the current bank. A `.nordprog` carries its bank and slot in its state. A file without a slot fills the free slots in name order. No STORE AS (the rack has no key for it). **Amended 2026-12-16 (ticket 24):** STORE AS is there: its lamp, or Shift + STORE, asks for a name and a category, STORE then for the place in "Mes programmes", STORE again stores; the program that was there goes to the Recycle Bin. STORE alone is as above; the new file keeps the program's name and category, and is the program loaded from there on.
11. **Presets are sorted by number only.** The Stage's category sort waits on a decoded category byte (research ticket). **Amended 2026-12-15 (tickets 10, 14):** the byte is read; the programs' and sounds' lists on the screen sort by Num, Abc or Cat, and the section presets' will too (tickets 06, 07).

## Out of scope

- Organ presets, Live programs, `.ns4b` backups.
- Writing `.ns4p` back.
- A folder picker or a configurable folder path.
