"""Decode a Nord Sample Library file (.nsmp / .nsmp3 / .nsmp4) to WAV.

Standard library only. Implements the NW1 codec as documented by the OpenNord
project (https://github.com/simonflore/opennord, docs/NSMP-CODEC.md).

The point of this tool is to answer one question with audio rather than with a
README: does the Nord sample content actually come out as sound?

Usage:
    python nsmp_decode.py <file.nsmp4> [outdir]
"""

import struct
import sys
import wave
from pathlib import Path

# Pascal's triangle rows with alternating signs. Index by filter order.
PREDICTOR = [
    [],
    [1],
    [2, -1],
    [3, -3, 1],
    [4, -6, 4, -1],
    [5, -10, 10, -5, 1],
    [6, -15, 20, -15, 6, -1],
    [7, -21, 35, -35, 21, -7, 1],
]

HIST = 32  # circular history depth, per channel


def u32be(b, o):
    return struct.unpack_from(">I", b, o)[0]


def u24be(b, o):
    return (b[o] << 16) | (b[o + 1] << 8) | b[o + 2]


def u16be(b, o):
    return struct.unpack_from(">H", b, o)[0]


# --- container ---------------------------------------------------------------


def parse_cbin(data):
    """Return (type_tag, version, body_offset)."""
    if data[:4] != b"CBIN":
        raise ValueError(f"not a CBIN file (magic {data[:4]!r})")
    fmt_type = data[4]
    type_tag = data[8:12].decode("ascii", "replace")
    version = struct.unpack_from("<H", data, 0x14)[0]
    # Format 1 carries a CRC-32 and starts the body at 0x2C; format 0 has no
    # checksum and starts immediately.
    body = 0x2C if fmt_type == 1 else 0x18
    return type_tag, version, body


def walk_sections(data, start, end, legacy):
    """Yield (tag, version, payload_offset, payload_size) over a flat sequence.

    Codec 3/4 frames are [tag u32 BE][version u32 BE][size u32 BE].
    Codec 1/2 frames are [tag u8x3][version u16][size u24].
    """
    o = start
    while o + (9 if legacy else 12) <= end:
        if legacy:
            tag = data[o : o + 3].decode("ascii", "replace")
            ver = u16be(data, o + 3)
            size = u24be(data, o + 5)
            head = 9
        else:
            raw = data[o : o + 4]
            tag = raw.lstrip(b"\x00").decode("ascii", "replace")
            ver = u32be(data, o + 4)
            size = u32be(data, o + 8)
            head = 12
        if size < 0 or o + head + size > end:
            break
        yield tag, ver, o + head, size
        o += head + size


# --- bitstream ---------------------------------------------------------------


class BitReader:
    """MSB-first reader over a big-endian u32 word stream."""

    def __init__(self, words):
        self.words = words
        self.i = 0
        self.acc = 0
        self.avail = 0

    def read_signed(self, width):
        while self.avail < width:
            if self.i >= len(self.words):
                self.acc = (self.acc << 32) & ((1 << 96) - 1)
            else:
                self.acc = (self.acc << 32) | self.words[self.i]
                self.i += 1
            self.avail += 32
        shift = self.avail - width
        v = (self.acc >> shift) & ((1 << width) - 1)
        self.avail = shift
        self.acc &= (1 << self.avail) - 1 if self.avail else 0
        if v >> (width - 1):  # sign extend
            v -= 1 << width
        return v


# --- audio -------------------------------------------------------------------


