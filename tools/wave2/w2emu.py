"""Minimal unicorn harness to call single ARM routines of a Nord firmware image in isolation.

The code image is mapped at 0xC0000000 (16 MB, the rest zero: data and BSS), RAM at 0x80000000
(1 MB, zero unless an SRAM init block is given), a stack below 0x70100000, and every other access
auto-maps a zero page (logged). Functions are called with the AAPCS and return to a sentinel.

Read-only analysis helper for docs/research/wave2-firmware.md; needs `unicorn`:
    uv run --no-project --python 3.13 --with unicorn python -I tools/wave2/<tool>.py ...
"""

from __future__ import annotations

import struct
from collections.abc import Callable
from pathlib import Path

import unicorn
from unicorn import arm_const as R

LOAD_BASE = 0xC0000000
CODE_SIZE = 0x01000000
SRAM_BASE = 0x80000000
STACK_TOP = 0x700F0000
SENTINEL = 0x70100000
SCRATCH = 0x90000000  # harness objects (fake pattern objects, records, listeners)

_REGS = [getattr(R, f"UC_ARM_REG_R{i}") for i in range(13)] + [R.UC_ARM_REG_SP, R.UC_ARM_REG_LR, R.UC_ARM_REG_PC]


class Emu:
    def __init__(self, code: bytes, sram: bytes | None = None) -> None:
        self.uc = unicorn.Uc(unicorn.UC_ARCH_ARM, unicorn.UC_MODE_ARM)
        self.uc.ctl_set_cpu_model(R.UC_CPU_ARM_926)
        self.uc.mem_map(LOAD_BASE, CODE_SIZE)
        self.uc.mem_write(LOAD_BASE, code)
        self.uc.mem_map(SRAM_BASE, 0x100000)
        if sram:
            self.uc.mem_write(SRAM_BASE, sram)
        self.uc.mem_map(STACK_TOP - 0x100000, 0x200000)
        self.uc.mem_map(SCRATCH, 0x100000)
        self.auto_mapped: list[int] = []
        self.stubs: dict[int, Callable[[Emu], int | None]] = {}
        self.uc.hook_add(
            unicorn.UC_HOOK_MEM_READ_UNMAPPED | unicorn.UC_HOOK_MEM_WRITE_UNMAPPED
            | unicorn.UC_HOOK_MEM_FETCH_UNMAPPED,
            self._unmapped,
        )

    @classmethod
    def load(cls, code: Path, sram: Path | None = None) -> Emu:
        return cls(code.read_bytes(), sram.read_bytes() if sram else None)

    @classmethod
    def from_snapshot(cls, directory: Path) -> Emu:
        """The memory a `w2_boot.py --snapshot` run saved (code, data, heap, stacks, pages)."""
        emu = cls(b"")
        for f in sorted(directory.glob("*.bin")):
            begin, end = (int(x, 16) for x in f.stem.split("-"))
            size = end - begin + 1
            try:
                emu.uc.mem_map(begin, size)
            except unicorn.UcError:
                pass  # already mapped by the constructor (code, SRAM, stack, scratch)
            emu.uc.mem_write(begin, f.read_bytes())
        return emu

    def _unmapped(self, uc, _access, address, _size, _value, _user) -> bool:  # noqa: ANN001
        page = address & ~0xFFF
        uc.mem_map(page, 0x1000)
        self.auto_mapped.append(page)
        return True

    # registers and memory
    def reg(self, n: int) -> int:
        return self.uc.reg_read(_REGS[n])

    def set_reg(self, n: int, v: int) -> None:
        self.uc.reg_write(_REGS[n], v & 0xFFFFFFFF)

    def read32(self, a: int) -> int:
        return struct.unpack("<I", self.uc.mem_read(a, 4))[0]

    def write32(self, a: int, v: int) -> None:
        self.uc.mem_write(a, struct.pack("<I", v & 0xFFFFFFFF))

    def read8(self, a: int) -> int:
        return self.uc.mem_read(a, 1)[0]

    def write8(self, a: int, v: int) -> None:
        self.uc.mem_write(a, bytes([v & 0xFF]))

    def read_double(self, a: int) -> float:
        return struct.unpack("<d", self.uc.mem_read(a, 8))[0]

    def add_stub(self, address: int, fn: Callable[[Emu], int | None]) -> None:
        """Replace the code at `address`: `fn(emu)` runs, its result goes to r0, then `bx lr`."""
        self.stubs[address] = fn
        self.uc.hook_add(unicorn.UC_HOOK_CODE, self._stub, begin=address, end=address)

    def _stub(self, _uc, address, _size, _user) -> None:  # noqa: ANN001
        ret = self.stubs[address](self)
        if ret is not None:
            self.set_reg(0, ret)
        self.set_reg(15, self.reg(14) & ~1)

    def call(self, address: int, *args: int, max_insns: int = 2_000_000) -> int:
        """Call `address(*args)` (at most four register arguments); returns r0."""
        for i, a in enumerate(args):
            self.set_reg(i, a)
        self.set_reg(13, STACK_TOP - 0x1000)
        self.set_reg(14, SENTINEL)
        self.uc.emu_start(address, SENTINEL, count=max_insns)
        if self.reg(15) != SENTINEL:
            raise RuntimeError(f"call {address:#x} did not return (pc {self.reg(15):#x})")
        return self.reg(0)
