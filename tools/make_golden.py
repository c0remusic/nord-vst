"""Emit the golden-file reference the C++ decoder must reproduce.

The Python decoder in `nsmp_decode.py` is the specification: it is verified
three independent ways against two factory files and has since been run over the
whole 235-file corpus. Porting it to C++ is only safe if the port is held to
exactly what it produces, so this writes one line per stroke recording
everything a decode determines — including a checksum over the decoded samples,
which is what catches a predictor or bit-reader that is subtly wrong rather than
obviously broken.

Output is a plain TSV so a diff is readable when it fails.

Usage:
    python make_golden.py <sample-dir> <out.tsv>
"""

import glob
import os
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).parent))
from nsmp_decode import (  # noqa: E402
    audio_start_seed,
    decode_stream,
    find_audio_start,
    parse_cbin,
    read_regions,
    u16be,
    u24be,
    walk_sections,
    word_to_sample,
)

FNV_OFFSET = 0xCBF29CE484222325
FNV_PRIME = 0x100000001B3
MASK64 = (1 << 64) - 1

COLUMNS = [
    "file", "stroke", "root", "channels", "rate", "samples",
    "min", "max", "checksum", "loop_start", "loop_end", "one_shot",
]


def checksum(chans):
    """FNV-1a over every decoded sample, channel-interleaved.

    A hash rather than a spot check: a predictor that drifts only after a few
    thousand samples still passes "compare the first hundred", and that is
    exactly the bug a port is likely to introduce.
    """
    h = FNV_OFFSET
    n = min(len(c) for c in chans)
    for i in range(n):
        for c in chans:
            v = c[i] & 0xFFFFFFFF
            for shift in (0, 8, 16, 24):
                h = ((h ^ ((v >> shift) & 0xFF)) * FNV_PRIME) & MASK64
    return h


def stroke_rows(path):
    data = Path(path).read_bytes()
    tag, version, body = parse_cbin(data)
    legacy = version < 300
    codec4 = version >= 400
    base = 0x6C if not legacy else 0x60
    name = os.path.basename(path)

    strokes = [s for s in walk_sections(data, body, len(data), legacy)
               if s[0] == "stk"]
    for index, (_, _, off, size) in enumerate(strokes):
        pay = data[off: off + size]
        n_ch = pay[0x08] or 1
        root = pay[0x05]
        peak = u24be(pay, 0x0D)
        rate = u16be(pay, 0x06) or 35002

        regions = read_regions(pay)
        seed = audio_start_seed(size, regions) if regions else None
        start = find_audio_start(pay, n_ch, codec4, peak, base, seed=seed)
        if start is None and seed is not None:
            start = find_audio_start(pay, n_ch, codec4, peak, base)
        if start is None:
            continue

        marks = {}
        chans, _ = decode_stream(pay[start:], n_ch, codec4, marks=marks)
        if not chans or not chans[0]:
            continue

        loop_start = loop_end = -1
        one_shot = 0
        if regions:
            one_shot = 1 if regions["one_shot"] else 0
            if not regions["one_shot"]:
                at = word_to_sample(marks, regions["loop_start"] - regions["start"])
                if at is not None and at < len(chans[0]):
                    loop_start, loop_end = at, len(chans[0])

        yield [
            name, index, root, n_ch, rate,
            min(len(c) for c in chans),
            min(min(c) for c in chans if c),
            max(max(c) for c in chans if c),
            f"{checksum(chans):016x}",
            loop_start, loop_end, one_shot,
        ]


if __name__ == "__main__":
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    src, out = sys.argv[1], sys.argv[2]
    files = sorted(glob.glob(os.path.join(src, "*.nsmp*")))
    total = 0
    with open(out, "w", encoding="utf-8", newline="\n") as fh:
        fh.write("\t".join(COLUMNS) + "\n")
        for i, f in enumerate(files, 1):
            for row in stroke_rows(f):
                fh.write("\t".join(str(x) for x in row) + "\n")
                total += 1
            if i % 25 == 0:
                print(f"  {i}/{len(files)} fichiers, {total} strokes", flush=True)
    print(f"\n{total} strokes sur {len(files)} fichiers -> {out}")
