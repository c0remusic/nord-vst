"""List the editor parameter ids of an image: `Edt_*` name -> id, read from the registration code.

The registration routines load the name into r2 (`ldr r2, =name`) and the id into r1
(`mov r1, #id`) before a `bl` to the register function. For each `bl`, the last literal string
loaded into r2 and the last immediate moved into r1 since the previous `bl` are paired.
Only `mov r1, #imm` ids are seen (ids built otherwise are reported as `?`).

    uv run --no-project --python 3.13 --with capstone python -I tools/wave2/param_ids.py IMAGE \
        [--prefix Edt_Syn_k] [--end 0xC0300000]
"""

from __future__ import annotations

import argparse
import struct
import sys
from pathlib import Path

import capstone
from capstone import arm as A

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


def scan(data: bytes, end: int, prefix: str):
    md = capstone.Cs(capstone.CS_ARCH_ARM, capstone.CS_MODE_ARM)
    md.detail = True
    name = ident = None
    out = []
    size = min(end - LOAD_BASE, len(data))
    for off in range(0, size, 4):
        ins = next(md.disasm(data[off : off + 4], LOAD_BASE + off), None)
        if ins is None:
            continue
        ops = ins.operands
        if ins.id == A.ARM_INS_LDR and len(ops) == 2 and ops[0].reg == A.ARM_REG_R2 \
                and ops[1].type == A.ARM_OP_MEM and ops[1].mem.base == A.ARM_REG_PC:
            lit = ins.address + 8 + ops[1].mem.disp
            if LOAD_BASE <= lit < LOAD_BASE + len(data) - 4:
                (val,) = struct.unpack_from("<I", data, lit - LOAD_BASE)
                s = cstring_at(data, val)
                if s and s.startswith(prefix):
                    name = (s, ins.address)
        elif ins.id == A.ARM_INS_MOV and len(ops) == 2 and ops[0].reg == A.ARM_REG_R1 \
                and ops[1].type == A.ARM_OP_IMM and ins.cc == A.ARM_CC_AL:
            ident = ops[1].imm
        elif ins.id == A.ARM_INS_BL:
            if name is not None:
                out.append((name[0], ident, name[1]))
            name = ident = None
    return out


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawTextHelpFormatter)
    ap.add_argument("image", type=Path)
    ap.add_argument("--prefix", default="Edt_Syn_k")
    ap.add_argument("--end", type=lambda s: int(s, 0), default=0xC0300000)
    ns = ap.parse_args(argv)
    data = ns.image.read_bytes()
    for name, ident, at in scan(data, ns.end, ns.prefix):
        print(f"{'?' if ident is None else hex(ident):>6}  {name:40s} ldr@{at:#010x}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
