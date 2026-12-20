"""Decode a Nord Piano Library file (.npno) to WAV + SFZ.

Standard library only. The audio codec and the stroke table were first published
by nd-matrix-1 (https://github.com/ymatrix1/nd-matrix-1,
crates/nord-core/src/cbin/piano_sample.rs). This port re-derives and checks it
against real files, and adds two things that project does not have:

- **Loop points.** Record +0x24 is the loop start and +0x28 the loop length, in
  frames. Every sustain stroke stores its loop already unrolled: from loop start
  to the end of the stroke, x[n] == x[n + loop_len] exactly. `--check` asserts
  this sample for sample, and asserts that loop_len + 1 does *not* hold.
- **The 5.x generation.** It has the same layout as 6.x, but its CBIN header is
  format 0, so the CNSP body starts at 0x18 instead of 0x2C. All offsets below
  are relative to that body start.

Layout, offsets relative to the CNSP body start (0x2C for 6.x, 0x18 for 5.x):

    +0x001C  32 bytes   name
    +0x008C  128 bytes  key map: MIDI note -> root key of its multisample
    +0x061E  u16 BE     channels (1 or 2)
    +0x0620  u16 BE     stroke count
    +0x0622  128 x u16  strokes per root key, in key order; expanding these
                        counts gives the root key of each stroke record
    +0x072A  N x 0x76   stroke records
      +0x08  u32  data offset, relative to the body start
      +0x0C  u8   kind: 0 sustain, 1 damper (45 of 82 files), 2 key-off release
      +0x0D  u8   velocity layer low bound, in a unit that depends on the
                  generation; see `midi_velocity`
      +0x0E  u32  frames
      +0x12  u16  pages
      +0x14  4 x i16  predictor history, left;  +0x1C  same, right
      +0x24  u32  loop start (0 on release strokes)
      +0x28  u32  loop length (0 on release strokes, and on 1 sustain stroke
                  in the corpus, which plays once)

    Audio: pages of 1022 bytes per channel. Page byte 1: order = b1 >> 5,
    width = b1 & 0x0F. Residuals are `width` bits wide, read LSB-first from
    16-bit big-endian words, interleaved L/R. Fixed LPC predictor of that order
    (binomial coefficients). Every page after the first repeats the previous
    page's last 64 frames, so its first 64 are dropped, and its history is the 4
    frames before those 64. Output scale: 8192 == full scale.

Not decoded: record bytes +0x02..+0x07, +0x2C..+0x75 (a second pair of frame
positions, and 16 level-like entries), page byte 0, and the header between the
key map and the channel count. The sample rate is 35000 Hz, taken from
nd-matrix-1 and not checked here.

Usage:
    python npno_decode.py <file.npno> [outdir]     WAVs + one SFZ
    python npno_decode.py --check <file.npno>...   verify invariants; exit 1 on failure
"""

import array
import struct
import sys
import wave
from pathlib import Path

sys.path.insert(0, str(Path(__file__).parent))
from nsmp_decode import PREDICTOR, parse_cbin, u16be, u32be  # noqa: E402

RATE = 35000
PAGE = 1022
OVERLAP = 64
SCALE = 8192

NAME = 0x1C
KEY_MAP = 0x8C
CHANNELS = 0x61E
N_STROKES = 0x620
KEY_COUNTS = 0x622
TABLE = 0x72A
RECORD = 0x76

SUSTAIN, DAMPER, RELEASE = 0, 1, 2


def parse_npno(data):
    tag, _, base = parse_cbin(data)
    if tag != "npno" or data[base : base + 4] != b"CNSP":
        raise ValueError(f"not an npno CNSP file (type {tag!r})")
    channels = u16be(data, base + CHANNELS)
    if channels not in (1, 2):
        raise ValueError(f"channel count {channels}")
    n = u16be(data, base + N_STROKES)
    counts = struct.unpack_from(">128H", data, base + KEY_COUNTS)
    roots = [k for k in range(128) for _ in range(counts[k])]
    if len(roots) != n:
        raise ValueError(f"key counts sum to {len(roots)}, header says {n} strokes")
    strokes = []
    for i in range(n):
        r = base + TABLE + i * RECORD
        strokes.append({
            "index": i,
            "root": roots[i],
            "kind": data[r + 0x0C],
            "vel_low": data[r + 0x0D],
            "offset": base + u32be(data, r + 0x08),
            "frames": u32be(data, r + 0x0E),
            "pages": u16be(data, r + 0x12),
            "hist": [list(struct.unpack_from(">4h", data, r + 0x14)),
                     list(struct.unpack_from(">4h", data, r + 0x1C))],
            "loop_start": u32be(data, r + 0x24),
            "loop_len": u32be(data, r + 0x28),
        })
    name = data[base + NAME : base + NAME + 32].split(b"\0")[0]
    return {
        "base": base,
        # CBIN format 0 is the 5.x generation; see midi_velocity.
        "vel_scale": 1 if data[4] == 1 else 4,
        "name": name.decode("latin-1").strip(),
        "channels": channels,
        "key_map": list(data[base + KEY_MAP : base + KEY_MAP + 128]),
        "strokes": strokes,
    }


