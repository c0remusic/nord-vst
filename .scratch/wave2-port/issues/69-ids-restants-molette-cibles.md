# 69 WheelDirect 0x83, GateSeqDivider 0x96, ArpTarget 0x6A, AmpEnvTarget 0x6C

Type: research
Status: resolved (the divider with the arpeggiator running: ticket 70)
Blocked by: 65

## Question

Ticket 65 left four v7 ids open: `Edt_Syn_kWheelDirect` (`0x83`), `Edt_Syn_kGateSeqDivider`
(`0x96`), `Edt_Syn_kArpTarget` (`0x6A`) and `Edt_Syn_kAmpEnvTarget` (`0x6C`). The run found no
DSP word at any value. What do they do, if anything, with one part and the arpeggiator off? Read
on the booted Wave 2 ARM.

## Answer

Detail: `docs/research/wave2-firmware.md` 2.2.65 (2026-12-11, listing + run).

- **No edit handler (listing).** The synth Glue edit dispatcher `0xC00B8298` has a case for none
  of the four: `0x83` and `0x96` fall into the jump table's default (`0xC00B82F0`, base `0x81`,
  57 default cases, `0xC00B8498` returns); `0x6A` and `0x6C` are under `0x81`, where only `0x53`
  and `0x55` have a case. Editing one of them sends nothing anywhere.
- **Who reads them (listing).** Over `0xC0000000..0xC0190000`, the getter `0xC008A874` is called
  with an immediate id of the four only once: `0x6A` at `0xC00B8A70`, in the ArpClkEnable (`0x91`)
  case. Neither `0x83`, `0x96` nor `0x6C` is passed to it as an immediate.
- **Who reads them (run).** Every call of the getter traced (`w2_boot.py --show 0xC008A874`) over
  boot, a note on, the mod wheel, and the id carried by CC 12 at several values (as ticket 65):
  2072 to 2081 calls a run. `0x83` (values 1, 2, 3, 4, 0), `0x96` (0, 8, 2, 4) and `0x6C`
  (1, 0, 1) are never read. `0x6A` is read at `0xC00B8A70` only: 8 times in each run, 11 in the
  run that edits it (once more per edit). The trace finds `0x6A` where the listing puts it: the
  positive control of the method.
- **`ArpTarget 0x6A` (listing).** In the ArpClkEnable case, when `ArpTarget == 1` and the part is
  in `SlotGroup 0x54` (`SlotGroup & (1 << [obj + 0x58])`), bit `1 << part` is set in the arpeggiator
  object's mask `[[0xC0413964] + 0x5C]`, else cleared. The mask's readers (`0xC014C8B8`,
  `0xC014C914`, `0xC014C964`, `0xC014C9B4`, `0xC014CAA0`, `0xC014CADC`) test bits 1, 2 and 3 to
  hand parts 1 to 3 the clock list of the lowest part whose bit is set; part 0 takes its own list
  without testing any bit. So ArpTarget shares one part's arpeggiator with other parts of a slot
  group: with one part it changes nothing. A multi-part rule; parts are out of scope (map).
- **`AmpEnvTarget 0x6C` (listing).** Its only immediate uses as an id are two calls of
  `0xC00A2B14`, which appends (object, id) to a list: page lists of the panel (one with `0x65`,
  `0x7F`, `0x6A`, `0x69`, `0x6B`, `0x6C`, `0x6D`, `0x6E`, one with `0xB1..0xB5` and `0x6C`). Like
  `0x69` and `0x6B` (ticket 65), a target for a slot group; on the ARM it reaches no getter.

## Not done

- `GateSeqDivider 0x96` with the arpeggiator running: done by ticket 70 (no arp effect; read inline
  only by the pattern copy and paste). The GatePtnAcc case (`0xC00B8D54`) reads
  `0x98`, `0x99`, `0x97`, `0x8B`, not `0x96`.
- A read that bypasses the getter: none for `0x83`, `0x6C` (ticket 71, read watch on the value
  table) or `0x96` (ticket 70).

## Plugin

Nothing to port: with one part and the arpeggiator off, none of the four changes what the voice
plays.
