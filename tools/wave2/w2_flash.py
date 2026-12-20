"""The Wave 2 sample flash as the ARM sees it: a mailbox in another processor's memory, and a
blank CFI NOR flash behind it. Installed into a `w2_boot.py` run by `--sample-flash`.

The ARM reaches the sample flash through two driver routines (run + listing, ticket 06 of
`.scratch/wave2-port/`):

- `0xC004BA60(chan, address, value)` writes one word: after a GPIO credit handshake (output bit 7
  of `0x01E26068` / `0x01E2606C`, input bit 8 of `0x01E26070`) it stores `address`, then `value`,
  to `0x6200_0008` (EMIFA CS3).
- `0xC004BC10(obj, address, count, out)` reads `count` words into `out` (one 32-bit slot each)
  through SPI0 (`0x01C41000`, `SPIDAT1` / `SPIBUF`), via `0xC004832C`.

The addresses are those of a memory map in which `0x93BDA..0x93BDD` are two handshakes and
`0x0800_0000 | x` / `0x0400_0000 | x` a flash window (page, then data). `0x93BDx` falls in a
SHARC's block 1 data memory, so the other side is most likely a DSP that owns the flash
(inferred, not checked against any DSP image).

What this model answers, each a guess documented in `docs/research/wave2-firmware.md` 2.2.2:

- `0x93BDC` (request) is echoed into `0x93BDD` (grant): the flash open in `0xC002F448` polls the
  grant up to `0x2711` times, then flags the flash object in error.
- `0x93BDB` (the other side's sequence count) starts at 1 and follows `0x93BDA` (the ARM's): the
  wait at `0xC01278D4` needs the count at least at the ARM's.
- Flash data: word `x` of the window is flash address `(x & 0xF) | ((x >> 2) & ~0xF)` (read off
  the CFI query: `0x55` is sent as `0x145`, `0x10` read as `0x40`). Each read word carries the
  same byte on both lanes; the driver checks that (`0xC002F404`, error 7 otherwise).
- The chip: one Spansion S29GL01GP (1 Gbit, 1024 sectors of 128 KB), one of the eight AMD-type
  parts in the driver's table at `0xC03AB73C`. Blank: the array reads `0xFF`.

The model replaces the SPI read routine `0xC004BC10` (driver code, no voice state); the write
routine runs as it is and the model only observes its arguments.
"""

from __future__ import annotations

import unicorn

WRITE_WORD = 0xC004BA60
READ_WORDS = 0xC004BC10

SEQ_ARM, SEQ_DSP, REQUEST, GRANT = 0x93BDA, 0x93BDB, 0x93BDC, 0x93BDD
FLASH_PAGE, FLASH_DATA = 0x08000000, 0x04000000

CFI = {0x10: 0x51, 0x11: 0x52, 0x12: 0x59, 0x13: 0x02, 0x14: 0x00, 0x15: 0x40, 0x16: 0x00,
       0x1B: 0x27, 0x1C: 0x36, 0x1F: 0x06, 0x20: 0x06, 0x21: 0x09, 0x22: 0x13, 0x23: 0x03,
       0x24: 0x05, 0x25: 0x03, 0x26: 0x02, 0x27: 0x1B, 0x28: 0x02, 0x29: 0x00, 0x2A: 0x06,
       0x2B: 0x00, 0x2C: 0x01, 0x2D: 0xFF, 0x2E: 0x03, 0x2F: 0x00, 0x30: 0x02}
AUTOSELECT = {0x00: 0x01, 0x01: 0x7E, 0x0E: 0x28, 0x0F: 0x01}  # Spansion, S29GL01GP


class SampleFlash:
    def __init__(self, log: bool = False) -> None:
        self.mem: dict[int, int] = {SEQ_DSP: 1}
        self.mode = "array"
        self.unlock = 0
        self.log = log

    def write(self, address: int, value: int) -> None:
        self.mem[address] = value
        if address == SEQ_ARM:
            self.mem[SEQ_DSP] = value
        elif address == REQUEST:
            self.mem[GRANT] = value
        elif address & 0xFF000000 == FLASH_DATA:
            self.command(address & 0xFFFFFF, value & 0xFF)

    def command(self, x: int, byte: int) -> None:
        if byte in (0xF0, 0xFF):
            self.mode, self.unlock = "array", 0
        elif byte == 0x98:
            self.mode, self.unlock = "cfi", 0
        elif byte == 0xAA:
            self.unlock = 1
        elif byte == 0x55 and self.unlock == 1:
            self.unlock = 2
        elif self.unlock == 2 and byte == 0x90:
            self.mode, self.unlock = "autoselect", 0
        else:
            # program, erase and the rest: never issued by the boot so far
            print(f"  sample flash: command {byte:#x} at word {x:#x} not modelled")
            self.unlock = 0

    def read(self, address: int) -> int:
        if address & 0xFF000000 != FLASH_DATA:
            return self.mem.get(address, 0)
        a = flash_address(address & 0xFFFFFF) & 0xFF
        table = {"cfi": CFI, "autoselect": AUTOSELECT}.get(self.mode)
        byte = table.get(a, 0) if table is not None else 0xFF
        return byte | byte << 8

    def install(self, emu) -> None:  # noqa: ANN001 (w2emu.Emu)
        def on_write(_uc, _address, _size, _user) -> None:  # noqa: ANN001
            a, v = emu.reg(1), emu.reg(2)
            if self.log:
                print(f"  sample flash: write {a:#x} <- {v:#x}")
            self.write(a, v)

        def on_read(_uc, _address, _size, _user) -> None:  # noqa: ANN001
            a, n, out = emu.reg(1), emu.reg(2), emu.reg(3)
            for i in range(n):
                emu.write32(out + 4 * i, self.read(a + i))
            emu.set_reg(15, emu.reg(14))

        emu.uc.hook_add(unicorn.UC_HOOK_CODE, on_write, begin=WRITE_WORD, end=WRITE_WORD)
        emu.uc.hook_add(unicorn.UC_HOOK_CODE, on_read, begin=READ_WORDS, end=READ_WORDS)


def flash_address(x: int) -> int:
    return (x & 0xF) | ((x >> 2) & ~0xF)
