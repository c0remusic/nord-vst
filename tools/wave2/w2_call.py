"""Call Wave 2 firmware routines on a booted memory snapshot and capture the DSP port writes.

Loads a `w2_boot.py --snapshot` directory, runs a script of calls, and logs every store into the
DSP host port registers (the words `[[0xC03B867C] + 0x40 + 4k]` point at, read from the
snapshot). A fault prints the last blocks and registers so the missing object can be named.

    uv run --no-project --python 3.13 --with unicorn python -I tools/wave2/w2_call.py SNAP_DIR \
        STEP [STEP ...] [--save OUT_DIR] [--max 50000000]

A STEP is `ADDR(arg,arg,...)`; an argument is a number, `$N` (the r0 result of step N, from 0),
or `new:SIZE` (an object from the firmware's own `operator new` 0xC016CD6C, zero-filled).
"""

from __future__ import annotations

import argparse
import collections
import re
import sys
from pathlib import Path

import unicorn

sys.path.insert(0, str(Path(__file__).resolve().parent))  # `-I` drops the script directory
from w2emu import STACK_TOP, Emu  # noqa: E402

PORT_HOLDER = 0xC03B867C
OPERATOR_NEW = 0xC016CD6C
SENTINEL = 0x70100000


def save(emu: Emu, out: Path) -> None:
    out.mkdir(parents=True, exist_ok=True)
    for old in out.glob("*.bin"):
        old.unlink()
    for begin, end, _p in emu.uc.mem_regions():
        (out / f"{begin:08x}-{end:08x}.bin").write_bytes(bytes(emu.uc.mem_read(begin, end - begin + 1)))


def call(emu: Emu, addr: int, args: list[int], limit: int, recent) -> tuple[int, str]:  # noqa: ANN001
    for i, a in enumerate(args[:4]):
        emu.set_reg(i, a)
    sp = STACK_TOP - 0x2000
    extra = args[4:]
    sp -= 4 * len(extra)
    for i, a in enumerate(extra):
        emu.write32(sp + 4 * i, a)
    emu.set_reg(13, sp)
    emu.set_reg(14, SENTINEL)
    try:
        emu.uc.emu_start(addr, SENTINEL, count=limit)
    except unicorn.UcError as exc:
        return emu.reg(0), f"fault at {emu.reg(15):#x}: {exc}"
    if emu.reg(15) != SENTINEL:
        return emu.reg(0), f"did not return in {limit} insns (pc {emu.reg(15):#x})"
    return emu.reg(0), "ok"


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawTextHelpFormatter)
    ap.add_argument("snapshot", type=Path)
    ap.add_argument("steps", nargs="+")
    ap.add_argument("--save", type=Path)
    ap.add_argument("--max", type=int, default=50_000_000)
    ns = ap.parse_args(argv)
    emu = Emu.from_snapshot(ns.snapshot)
    port_obj = emu.read32(PORT_HOLDER)
    ports = {emu.read32(port_obj + 0x40 + 4 * k): k for k in range(4)} if port_obj else {}
    print(f"port object {port_obj:#x}, port registers " + " ".join(f"{p:#x}" for p in ports))
    writes: list[tuple[int, int]] = []

    def on_write(_uc, _access, address, _size, value, _user) -> None:  # noqa: ANN001
        if address in ports:
            writes.append((ports[address], value & 0xFFFFFFFF))

    for p in ports:
        emu.uc.hook_add(unicorn.UC_HOOK_MEM_WRITE, on_write, begin=p, end=p + 3)
    recent: collections.deque[int] = collections.deque(maxlen=24)

    def on_block(uc, address, _size, _user) -> None:  # noqa: ANN001
        # Code lives in the image (0xC0..) and the SRAM code block (0x80..); a jump anywhere else
        # is a call through a pointer the snapshot does not hold: stop before sliding through zeros.
        if address < 0x80000000 and address != SENTINEL:
            print(f"  wild jump to {address:#x} from block {recent[-1] if recent else 0:#x}, "
                  f"lr={emu.reg(14):#x}")
            uc.emu_stop()
        recent.append(address)

    emu.uc.hook_add(unicorn.UC_HOOK_BLOCK, on_block)
    results: list[int] = []
    for n, step in enumerate(ns.steps):
        m = re.fullmatch(r"(0x[0-9a-fA-F]+)\((.*)\)", step)
        if not m:
            raise SystemExit(f"bad step {step!r}")
        args = []
        for tok in filter(None, (t.strip() for t in m.group(2).split(","))):
            if tok.startswith("$"):
                args.append(results[int(tok[1:])])
            elif tok.startswith("new:"):
                size = int(tok[4:], 0)
                obj, st = call(emu, OPERATOR_NEW, [size], 1_000_000, recent)
                emu.uc.mem_write(obj, bytes(size))
                args.append(obj)
            else:
                args.append(int(tok, 0))
        before = len(writes)
        r0, status = call(emu, int(m.group(1), 16), args, ns.max, recent)
        results.append(r0)
        print(f"step {n} {step} -> r0={r0:#x} {status}; {len(writes) - before} port writes")
        if status != "ok":
            print("  last blocks: " + " ".join(f"{b:#x}" for b in recent))
            print("  " + " ".join(f"r{i}={emu.reg(i):#x}" for i in range(15)))
            break
    for k, v in writes[:400]:
        print(f"  port{k} {v:#010x}")
    if ns.save:
        save(emu, ns.save)
    return 0


if __name__ == "__main__":
    sys.exit(main())