def decode_stroke(data, channels, s):
    """Return one list of integer samples per channel, `frames` long."""
    size = PAGE * channels
    hist = [list(h) for h in s["hist"][:channels]]
    out = [[] for _ in range(channels)]
    for p in range(s["pages"]):
        page = data[s["offset"] + p * size : s["offset"] + (p + 1) * size]
        if len(page) < size:
            raise ValueError(f"stroke {s['index']}: page {p} runs past the file")
        order, width = page[1] >> 5, page[1] & 0x0F
        if order > 4 or width == 0:
            raise ValueError(f"stroke {s['index']}: page {p} header {page[1]:#04x}")
        # The NW1 binomial row for this order, applied to the 4 newest frames.
        a, b, c3, d = (list(PREDICTOR[order]) + [0, 0, 0, 0])[:4]
        h = [list(x) for x in hist]
        got = [[] for _ in range(channels)]
        buf = avail = 0
        mask, sign = (1 << width) - 1, 1 << (width - 1)
        for k in range(2, size, 2):
            buf |= ((page[k] << 8) | page[k + 1]) << avail
            avail += 16
            while avail >= width * channels:
                for c in range(channels):
                    v = buf & mask
                    buf >>= width
                    avail -= width
                    if v & sign:
                        v -= 1 << width
                    hc = h[c]
                    y = v + a * hc[3] + b * hc[2] + c3 * hc[1] + d * hc[0]
                    hc[0], hc[1], hc[2], hc[3] = hc[1], hc[2], hc[3], y
                    got[c].append(y)
        tail = len(got[0]) - OVERLAP
        hist = [g[tail - 4 : tail] for g in got]
        for c in range(channels):
            out[c] += got[c][OVERLAP:] if p else got[c]
    return [c[: s["frames"]] for c in out]


def check_file(path, stats=None):
    """Invariants that a wrong layout or a wrong decoder would break.
    Returns a list of failure strings; empty means every check held.

    A loop whose compared tail is all zeros repeats under any length, so it
    proves nothing: those are counted in `stats["silent"]`, not as passes."""
    data = Path(path).read_bytes()
    fails = []
    try:
        inst = parse_npno(data)
    except ValueError as e:
        return [f"parse: {e}"]
    ch, strokes = inst["channels"], inst["strokes"]
    if not strokes:
        return ["no strokes"]
    size = PAGE * ch
    for a, b in zip(strokes, strokes[1:]):
        if a["offset"] + a["pages"] * size != b["offset"]:
            fails.append(f"stroke {b['index']}: not contiguous with the one before")
    last = strokes[-1]
    if not 0 <= len(data) - (last["offset"] + last["pages"] * size) < size:
        fails.append("last stroke does not end at the end of the file")
    roots = {s["root"] for s in strokes}
    if not {k for k in inst["key_map"] if k != 0xFF} <= roots:
        fails.append("key map names a root key with no stroke")
    for s in strokes:
        try:
            x = decode_stroke(data, ch, s)
        except ValueError as e:
            fails.append(str(e))
            continue
        if len(x[0]) != s["frames"]:
            fails.append(f"stroke {s['index']}: {len(x[0])} frames, header says {s['frames']}")
        if s["kind"] == RELEASE:
            if s["loop_len"]:
                fails.append(f"stroke {s['index']}: release stroke with a loop")
            continue
        a, n = s["loop_start"], s["loop_len"]
        if not n:
            if stats is not None:
                stats["unlooped"] = stats.get("unlooped", 0) + 1
            continue
        if a + n > s["frames"]:
            fails.append(f"stroke {s['index']}: loop {a}+{n} outside {s['frames']} frames")
            continue
        silent = not any(any(x[c][a + n :]) for c in range(ch))
        if stats is not None:
            key = "silent" if silent else "verified"
            stats[key] = stats.get(key, 0) + 1
        for c in range(ch):
            if x[c][a + n :] != x[c][a : s["frames"] - n]:
                fails.append(f"stroke {s['index']} ch{c}: tail does not repeat the loop")
            elif any(x[c][a + n + 1 :]) and x[c][a + n + 1 :] == x[c][a : s["frames"] - n - 1]:
                fails.append(f"stroke {s['index']} ch{c}: loop_len + 1 also repeats; test is blind")
    return fails


