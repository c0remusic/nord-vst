# 70 GateSeqDivider 0x96 with the arpeggiator running

Type: research
Status: resolved
Blocked by: 69

## Question

Ticket 69 found `Edt_Syn_kGateSeqDivider` (`0x96`, 0..8, default 4) never read through the getter
with the arpeggiator off, and left one case open: does it change what the voice plays with the
arpeggiator and its gate pattern running? Read on the booted Wave 2 ARM.

## Answer

Detail: `docs/research/wave2-firmware.md` 2.2.66 (2026-12-11, listing + run).

- **The run.** `w2_boot.py` with the arpeggiator on: rate CC `0x4A` = 127 (fastest clock), gate
  pattern CC `0x49` = 127 (`kArpModePtn`), ArpRun CC `0x4D` = 127, a note on, then CC 12 carrying
  `0x96` (as ticket 65) at 0 in one run and 8 in the other, 950 M instructions each. Traced: every
  getter call, the record player `0xC014BE68`, the Glue arp listener `0xC00BDA24`, the voice
  note-on `0xC0131CD4`, the pattern compiler `0xC014CB84`, the rate update `0xC00B61E8`.
- **The arpeggiator ran.** 190 player calls, 199 listener events, 120 arp note-ons (`lr
  0xC00BDAB4`), 17 compiles; the gate pattern ids `0x95`/`0x97`/`0x98`/`0x99` and `0x8B` are read
  at their sites (`0xC00B8D60..0xC00B8D90`).
- **Divider 0 and 8 give the same run.** The two histograms of (routine, r1, lr) are identical
  line for line (176 lines). `0x96` is never read through the getter.
- **Positive control.** The same run with CC 12 carrying `ArpRateClkDiv` (`0x92`) = 0: one more
  rate update, 95 arp note-ons instead of 120. The edit lands and the counts see a change of rate.
- **Where `0x96` goes (listing).** Written through the value setter `0xC009BF64` at two sites that
  also write `0x95`, `0x97`, `0x98`, `0x99`: `0xC00CB0A0` (from a UI object's `+0xD0` / `+0xD4`)
  and `0xC00CC850` (from a record `{length, divider}`, length stored minus 1). Read inline, bypassing the getter,
  at `0xC00C45F8`, `0xC00C8D24`, `0xC00C926C`: `[[obj - 0x44]] + 0x1000 + 0x68`, a table with one
  `0x1C`-byte slot per id (`0x96 * 0x1C = 0x1068`; `0x95` at `0x104C` is read beside it). The
  routines around them carry the strings `"Arp/Gate Pattern"`, `"Copy to clipboard"`, `"Paste
  from clipboard"`, `"Pasted to %s %c"`: the divider travels with a copied or pasted pattern.

## Not done

- The inline search covers the form `add rX, rY, #0x1000` then `ldr [rX, #0x68]`; another
  addressing of the slot would not be found. The run is the check that covers the voice: same
  events at 0 and 8.
- The counts are per run, not per event time. A divider that moved notes in time without changing
  their number over 950 M instructions would not show; with the arp at its fastest clock and the
  rate control moving 25 of 120 note-ons, a step divider from 0 to 8 would.
- Ticket 69's `0x83` and `0x6C` were checked through the getter only; the inline table read found
  here is a second path, searched by ticket 71 (none).

## Plugin

Nothing to port: with the arpeggiator and its gate pattern running, the divider changes no arp
event; the firmware reads it only in the pattern copy and paste.
