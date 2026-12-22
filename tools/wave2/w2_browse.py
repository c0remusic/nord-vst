"""List the Wave 2's own sound list: which waves its panel offers, in which group, under which name.

The ARM builds the list at boot, 2600 records of 5 words at 0xC03D0964: {category, flat id, group,
name, icon}. Category 0 is Analog, 1 Wave Tables, 2 FM, 4 Samples; the flat id is the wave, plus 0x3D
in bank 1 (FM) and 0x2BD in bank 2 (wave tables); the group indexes the names at 0xC0418734, 25 bytes
each (wave2-firmware.md 2.2.85). Reads a snapshot taken after the boot:

    uv run --no-project --python 3.13 --with unicorn --with capstone python -I tools/wave2/w2_boot.py \\
        W2_CODE --sram W2_SRAM <w2_routine.RECIPE> --insns 330000000 --snapshot DIR
    py -3.13 -I tools/wave2/w2_browse.py DIR
"""

from __future__ import annotations

import struct
import sys
from pathlib import Path

RECORDS, COUNT, GROUPS = 0xC03D0964, 2600, 0xC0418734
CATEGORIES = {0: "Analog", 1: "Wave Tables", 2: "FM"}   # samples are left out
FIRST_ID = {0: 0, 1: 0x2BD, 2: 0x3D}


def main() -> int:
    if len(sys.argv) != 2:
        print(__doc__)
        return 2
    regions = [(int(f.stem.split("-")[0], 16), f.read_bytes()) for f in Path(sys.argv[1]).glob("*.bin")]

    def read(addr: int, n: int) -> bytes:
        for start, data in regions:
            if start <= addr and addr + n <= start + len(data):
                return data[addr - start:addr - start + n]
        raise SystemExit(f"{addr:#x} is not in the snapshot")

    def text(addr: int) -> str:
        return read(addr, 25).split(b"\0")[0].decode("latin1")

    for i in range(COUNT):
        category, flat, group, name, _icon = struct.unpack("<5I", read(RECORDS + 20 * i, 20))
        if category in FIRST_ID:
            wave = flat - FIRST_ID[category]
            print(f"{CATEGORIES[category]:12s} wave {wave:3d}  {text(GROUPS + 25 * group):12s} {text(name)}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
