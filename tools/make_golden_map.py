"""Emit the golden reference for the `map` section — the keyboard layout.

Separate from `make_golden.py` because it needs no audio decode and therefore
runs in seconds rather than minutes: the layout is read straight out of the
section. Covers the part a wrong layout would corrupt silently — which layout
was chosen, and every zone's root, key span and velocity window.

Usage:
    python make_golden_map.py <sample-dir> <out.tsv>
"""

import glob
import os
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).parent))
from nsmp_decode import parse_cbin, walk_sections  # noqa: E402
from nsmp_to_sfz import parse_map  # noqa: E402

COLUMNS = ["file", "layout", "zone", "root", "key_low", "key_high",
           "global_id", "vel_low", "vel_high"]


def rows(path):
    data = Path(path).read_bytes()
    tag, version, body = parse_cbin(data)
    legacy = version < 300
    codec4 = version >= 400
    sections = list(walk_sections(data, body, len(data), legacy))
    strokes = [s for s in sections if s[0] == "stk"]
    maps = [s for s in sections if s[0] == "map"]
    if not strokes or not maps:
        return
    roots = [data[o + 0x05] for _, _, o, _ in strokes]
    _, _, moff, msize = maps[0]
    layout, zones = parse_map(data[moff:moff + msize], len(strokes), codec4, roots)
    if layout is None:
        return
    name = os.path.basename(path)
    for z in zones:
        yield [name, layout.name, z["index"], z["root"], z["key_low"],
               z["key_high"], z["global_id"], z["vel_min"], z["vel_max"]]


if __name__ == "__main__":
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    src, out = sys.argv[1], sys.argv[2]
    files = sorted(glob.glob(os.path.join(src, "*.nsmp*")))
    total = 0
    with open(out, "w", encoding="utf-8", newline="\n") as fh:
        fh.write("\t".join(COLUMNS) + "\n")
        for f in files:
            for row in rows(f):
                fh.write("\t".join(str(x) for x in row) + "\n")
                total += 1
    print(f"{total} zones sur {len(files)} fichiers -> {out}")
