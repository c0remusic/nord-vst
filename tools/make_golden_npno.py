"""Emit the golden-file reference the C++ .npno reader must reproduce.

`npno_decode.py` is the specification. One line per stroke records what a
decode determines, with a CRC-32 over the decoded samples: channel-interleaved,
each sample as a little-endian int32, and the layer bound in MIDI velocity, so
the C++ mapping is held to the Python one. CRC rather than the FNV walk of
`make_golden.py` because the piano corpus is ~25 times larger and zlib's CRC
runs in C, where a byte loop in Python would take hours.

Usage:
    python make_golden_npno.py <piano-dir> <out.tsv>
"""

import array
import sys
import zlib
from pathlib import Path

sys.path.insert(0, str(Path(__file__).parent))
from npno_decode import decode_stroke, midi_velocity, parse_npno  # noqa: E402

COLUMNS = ["file", "stroke", "root", "kind", "vel_low", "channels", "frames",
           "loop_start", "loop_len", "crc32", "midi_vel"]


def crc(chans):
    inter = array.array("i", [0]) * (len(chans[0]) * len(chans))
    for c, data in enumerate(chans):
        inter[c :: len(chans)] = array.array("i", data)
    if sys.byteorder != "little":
        inter.byteswap()
    return zlib.crc32(inter.tobytes())


def main(src, out):
    rows = ["\t".join(COLUMNS)]
    for f in sorted(Path(src).glob("*.npno")):
        data = f.read_bytes()
        inst = parse_npno(data)
        for s in inst["strokes"]:
            x = decode_stroke(data, inst["channels"], s)
            rows.append("\t".join(str(v) for v in (
                f.name, s["index"], s["root"], s["kind"], s["vel_low"],
                inst["channels"], len(x[0]), s["loop_start"], s["loop_len"],
                f"{crc(x):08x}", midi_velocity(s["vel_low"], inst["vel_scale"]))))
        print(f"{f.name}: {len(inst['strokes'])} strokes", flush=True)
    Path(out).write_text("\n".join(rows) + "\n", encoding="utf-8")
    print(f"wrote {len(rows) - 1} rows to {out}")


if __name__ == "__main__":
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    main(sys.argv[1], sys.argv[2])