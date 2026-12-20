"""Map every Wave 2 ARM-to-DSP message id to the DSP words it writes.

The ARM posts a synth message with `0xC0139DF8(glue_dsp, msg, &value)`, which tail-calls the
89-case switch `0xC0009FD0(obj, msg, &value)`. The cases write (DSP address, value) word pairs to
the DSP host port: the port register is `[[0xC03B867C] + 0x40]` (listing of `0xC0139E74..0xC0139E9C`,
where a zero word is written between the two when byte `+0x90` of that object is set).

This tool runs the switch in unicorn for each message id with a test value, with a fake port
object whose `+0x40` / `+0x44` / ... words point into a logged device page, and prints the words
each case writes there, grouped as (address, value) pairs when they look like DSP addresses
(top byte 0x28 / 0x20 / 0x00 0x0C..0x0E).

    uv run --no-project --python 3.13 --with unicorn python -I tools/wave2/w2_msgs.py W2_CODE \
        [--value 0x10000] [--msgs 0x0 0x58] [--json OUT]
"""

from __future__ import annotations

import argparse
import json
import sys
from pathlib import Path

import unicorn

sys.path.insert(0, str(Path(__file__).resolve().parent))  # `-I` drops the script directory
from w2emu import SCRATCH, Emu  # noqa: E402

POST = 0xC0009FD0
PORT_HOLDER = 0xC03B867C
DEV = SCRATCH + 0x20000      # fake port object
PORTS = SCRATCH + 0x30000    # page of port registers: DEV + 0x40 + 4k -> PORTS + 0x10 k
OBJ = SCRATCH + 0x40000
VALUE = SCRATCH + 0x41000


def run_msg(emu: Emu, msg: int, value: int) -> tuple[list[tuple[int, int]], str]:
    writes: list[tuple[int, int]] = []

    def on_write(_uc, _access, address, _size, val, _user) -> None:  # noqa: ANN001
        writes.append((address - PORTS, val & 0xFFFFFFFF))

    h = emu.uc.hook_add(unicorn.UC_HOOK_MEM_WRITE, on_write, begin=PORTS, end=PORTS + 0xFFF)
    emu.write32(VALUE, value)
    status = "ok"
    try:
        emu.call(POST, OBJ, msg, VALUE, max_insns=200_000)
    except Exception as exc:  # noqa: BLE001 - report the case and go on
        status = f"stopped: {exc}"
    finally:
        emu.uc.hook_del(h)
    return writes, status


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawTextHelpFormatter)
    ap.add_argument("code", type=Path)
    ap.add_argument("--value", type=lambda s: int(s, 0), default=0x10000)
    ap.add_argument("--msgs", nargs=2, type=lambda s: int(s, 0), default=[0, 0x58])
    ap.add_argument("--json", type=Path)
    ns = ap.parse_args(argv)
    rows = []
    for msg in range(ns.msgs[0], ns.msgs[1] + 1):
        emu = Emu.load(ns.code)  # fresh state per message: no case sees another's writes
        emu.write32(PORT_HOLDER, DEV)
        for k in range(16):
            emu.write32(DEV + 0x40 + 4 * k, PORTS + 0x10 * k)
        writes, status = run_msg(emu, msg, ns.value)
        text = " ".join(f"p{off // 0x10}:{v:08x}" for off, v in writes)
        print(f"msg {msg:#04x} {status:8s} {len(writes):3d} writes  {text[:200]}")
        rows.append({"msg": msg, "status": status, "writes": writes})
    if ns.json:
        ns.json.write_text(json.dumps(rows, indent=0))
    return 0


if __name__ == "__main__":
    sys.exit(main())
