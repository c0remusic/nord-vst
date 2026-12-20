# 03 Full boot: interrupt pump and SPI flash, time-boxed

Type: task
Status: resolved
Blocked by: 02

## Question

Time-boxed to one session, and only if ticket 02 did not produce a capture. Extend
`tools/wave2/w2_boot.py` with an interrupt pump (the AINTC at `0xFFFEE000`; the Stage 4 method is
nd-matrix-1's `arm_steady.py`: IRQ table, 24 kHz timer, nesting level register) and SPI flash
answers, so the system init `0xC014CCF0` runs past its SPI read and stores `[0xC03FF718]`, and
`main` takes its application branch (`0xC01620F4`, "OS v%u.%02u") without a forced flag. Done when
the synth layer tables (`0xC03C3AEC`, `0xC03C3964`) are non-zero, or the blocker that stops it is
named with its address.

## Answer

**The synth tables are still zero. The blocker is the sample flash behind the board serial link
(`0xC015FA44`); once that is skipped, a null object at `0xC000C6E4`** (2026-12-03, run). The
detail and the full recipe are in `docs/research/wave2-firmware.md`, section 2.2.2, "Sixth pass".

- Interrupt pump built: `w2_boot.py --tick N` calls the 24 kHz timer ISR (system interrupt 22,
  `0x800007DC`, found through the AINTC VBR `0xC03BEB74`) whenever the firmware has it enabled.
  The vectors live in `bank0_ARM0.bin` at `0xFFFF0020`. Seen failing without it (stall at
  `0xC004A21C`).
- The premise was wrong: no SPI flash read sets the `b .` flag. The flag is bit 7 of two
  board-logic bytes on EMIFA CS2 (`[0x60000010]`, `[0x60000020]`, read at `0xC014CD38`). With
  both set, the system init stores `[0xC03FF718]` (`0xC044B0E8`), and `main` takes the
  application branch without a forced flag, as the ticket asked.
- Three more scripted values get the application start running: a McASP1 edge, a PRU1 data RAM
  byte (a guess), and a GPIO handshake echo.
- Then the sample flash init fails. Its CFI query goes over a bit-banged serial link to the board
  logic (`0xC004BA60`). Reads need that link's protocol and a CFI NOR model. Skipping the init
  (`--ret 0xc015fa44=0`; `main` ignores its result) leads to `ldr r5, [fp]` with `fp = 0` at
  `0xC000C6E4`. The synth tables `0xC03C3AEC` / `0xC03C3964` and `[0xC03B9148]` stay zero.

Left for the route choice (ticket 04), two options:
- model the serial link and a blank CFI flash that answers "QRY", then chase `0xC000C6E4`;
- find what `fp` should point at and build only that.

Each step so far took about one scripted value, but every value is a guess about the board, and
none of them has yet brought a note closer than "the application start runs".
