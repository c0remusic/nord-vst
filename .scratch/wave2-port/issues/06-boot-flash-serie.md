# 06 Full boot, second pass: board serial link, blank CFI flash, null object

Type: task
Status: resolved
Blocked by: 04

## Question

Time-boxed to one session. Starting from the ticket 03 recipe (`docs/research/wave2-firmware.md`
2.2.2, "Sixth pass"), with `--ret 0xc015fa44=0` removed:

1. Model the board serial link that every sample flash access goes through (`0xC004BA60`: the
   ARM toggles GPIO output bit 7 at `0x01E26068` / `0x01E2606C`, and the board echoes on input
   bit 8 of `0x01E26070`; messages `0x0800_0000 | page`, then `0x0400_0000 | offset`). Decode
   how a read returns its data.
2. Behind it, a blank CFI NOR flash: reset `0xF0`, query `0x98` at `0x55`, "QRY" at `0x10..0x12`,
   then the geometry the init reads (`0x13`, `0x14`, `0x27`, `0x2C..0x30`). The init
   `0xC015FA44` must pass without "Sample Flash Error / Init fail".
3. Chase the null object at `0xC000C6E4` (`ldr r5, [fp]`, `fp = 0`) and whatever follows.

Done when the synth layer tables (`0xC03C3AEC`, `0xC03C3964`) and `[0xC03B9148]` are non-zero
(then ticket 05 replays the writes), or with a written assessment of what stops the boot and what
it would cost. Every scripted value is documented with what it unblocked; a value that changes the
detected board model is flagged (ticket 04). If this fails, the DSP-side functions wait on the map
(ticket 04).

## Answer

**Done: the synth tables are non-zero and the boot reaches its idle loop** (2026-12-04, run). The
detail and the recipe are in `docs/research/wave2-firmware.md`, section 2.2.2, "Seventh pass".

- The null object at `0xC000C6E4` was not a second blocker. `fp` is `[0xC03BEE20]`, which the
  flash init `0xC015FA44` stores before it does anything else. `--ret 0xc015fa44=0` skipped that
  store, so modelling the flash fixed both.
- The "board serial link" is a mailbox in another processor's memory. Writes go to EMIFA CS3
  (`0x6200_0008`, address then value) and reads go over SPI0. The handshakes sit at
  `0x93BDA..0x93BDD`, which is SHARC block 1 data memory, so the other side is most likely a DSP
  that owns the sample flash (inferred).
- `tools/wave2/w2_flash.py` (`w2_boot.py --sample-flash`) answers the mailbox with three
  scripted values, each documented with what it unblocked: the request is echoed as the grant,
  the other side's sequence count starts at 1 and follows the ARM's, and a blank Spansion
  S29GL01GP sits behind the window. It replaces the SPI read routine `0xC004BC10` and leaves the
  write routine running.
- Result at 400 M instructions: `0xC03C3964` and `0xC03C3AEC` hold 4 entries each, and
  `[0xC03B9148]` = `0xC14C9A20`. From ~300 M on, the ARM runs a steady loop that scans its queues
  (`0xC013C230`). `--snapshot` now also saves at the end of the run, which gives ticket 05 its
  starting memory. Known-bad control: without `--sample-flash`, the boot spins in the flash open.
- Flagged for ticket 04: no board id or keyboard variant was touched. The flash part sets the
  sample memory size the firmware believes (128 MB, one part), and the real part and part count
  are unknown. No program or erase command reached the flash.

For ticket 05: the voice set-up writes have not been counted yet. Check which host-port writes
(`0x2830xxxx`, `0x28B0xxxx`) the boot issues and whether more of them come only when a program is
loaded or a note is played.