def walk_blocks(body, n_ch, codec4, offset):
    """Walk the block chain from `offset` without decoding. Returns (blocks,
    samples, consumed) or None if a header is invalid.

    Used to locate the audio start: the stroke header is documented as 108-140
    bytes and varies with the optional SampleUnison block, so a fixed 0x6C is
    wrong for some strokes. A candidate offset is right when the whole chain
    parses and consumes essentially all remaining bytes.
    """
    o, blocks, samples = offset, 0, 0
    while o + 4 <= len(body):
        word = u32be(body, o)
        o += 4
        count = word & 0x3FFF
        order = (word >> 14) & 0xF
        width = ((word >> 19) & 0xF) + 1
        if (word >> 31) & 1 and width == 1 and order == 0:
            return blocks, samples, o - offset
        if order >= len(PREDICTOR):
            return None
        if count == 0:
            continue
        per_ch = count // n_ch if n_ch else count
        if per_ch == 0:
            return None
        if codec4:
            total_w = ((per_ch * width + 31) // 32) * n_ch
        else:
            total_w = (count * width + 31) // 32
        if o + total_w * 4 > len(body):
            # Streams end without a sentinel: a trailing header with no payload
            # left is the end of the data, not a misparse.
            if len(body) - o <= 4:
                return blocks, samples, len(body) - offset
            return None
        o += total_w * 4
        blocks += 1
        samples += per_ch
    return blocks, samples, o - offset


def read_regions(body):
    """Return the stroke's four region pointers, or None if out of range.

    They live at +0x12, +0x1b, +0x24 and +0x2d as u32 BE, nine bytes apart, and
    are cumulative across the whole file rather than stroke-relative: the start,
    where FAST ATK starts, the loop's start, and the end, which is the loop's end
    too. A stroke whose loop starts at its end is a one-shot.

    **Units are 32-bit words of the compressed stream, not samples.** OpenNord
    documents them as "per-channel samples"; measured against the block chain on
    two factory files they track compressed word counts instead, which is why
    `end - start` never equals the decoded sample count. A loop point therefore
    cannot be turned into a sample index without walking the blocks — see
    `decode_stream(mark_words=...)`.
    """
    if len(body) < 0x31:
        return None
    start = u32be(body, 0x12)
    fast_attack = u32be(body, 0x1B)
    loop_start = u32be(body, 0x24)
    end = u32be(body, 0x2D)
    if not start <= fast_attack <= loop_start <= end:
        return None
    return {
        "start": start,
        "fast_attack": fast_attack,
        "loop_start": loop_start,
        "end": end,
        "one_shot": loop_start == end,
    }


def audio_start_seed(size, regions):
    """Where the region pointers say a stroke's audio begins.

    `end - start` is the stroke's compressed length in words, so the audio must
    begin that many words before the section ends. Measured across 36 strokes
    the exact start is four bytes below that, but the seeded search is what
    settles it — this only has to land close.
    """
    return size - (regions["end"] - regions["start"]) * 4 - 4


def find_audio_start(body, n_ch, codec4, peak, base=0x6C, span=96, seed=None):
    """Locate the audio start for one stroke.

    The stroke header is 108-140 bytes and varies with the optional
    SampleUnison block, so a fixed offset is wrong for some strokes. Two tests
    decide a candidate, and the second is the one that matters: a structurally
    valid but misaligned start still parses, and only diverges once the
    predictor runs. The header's own `peak` field is the ground truth for that.

    When `seed` is given — from `audio_start_seed` — the window is centred on it
    instead of starting at `base`, and the candidate nearest the seed wins. That
    matters: searching up from a fixed base finds the first *plausible* offset,
    which on some strokes is a few bytes early and silently truncates the
    decode, and on at least one stroke finds nothing at all.
    """
    if seed is not None:
        return _search_near(body, n_ch, codec4, peak, seed)
    best = None
    for off in range(base, min(base + span, len(body))):
        r = walk_blocks(body, n_ch, codec4, off)
        if not r:
            continue
        blocks, samples, consumed = r
        if blocks < 2 or samples < 64:
            continue
        slack = len(body) - off - consumed
        if not 0 <= slack <= 4:
            continue

        # Decode a prefix and check the amplitude lands near the declared peak.
        chans, _ = decode_stream(body[off:], n_ch, codec4, limit_words=4000)
        amp = max((max(abs(v) for v in c) for c in chans if c), default=0)
        if amp == 0 or peak and amp > 4 * peak:
            continue

        err = abs(amp - peak) / peak if peak else 0
        score = (round(err, 2), slack, off)
        if best is None or score < best[0]:
            best = (score, off)
    return best[1] if best else None


def _search_near(body, n_ch, codec4, peak, seed, window=160):
    """Pick the offset nearest `seed` whose block chain consumes the section.

    No amplitude test here: the region pointers already localise the start to a
    few bytes, so the structural test alone is decisive, and dropping the
    amplitude check is what lets this succeed on strokes whose `peak` field
    reads as garbage.
    """
    best = None
    lo = max(0, seed - window)
    hi = min(len(body), seed + window)
    for off in range(lo, hi):
        r = walk_blocks(body, n_ch, codec4, off)
        if not r:
            continue
        blocks, samples, consumed = r
        slack = len(body) - off - consumed
        if blocks < 2 or not 0 <= slack <= 4:
            continue
        cand = (abs(off - seed), off)
        if best is None or cand < best:
            best = cand
    return best[1] if best else None


def decode_stream(body, n_ch, codec4, limit_words=None, marks=None):
    """Decode NW1 blocks from `body` (bytes) into per-channel int lists.

    `marks` is a dict that, when passed, is filled with a word-offset to
    sample-index table taken at every block boundary. The region pointers in a
    stroke header are word offsets into this stream, and a block holds a
    variable number of samples at a variable bit width, so the only way to turn
    one into a sample index is to record the correspondence while decoding.
    """
    out = [[] for _ in range(n_ch)]
    hist = [[0] * HIST for _ in range(n_ch)]
    head = [0] * n_ch
    o = 0
    blocks = 0
    if marks is not None:
        marks[0] = 0

    while o + 4 <= len(body):
        word = u32be(body, o)
        o += 4
        count = word & 0x3FFF
        order = (word >> 14) & 0xF
        width = ((word >> 19) & 0xF) + 1
        linear = (word >> 31) & 1

        if linear and width == 1 and order == 0:
            break  # stop sentinel
        if count == 0:
            continue  # codec 4 region marker
        if order >= len(PREDICTOR):
            break

        per_ch = count // n_ch if n_ch else count
        if per_ch == 0:
            continue

        # Words consumed by this block.
        if codec4:
            wpc = (per_ch * width + 31) // 32
            total_w = wpc * n_ch
        else:
            total_w = (count * width + 31) // 32
        if o + total_w * 4 > len(body):
            break
        words = list(struct.unpack_from(f">{total_w}I", body, o))
        o += total_w * 4

        if codec4:
            # Word w belongs to channel w % n_ch.
            readers = [BitReader(words[c::n_ch]) for c in range(n_ch)]
            for _ in range(per_ch):
                for c in range(n_ch):
                    _emit(readers[c], width, order, hist[c], head, c, out[c])
        else:
            r = BitReader(words)
            for i in range(count):
                c = i % n_ch
                _emit(r, width, order, hist[c], head, c, out[c])

        blocks += 1
        if marks is not None:
            marks[o // 4] = len(out[0])
        if limit_words and sum(len(x) for x in out) > limit_words:
            break

    return out, blocks


def word_to_sample(marks, word):
    """Resolve a word offset to a sample index using a `decode_stream` table.

    Loop points land on block boundaries in every stroke measured, so this
    normally hits exactly; when it does not, the last boundary at or before the
    target is the honest answer — rounding forward would place a loop past
    audio that has not been decoded yet.
    """
    if not marks:
        return None
    best = None
    for w, s in marks.items():
        if w <= word and (best is None or w > best[0]):
            best = (w, s)
    return best[1] if best else None


def _emit(reader, width, order, hist_c, head, c, out_c):
    acc = reader.read_signed(width)
    h = head[c]
    for k, g in enumerate(PREDICTOR[order]):
        acc += g * hist_c[(h - 1 - k) & (HIST - 1)]
    hist_c[h] = acc
    head[c] = (h + 1) & (HIST - 1)
    out_c.append(acc)


# --- driver ------------------------------------------------------------------


def decode_file(path, outdir):
    data = Path(path).read_bytes()
    tag, version, body = parse_cbin(data)
    legacy = version < 300
    codec4 = version >= 400
    print(f"{Path(path).name}: type={tag} version={version} body=0x{body:X} "
          f"codec{'4' if codec4 else '3' if not legacy else '1/2'}")

    sections = list(walk_sections(data, body, len(data), legacy))
    root = [s for s in sections if s[0] == "NSMP"]
    if root:
        # Sections live after the 4-byte root payload, at the same level.
        pass
    for t, v, off, size in sections:
        print(f"  section {t!r:8} ver={v:<5} off=0x{off:X} size={size}")

    strokes = [s for s in sections if s[0] == "stk"]
    if not strokes:
        print("  no stk sections found")
        return

    written = []
    for n, (t, v, off, size) in enumerate(strokes):
        pay = data[off : off + size]
        n_ch = pay[0x08] or 1
        root_key = pay[0x05]
        peak = u24be(pay, 0x0D)
        # The u16 at 0x06 is documented as a "pitch base" constant 0x88BA. That
        # is 35002 decimal, and measuring the decoded fundamental against the
        # root key confirms it is simply the sample rate in Hz.
        rate = u16be(pay, 0x06) or 35002
        base = 0x6C if not legacy else 0x60

        # Prefer the region pointers: they give the compressed length, so the
        # audio start is computed and confirmed rather than searched for from a
        # fixed base. Searching finds the first plausible offset, which on some
        # strokes is a few bytes early and truncates silently, and on at least
        # one stroke finds nothing at all.
        regions = read_regions(pay)
        seed = audio_start_seed(size, regions) if regions else None
        bin_off = find_audio_start(pay, n_ch, codec4, peak, base, seed=seed)
        if bin_off is None and seed is not None:
            bin_off = find_audio_start(pay, n_ch, codec4, peak, base)
        if bin_off is None:
            print(f"  stk[{n}] root={root_key}: no valid audio start found")
            continue

        chans, blocks = decode_stream(pay[bin_off:], n_ch, codec4)
        if not chans or not chans[0]:
            print(f"  stk[{n}] root={root_key}: no samples decoded")
            continue
        lo = min(min(c) for c in chans if c)
        hi = max(max(c) for c in chans if c)
        cnt = min(len(c) for c in chans)
        print(f"  stk[{n}] root={root_key:3} ch={n_ch} rate={rate} "
              f"audio@0x{bin_off:X} blocks={blocks} samples={cnt} "
              f"peak={peak} decoded={max(abs(lo), abs(hi))}")

        out = Path(outdir) / f"{Path(path).stem}_root{root_key:03d}.wav"
        write_wav(out, chans, lo, hi, rate)
        written.append(out)
    return written


def write_wav(path, chans, lo, hi, rate=35002):
    peak = max(abs(lo), abs(hi)) or 1
    scale = 32767 / peak
    n = min(len(c) for c in chans)
    frames = bytearray()
    for i in range(n):
        for c in chans:
            frames += struct.pack("<h", int(max(-32768, min(32767, c[i] * scale))))
    with wave.open(str(path), "wb") as w:
        w.setnchannels(len(chans))
        w.setsampwidth(2)
        w.setframerate(rate)
        w.writeframes(bytes(frames))
    print(f"    wrote {path} ({n} frames, {len(chans)} ch)")


if __name__ == "__main__":
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    outdir = Path(sys.argv[2] if len(sys.argv) > 2 else ".")
    outdir.mkdir(parents=True, exist_ok=True)
    decode_file(sys.argv[1], outdir)
