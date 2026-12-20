"""Disassemble an ARM (A32) range of an image linked at 0xC0000000, annotating literal loads.

    uv run --no-project --python 3.13 --with capstone python -I tools/wave2/arm_dis.py IMAGE START END

`ldr rX, [pc, #imm]` lines get `; =value` and, when the value points at a C string in the image,
the string.
"""

from __future__ import annotations

import argparse
import struct
import sys
from pathlib import Path

import capstone

LOAD_BASE = 0xC0000000


def cstring_at(data: bytes, addr: int) -> str | None:
    off = addr - LOAD_BASE
    if not 0 <= off < len(data):
        return None
    end = data.find(b"\0", off, off + 80)
    s = data[off:end] if end > off else b""
    if len(s) >= 3 and all(0x20 <= c < 0x7F for c in s):
        return s.decode()
    return None


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("image", type=Path)
    ap.add_argument("start", type=lambda s: int(s, 0))
    ap.add_argument("end", type=lambda s: int(s, 0))
    ns = ap.parse_args(argv)
    data = ns.image.read_bytes()
    md = capstone.Cs(capstone.CS_ARCH_ARM, capstone.CS_MODE_ARM)
    md.detail = False
    addr = ns.start
    while addr < ns.end:
        word = data[addr - LOAD_BASE : addr - LOAD_BASE + 4]
        ins = next(md.disasm(word, addr), None)
        if ins is None:
            (w,) = struct.unpack("<I", word)
            print(f"{addr:#010x}  {w:08x}  .word {w:#010x}")
        else:
            note = ""
            if ins.mnemonic.startswith("ldr") and "[pc, #" in ins.op_str and ins.op_str.endswith("]"):
                imm = int(ins.op_str.split("#")[1].rstrip("]"), 0)
                tgt = addr + 8 + imm
                (val,) = struct.unpack_from("<I", data, tgt - LOAD_BASE)
                s = cstring_at(data, val)
                note = f"  ; ={val:#010x}" + (f' "{s}"' if s else "")
            print(f"{addr:#010x}  {struct.unpack('<I', word)[0]:08x}  {ins.mnemonic} {ins.op_str}{note}")
        addr += 4
    return 0


if __name__ == "__main__":
    sys.exit(main())
