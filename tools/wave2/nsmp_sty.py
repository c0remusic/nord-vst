"""Survey the `sty` section of every .nsmp file under a folder (wave2-port ticket 76).

For each codec, prints the section's version and sizes, the number of distinct contents, and per
byte offset the number of distinct values and the most common ones. The section is read as
`tools/nsmp_decode.py` frames it; nothing in it is interpreted.

    py -3.13 -I tools/wave2/nsmp_sty.py content/samples
"""

from __future__ import annotations

import argparse
import sys
from collections import Counter, defaultdict
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))
from nsmp_decode import walk_sections  # noqa: E402
from nsmp_to_sfz import parse_cbin  # noqa: E402


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawTextHelpFormatter)
    ap.add_argument("folder", type=Path)
    ns = ap.parse_args(argv)
    cols: dict[int, dict[int, Counter]] = defaultdict(lambda: defaultdict(Counter))
    seen: dict[int, list[bytes]] = defaultdict(list)
    meta: dict[int, Counter] = defaultdict(Counter)
    for path in sorted(ns.folder.rglob("*.nsmp*")):
        data = path.read_bytes()
        _, version, body = parse_cbin(data)
        codec = version // 100
        for tag, ver, off, size in walk_sections(data, body, len(data), version < 300):
            if tag == "sty":
                b = data[off:off + size]
                seen[codec].append(b)
                meta[codec][f"version {ver}, {size} bytes"] += 1
                for i, x in enumerate(b):
                    cols[codec][i][x] += 1
    for codec in sorted(seen):
        print(f"codec {codec}: {len(seen[codec])} files, {len(set(seen[codec]))} distinct; "
              + "; ".join(f"{k} x{n}" for k, n in sorted(meta[codec].items())))
        for i in sorted(cols[codec]):
            c = cols[codec][i]
            print(f"  [{i:3d}] {sum(c.values()):3d} files, {len(c):3d} values: "
                  + " ".join(f"{k:02x}x{n}" for k, n in c.most_common(8)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
