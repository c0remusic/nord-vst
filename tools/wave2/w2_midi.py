"""MIDI input for a `w2_boot.py` run: bytes received on UART2, taken through its RX interrupt.

The Wave 2 host reads MIDI on UART2 (`0x01D0D000`, AM1x system interrupt 61): the boot programs it
8N1 with divisor `0x1C8` (DLL `0xC8`, DLH 1), 31250 baud from a 228 MHz UART clock, and enables only
the RX interrupt (IER 1). The ISR (`0x800004D4`, in SRAM) loops while LSR bit 0 is set, reads RBR
and pushes each byte into a ring that the application drains (listing).

`--midi AT:BYTES` queues hex BYTES (e.g. `90 3c 64`) to arrive once the run has executed AT
instructions; `w2_boot.py` then calls the ISR between two timer slices when interrupt 61 is
enabled. The model answers RBR (+0x00), IIR (+0x08) and LSR (+0x14) and nothing else.
"""

from __future__ import annotations

import collections

import unicorn

UART2 = 0x01D0D000
UART2_IRQ = 61


class MidiIn:
    def __init__(self, events: list[tuple[int, bytes]]) -> None:
        self.events = sorted(events)
        self.fifo: collections.deque[int] = collections.deque()

    def due(self, insns: int) -> bool:
        """Move the bytes due by `insns` into the receive FIFO; True when any wait there."""
        while self.events and self.events[0][0] <= insns:
            self.fifo.extend(self.events.pop(0)[1])
        return bool(self.fifo)

    def install(self, emu) -> None:  # noqa: ANN001 - w2emu.Emu
        def on_read(uc, _access, address, _size, _value, _user) -> None:  # noqa: ANN001
            off = address - UART2
            if off == 0x00:
                value = self.fifo.popleft() if self.fifo else 0
            elif off == 0x08:
                value = 0xC4 if self.fifo else 0xC1  # RX data available / none pending
            elif off == 0x14:
                value = 0x61 if self.fifo else 0x60  # DR | THRE | TEMT
            else:
                return
            uc.mem_write(address, value.to_bytes(4, "little"))

        emu.uc.hook_add(unicorn.UC_HOOK_MEM_READ, on_read, begin=UART2, end=UART2 + 0x17)


def event(text: str) -> tuple[int, bytes]:
    at, _, data = text.partition(":")
    return int(at, 0), bytes.fromhex(data)
