"""Emit an SFZ instrument from a Nord Sample Library file (.nsmp / .nsmp3 / .nsmp4).

`nsmp_decode.py` answers "does this come out as sound?" and writes loose WAVs.
This answers "can a sampler play it?" — it walks the `map` section for the
keyboard layout and emits one SFZ per source file alongside the WAVs.

The `map` layout below was deduced from the bytes of two factory files rather
than from documentation, and verified two ways on both: the section length is
predicted exactly, and the set of root keys in the zone table equals the set of
root keys in the `stk` sections.

    map section
      +0x0000  6 bytes    prefix: global level and detune
      +0x0006  128 x 10   per-note rows, one per MIDI note (codec 4)
                            [0..2] u24 BE level, 0x100000 == 1.0 (not a pitch ratio)
                            [3..5] zero
                            [6..9] SYNTH UNISON's neighbour keys
      +0x0506  32 bytes   SYNTH UNISON's settings; byte 31 is the zone count
      +0x0526  N x 16     zone records, N == the number of `stk` sections
                            [0]  root key      [1]  key high    [2]  key low
                            [7]  1 (constant)  [11] global id -> stk
                            [14] vel min       [15] vel max
      +...     2 bytes    padding

Codec 3 rows are 6 bytes rather than 10, so the note table is 768 bytes and
every offset after it shifts; that path is detected from the section length and
is untested — no codec 3 file was available.

Usage:
    python nsmp_to_sfz.py <file.nsmp4> [outdir]
"""

import struct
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
    write_wav,
)

NOTES = 128
ZONE_REC = 16
ZONE_HDR = 32
PREFIX = 6
PAD = 2


class MapLayout:
    """One candidate arrangement of a `map` payload.

    Three are known, all sharing a 6-byte prefix and a 128-row note table whose
    row width follows the codec. They differ in what sits between the note table
    and the zone records, and in how wide a zone record is:

      codec 4            32-byte zone-table header, then 16-byte records
      codec 3, map v14   a single count byte, then the same 16-byte records
      codec 3, map v12   a single count byte, then 11-byte records

    The `map` section version is not a reliable selector on its own — it is read
    from the section frame, and the same version number appears on files whose
    zone area differs. So every candidate is tried and the winner is decided by
    evidence, not by the version field.
    """

    def __init__(self, name, row, gap, rec, size, n_strokes):
        self.name = name
        self.row = row
        self.notes_at = PREFIX
        self.header_at = PREFIX + NOTES * row
        self.zones_at = self.header_at + gap
        self.rec = rec
        self.predicted = self.zones_at + n_strokes * rec + PAD
        self.size = size
        self.fits = self.zones_at + n_strokes * rec <= size


def candidates(size, n_strokes, codec4):
    """Every layout worth trying for this file, most likely first."""
    if codec4:
        return [MapLayout("codec4", 10, ZONE_HDR, 16, size, n_strokes)]
    return [
        MapLayout("codec3/rec11", 6, 1, 11, size, n_strokes),
        MapLayout("codec3/rec16", 6, 1, 16, size, n_strokes),
    ]


def read_zones(pay, lay, n_strokes):
    """Pull the zone records for one layout. 11-byte records omit `key_low`."""
    zones = []
    for i in range(n_strokes):
        z = pay[lay.zones_at + i * lay.rec : lay.zones_at + (i + 1) * lay.rec]
        if len(z) < lay.rec:
            return []
        wide = lay.rec >= 16
        zones.append({
            "index": i,
            "root": z[0],
            "key_high": z[1],
            # The 11-byte record has no low key: zones tile upward, so the low
            # edge is the previous zone's high plus one. Filled in by the caller,
            # which is the only place that knows the ordering.
            "key_low": z[2] if wide else None,
            "global_id": z[11] if wide else z[8],
            "vel_min": z[14] if wide else 0,
            "vel_max": z[15] if wide else 127,
        })
    return zones


def fill_low_keys(zones):
    """Close the gaps left by 11-byte records, in root order."""
    ordered = sorted(zones, key=lambda z: z["root"])
    previous_high = -1
    for z in ordered:
        if z["key_low"] is None:
            z["key_low"] = previous_high + 1
        previous_high = z["key_high"]
    return zones


def parse_map(pay, n_strokes, codec4, stroke_roots):
    """Return (layout, zones), choosing the layout the bytes actually support.

    The test is **root-key agreement**: the set of root keys in the zone table
    must equal the set read from the `stk` section headers. That is far stronger
    than a length check — a wrong layout can coincidentally predict the right
    size, but it will not reproduce fifteen specific root notes — and it is what
    lets a new variant be accepted on evidence rather than on a version number.
    """
    want = sorted(stroke_roots)
    for lay in candidates(len(pay), n_strokes, codec4):
        if not lay.fits:
            continue
        zones = read_zones(pay, lay, n_strokes)
        if zones and sorted(z["root"] for z in zones) == want:
            return lay, fill_low_keys(zones)
    return None, []


