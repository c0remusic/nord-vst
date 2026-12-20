"""Where does the ARM read each parameter, and does the reading code post a DSP message?

Wave 2 v1.24: the getter is `0xC008A874(glue, id)` (`mov r1, #id` then `bl`), the DSP message post
is `0xC0139DF8(dsp, msg_id, &value)` (`mov r1, #msg` then `bl`). Read in the listing of the synth
Glue dispatcher 0xC00B8298 (e.g. sample filter ids 0xC3/0xC4 -> message 0x51).

For every getter call with an immediate id, the tool prints the call site and the DSP message ids
posted within `--window` instructions after it (a heuristic: a post in the window is reported, its
data flow from the read value is NOT proven).

    uv run --no-project --python 3.13 --with capstone python -I tools/wave2/param_reads.py IMAGE \
        IDS_TXT [--getter 0xC008A874] [--post 0xC0139DF8] [--window 40] [--only NAME_SUBSTRING ...]
"""

from __future__ import annotations

import argparse
import sys
from pathlib import Path

import capstone
from capstone import arm as A

LOAD_BASE = 0xC0000000


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawTextHelpFormatter)
    ap.add_argument("image", type=Path)
    ap.add_argument("ids", type=Path, help="param_ids.py output of the schema to name ids with")
    ap.add_argument("--getter", type=lambda s: int(s, 0), default=0xC008A874)
    ap.add_argument("--post", type=lambda s: int(s, 0), default=0xC0139DF8)
    ap.add_argument("--window", type=int, default=40)
    ap.add_argument("--end", type=lambda s: int(s, 0), default=0xC0190000)
    ap.add_argument("--only", nargs="*", default=[])
    ns = ap.parse_args(argv)
    names = {}
    for line in ns.ids.read_text().splitlines():
        ident, name, *_ = line.split()
        if ident != "?":
            names[int(ident, 16)] = name.replace("Edt_Syn_k", "")
    data = ns.image.read_bytes()
    md = capstone.Cs(capstone.CS_ARCH_ARM, capstone.CS_MODE_ARM)
    md.detail = True
    insns = []
    for off in range(0, min(ns.end - LOAD_BASE, len(data)), 4):
        ins = next(md.disasm(data[off: off + 4], LOAD_BASE + off), None)
        insns.append(ins)

    def r1_imm(i: int) -> int | None:
        for k in range(i - 1, max(i - 6, -1), -1):
            ins = insns[k]
            if ins is None:
                continue
            ops = ins.operands
            if ins.id == A.ARM_INS_MOV and len(ops) == 2 and ops[0].reg == A.ARM_REG_R1 \
                    and ops[1].type == A.ARM_OP_IMM:
                return ops[1].imm
            if ins.id == A.ARM_INS_BL:
                return None
        return None

    def bl_target(ins) -> int | None:  # noqa: ANN001
        if ins is not None and ins.id == A.ARM_INS_BL and ins.operands[0].type == A.ARM_OP_IMM:
            return ins.operands[0].imm & 0xFFFFFFFF  # capstone gives the target as a signed int
        return None

    reads: dict[int, list[tuple[int, list[int]]]] = {}
    for i, ins in enumerate(insns):
        if bl_target(ins) != ns.getter:
            continue
        ident = r1_imm(i)
        if ident is None:
            continue
        posts = []
        for k in range(i + 1, min(i + ns.window, len(insns))):
            if bl_target(insns[k]) == ns.post:
                m = r1_imm(k)
                posts.append(m if m is not None else -1)
        reads.setdefault(ident, []).append((ins.address, posts))
    for ident in sorted(reads):
        name = names.get(ident, "?")
        if ns.only and not any(s in name for s in ns.only):
            continue
        sites = reads[ident]
        desc = "; ".join(f"{a:#010x}" + (f" -> msg {','.join(hex(p) for p in ps)}" if ps else "")
                         for a, ps in sites[:6])
        print(f"{ident:#06x} {name:28s} {len(sites):3d} reads: {desc}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
