# 14: LIST's sorts: Num, Abc, Cat

Status: done (2026-12-15), to check by hand in the Standalone
Blocked by: 10

**What to build:** the Stage 4's three sorts on the MENU display's list (manual p. 12 and p. 41), on the
mock-up the user approved on 2026-12-15 ("Oui, code-le").

- The header: `Program`, `Piano` or `Sample A`, and the current item's category at its right end.
- Num: the order of the banks (the sounds': of their files). Abc: by name. Cat: by category, then name;
  what has no category (a `.nordprog`) comes last. Case does not count.
- Abc or Cat pressed again shows its groups (first characters, or categories) with the number of items
  in each. A row goes to the group's first item and back to the list; ▲ ▼ and the dial go group by
  group; the key again, or EXIT, goes back to the list.
- PAGE over a list in Cat goes to the next category's first item.

**The plugin's own choices:**

- The programs' list is the loaded program's source only (Usine, a bundle), as PAGE and BANK move:
  an address shows once. BROWSE is where to change source. Before, the list ran over every source.
- PAGE goes to the next letter in Abc, where the manual says nothing.
- A group's ▲ ▼ load its first item at once; the Stage only moves a cursor until the key is let go.
- One sort for the three lists, kept while the editor is open, not saved.
- BROWSE, the source and the count `9/767` leave the list, for want of room.

Checks:

- [x] `menu_list`: the orders, the groups, the row's group
- [x] `oled_screen`: the key lit, the groups' counts, no text cut or drawn twice
- [x] `editor_steps`: each sort's step, PAGE, the categories' row and arrows, EXIT's two levels
- [ ] By hand in the Standalone