def decode_strokes(data, strokes, codec4, legacy, outdir, stem):
    """Decode every stroke to WAV. Returns {root: dict of placement facts}."""
    written = {}
    for n, (_, _, off, size) in enumerate(strokes):
        pay = data[off : off + size]
        n_ch = pay[0x08] or 1
        root = pay[0x05]
        peak = u24be(pay, 0x0D)
        rate = u16be(pay, 0x06) or 35002
        base = 0x6C if not legacy else 0x60

        # The region pointers give the compressed length, so the audio start is
        # computed and then confirmed, rather than searched for from a fixed
        # base. That is what recovers the stroke the fixed-base search misses.
        regions = read_regions(pay)
        seed = audio_start_seed(size, regions) if regions else None
        start = find_audio_start(pay, n_ch, codec4, peak, base, seed=seed)
        if start is None and seed is not None:
            start = find_audio_start(pay, n_ch, codec4, peak, base)
        if start is None:
            print(f"  stk[{n}] root={root}: no valid audio start — skipped")
            continue

        marks = {}
        chans, _ = decode_stream(pay[start:], n_ch, codec4, marks=marks)
        if not chans or not chans[0]:
            print(f"  stk[{n}] root={root}: no samples — skipped")
            continue

        # The loop runs from the third pointer to the stroke's last frame. It is
        # stored already faded: the frames before the two ends are equal, so the
        # sampler wraps with no crossfade (docs/references.md). SFZ's loop_end is
        # the last frame played.
        loop = None
        if regions and not regions["one_shot"]:
            first = word_to_sample(marks, regions["loop_start"] - regions["start"])
            if first is not None and first < len(chans[0]):
                loop = (first, len(chans[0]) - 1)

        lo = min(min(c) for c in chans if c)
        hi = max(max(c) for c in chans if c)
        out = Path(outdir) / f"{stem}_root{root:03d}.wav"
        write_wav(out, chans, lo, hi, rate)
        written[root] = {
            "path": out,
            "frames": min(len(c) for c in chans),
            "rate": rate,
            "loop": loop,
            "one_shot": bool(regions and regions["one_shot"]),
            "seeded": seed is not None,
        }
    return written


def emit_sfz(path, zones, wavs, stem):
    """Write one SFZ. Regions are keyed to zones; a zone with no decoded audio
    is written as a comment rather than dropped, so a partial decode is visible
    in the instrument instead of silently narrowing its range."""
    lines = [
        f"// {stem} — generated by tools/nsmp_to_sfz.py",
        f"// {len(zones)} zones, {len(wavs)} decoded",
        "",
        "<control>",
        "default_path=",
        "",
        "<global>",
        "ampeg_release=0.3",
        "",
    ]
    placed = 0
    for z in sorted(zones, key=lambda z: z["root"]):
        got = wavs.get(z["root"])
        if not got:
            lines.append(f"// zone {z['index']}: root {z['root']} not decoded")
            continue
        placed += 1
        lines += [
            "<region>",
            f"sample={got['path'].name}",
            f"lokey={z['key_low']}",
            f"hikey={z['key_high']}",
            f"pitch_keycenter={z['root']}",
            f"lovel={z['vel_min']}",
            f"hivel={z['vel_max']}",
        ]
        if got["one_shot"]:
            lines.append("loop_mode=one_shot")
        elif got["loop"]:
            first, last = got["loop"]
            lines += [
                "loop_mode=loop_continuous",
                f"loop_start={first}",
                f"loop_end={last}",
            ]
        lines += [
            # The WAV carries the stroke's own recorded rate, so the sampler
            # resolves it from the file header. The map prefix's detune (17 files,
            # up to 35 cents) is not exported.
            f"// {got['frames']} frames @ {got['rate']} Hz, "
            f"global id {z['global_id']}",
            "",
        ]
    Path(path).write_text("\n".join(lines), encoding="utf-8")
    return placed


def convert(src, outdir):
    data = Path(src).read_bytes()
    tag, version, body = parse_cbin(data)
    legacy = version < 300
    codec4 = version >= 400
    stem = Path(src).stem
    print(f"{Path(src).name}: type={tag} version={version} "
          f"codec{'4' if codec4 else '3' if not legacy else '1/2'}")

    sections = list(walk_sections(data, body, len(data), legacy))
    strokes = [s for s in sections if s[0] == "stk"]
    maps = [s for s in sections if s[0] == "map"]
    if not strokes:
        print("  no stk sections — nothing to emit")
        return None
    if not maps:
        print("  no map section — cannot place zones")
        return None

    _, _, moff, msize = maps[0]
    stk_roots = [data[o + 0x05] for _, _, o, _ in strokes]
    lay, zones = parse_map(data[moff : moff + msize], len(strokes), codec4,
                           stk_roots)
    if lay is None:
        print(f"  map: {msize} bytes, {len(strokes)} strokes — "
              "no layout reproduces the stroke root keys")
        print("  refusing to guess zone offsets")
        return None
    print(f"  map: {msize} bytes, {len(strokes)} strokes, "
          f"layout {lay.name}, roots agree")

    Path(outdir).mkdir(parents=True, exist_ok=True)
    wavs = decode_strokes(data, strokes, codec4, legacy, outdir, stem)

    sfz = Path(outdir) / f"{stem}.sfz"
    placed = emit_sfz(sfz, zones, wavs, stem)
    span = (min(z["key_low"] for z in zones), max(z["key_high"] for z in zones))
    print(f"  wrote {sfz} — {placed}/{len(zones)} regions, keys {span[0]}..{span[1]}")
    return sfz


if __name__ == "__main__":
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    out = Path(sys.argv[2] if len(sys.argv) > 2 else ".")
    for f in [a for a in sys.argv[1:2]]:
        convert(f, out)
