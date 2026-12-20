"""Print words of a `w2_boot.py --snapshot` memory image.

    uv run --no-project --python 3.13 --with unicorn python -I tools/wave2/snap_peek.py SNAP_DIR \
        ADDR[:COUNT] [ADDR[:COUNT] ...]
"""

from __future__ import annotations

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))  # `-I` drops the script directory
from w2emu import Emu  # noqa: E402


def main(argv: list[str] | None = None) -> int:
    args = sys.argv[1:] if argv is None else argv
    emu = Emu.from_snapshot(Path(args[0]))
    for spec in args[1:]:
        addr, _, count = spec.partition(":")
        a, n = int(addr, 0), int(count or "4", 0)
        words = []
        for k in range(n):
            try:
                words.append(f"{emu.read32(a + 4 * k):08x}")
            except Exception:  # noqa: BLE001 - unmapped
                words.append("--------")
        print(f"{a:#010x}: " + " ".join(words))
    return 0


if __name__ == "__main__":
    sys.exit(main())