def midi_velocity(raw, scale):
    """A layer bound in MIDI velocity. **A hypothesis, not a measurement**,
    and nothing here was checked against a Nord. Measured: the top sustain
    layer starts at raw 0..31 on 5.x, so 5.x is taken as MIDI / 4; and at raw
    0..150 on 6.x, where 13 of 18 files have no bound above 127, so 6.x is
    taken as MIDI. Bounds above 127 are clamped, which makes 14 of EP9's layers
    collide with their neighbour and never play. /2 on 6.x was tried and
    rejected: it put the top layer at MIDI 15..75."""
    return min(127, raw * scale)


def write_wav(path, chans):
    inter = array.array("h", bytes(2 * len(chans[0]) * len(chans)))
    for c, data in enumerate(chans):
        inter[c :: len(chans)] = array.array(
            "h", (max(-32768, min(32767, v * 32767 // SCALE)) for v in data))
    if sys.byteorder != "little":
        inter.byteswap()
    with wave.open(str(path), "wb") as w:
        w.setnchannels(len(chans))
        w.setsampwidth(2)
        w.setframerate(RATE)
        w.writeframes(inter.tobytes())


def key_ranges(key_map):
    """Root key -> (lowest, highest) MIDI note that the key map sends to it."""
    ranges = {}
    for note, root in enumerate(key_map):
        if root == 0xFF:
            continue
        lo, hi = ranges.get(root, (note, note))
        ranges[root] = (min(lo, note), max(hi, note))
    return ranges


def emit_sfz(path, inst, wavs, stem):
    ranges = key_ranges(inst["key_map"])
    lines = [
        f"// {stem} - generated by tools/npno_decode.py",
        f"// {len(inst['strokes'])} strokes, {inst['channels']} ch, {RATE} Hz",
        "",
        "<control>",
        "default_path=",
        "",
    ]
    for kind, header in ((SUSTAIN, ["<group>", "ampeg_release=0.3"]),
                         (RELEASE, ["<group>", "trigger=release"])):
        group = [s for s in inst["strokes"] if s["kind"] == kind]
        if not group:
            continue
        lines += header + [""]
        for root in sorted({s["root"] for s in group}):
            if root not in ranges:
                continue
            layers = sorted((s for s in group if s["root"] == root),
                            key=lambda s: s["vel_low"])
            vel = [midi_velocity(s["vel_low"], inst["vel_scale"]) for s in layers]
            lo, hi = ranges[root]
            for j, s in enumerate(layers):
                top = vel[j + 1] - 1 if j + 1 < len(layers) else 127
                lines += [
                    "<region>",
                    f"sample={wavs[s['index']].name}",
                    f"lokey={lo}",
                    f"hikey={hi}",
                    f"pitch_keycenter={root}",
                    f"lovel={vel[j]}",
                    f"hivel={max(top, vel[j])}",
                ]
                if kind == SUSTAIN and s["loop_len"]:
                    a, n = s["loop_start"], s["loop_len"]
                    lines += ["loop_mode=loop_continuous",
                              f"loop_start={a}", f"loop_end={a + n - 1}"]
                lines.append("")
    Path(path).write_text("\n".join(lines), encoding="utf-8")


def convert(src, outdir):
    data = Path(src).read_bytes()
    inst = parse_npno(data)
    stem = Path(src).stem
    outdir = Path(outdir)
    outdir.mkdir(parents=True, exist_ok=True)
    print(f"{Path(src).name}: {inst['name']!r}, {inst['channels']} ch, "
          f"{len(inst['strokes'])} strokes, body at {inst['base']:#x}")
    wavs = {}
    for s in inst["strokes"]:
        kind = {SUSTAIN: "s", DAMPER: "d", RELEASE: "r"}.get(s["kind"], f"k{s['kind']}")
        p = outdir / f"{stem}_{s['root']:03d}_{kind}_v{s['vel_low']:03d}_{s['index']:04d}.wav"
        write_wav(p, decode_stroke(data, inst["channels"], s))
        wavs[s["index"]] = p
    sfz = outdir / f"{stem}.sfz"
    emit_sfz(sfz, inst, wavs, stem)
    print(f"  wrote {len(wavs)} WAVs and {sfz}")
    return sfz


if __name__ == "__main__":
    args = sys.argv[1:]
    if not args:
        sys.exit(__doc__)
    if args[0] == "--check":
        bad = 0
        for f in args[1:]:
            stats = {}
            fails = check_file(f, stats)
            bad += bool(fails)
            loops = ", ".join(f"{k} {v}" for k, v in sorted(stats.items()))
            print(("FAIL " if fails else "ok   ") + Path(f).name
                  + (f"  (loops: {loops})" if loops else ""))
            for m in fails[:5]:
                print("       " + m)
            if len(fails) > 5:
                print(f"       ... {len(fails) - 5} more")
        print(f"{len(args) - 1 - bad}/{len(args) - 1} files pass")
        sys.exit(1 if bad else 0)
    convert(args[0], args[1] if len(args) > 1 else ".")