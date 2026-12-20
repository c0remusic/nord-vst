"""Probe a Nord Piano Library file (.npno) against the working NW1 decoder.

Answers ticket 03: how far does the `.nsmp` block decoder get on `.npno` audio?

This is a reporting tool, not a decoder. It runs three tests and prints what
each one found, so that a negative result can be stated as precisely as a
positive one:

1. **Container.** Parse the CBIN envelope and the CNSP header, and try to walk
   the body as a flat section list the way `.nsmp` is walked.
2. **Block framing.** Try the NW1 block-header parser at *every* 4-byte-aligned
   offset in the file, for both channel counts and both codec-3 and codec-4
   word packings, and report the longest chain that parses. On `.nsmp` the true
   audio offset yields a chain that consumes the whole payload; anything much
   shorter is coincidence, and the distribution printed alongside says which.
3. **Compressed or encrypted.** Shannon entropy, a chi-squared test against a
   uniform byte distribution, and residual zlib compressibility, each against an
   `os.urandom` baseline measured in the same run. This tool never attempts to
   defeat encryption — it only measures whether encryption is what it is looking
   at.

Usage:
    python npno_probe.py <file.npno> [file.npno ...] [--quick]
"""

import math
import os
import struct
import sys
import zlib
from collections import Counter
from pathlib import Path

sys.path.insert(0, str(Path(__file__).parent))
from nsmp_decode import PREDICTOR, walk_sections  # noqa: E402

U32BE = struct.Struct(">I")
WINDOW = 1 << 20  # 1 MB, the sample size the randomness tests are calibrated on


# --- container ---------------------------------------------------------------


def parse_cbin(data):
    """Return (fmt_type, type_tag, version, body_offset).

    Same envelope as `.nsmp`, but `.npno` carries a different type tag, so the
    tag is returned rather than asserted.
    """
    if data[:4] != b"CBIN":
        raise ValueError(f"not a CBIN file (magic {data[:4]!r})")
    fmt_type = data[4]
    type_tag = data[8:12].decode("ascii", "replace")
    version = struct.unpack_from("<H", data, 0x14)[0]
    body = 0x2C if fmt_type == 1 else 0x18
    return fmt_type, type_tag, version, body


def report_container(data):
    fmt_type, tag, version, body = parse_cbin(data)
    legacy = version < 300
    codec4 = version >= 400
    print(f"  CBIN fmt={fmt_type} type={tag!r} version={version} "
          f"size={len(data)} body=0x{body:X} "
          f"codec{'4' if codec4 else '3' if not legacy else '1/2'}")
    print(f"  CBIN CRC-32 @0x18: {data[0x18:0x1C].hex()}")

    inner = data[body : body + 4]
    print(f"  inner tag @0x{body:X}: {inner!r}")
    if inner == b"CNSP":
        # Differential reading across the 26 factory files: the u16 BE at +4 is
        # 0x0464 on every 6.x file, the four bytes after it vary with no
        # relation to file size, and the same 0x0464 repeats at 0x42 ahead of a
        # small enumeration that tracks the instrument family.
        print(f"    CNSP ver  @0x{body+4:X}: 0x{data[body+4:body+6].hex()}")
        print(f"    CNSP CRC  @0x{body+6:X}: {data[body+6:body+10].hex()}")
        print(f"    family    @0x42:    {data[0x42:0x48].hex()}")

    for label, is_legacy in (("modern", False), ("legacy", True)):
        print(f"  flat section walk, {label} framing:", end=" ")
        secs = list(walk_sections(data, body, len(data), legacy=is_legacy))
        print(f"{len(secs)} section(s)")
        for t, v, off, size in secs[:8]:
            # Section tags here are not reliably ASCII — the walk is being run
            # on a container that may not use this framing at all, which is the
            # thing under test. Render them byte-safe.
            safe = "".join(c if 32 <= ord(c) < 127 else "." for c in t)
            print(f"    {safe!r:8} ver={v:<8} off=0x{off:06X} size={size}")
    return codec4


# --- block framing -----------------------------------------------------------


def walk_chain(data, o, n_ch, codec4, maxb=1 << 20):
    """Walk the NW1 block chain from `o`. Returns (blocks, stop_reason).

    Deliberately a copy of the live decoder's header arithmetic rather than a
    call into it: the point is to test that exact framing, so it must not drift
    if the decoder gains a fallback.
    """
    n = len(data)
    blocks = 0
    while o + 4 <= n and blocks < maxb:
        word = U32BE.unpack_from(data, o)[0]
        o += 4
        count = word & 0x3FFF
        order = (word >> 14) & 0xF
        width = ((word >> 19) & 0xF) + 1
        if (word >> 31) & 1 and width == 1 and order == 0:
            return blocks, "sentinel"
        if order >= len(PREDICTOR):
            return blocks, "bad-order"
        if count == 0:
            continue
        per_ch = count // n_ch if n_ch else count
        if per_ch == 0:
            return blocks, "empty-channel"
        if codec4:
            total_w = ((per_ch * width + 31) // 32) * n_ch
        else:
            total_w = (count * width + 31) // 32
        if o + total_w * 4 > n:
            return blocks, "overrun"
        o += total_w * 4
        blocks += 1
    return blocks, "maxed"


def scan_framing(data, quick):
    """Try the NW1 framing at every aligned offset; report the best chain.

    A real NW1 body of this size needs thousands of blocks. The `>=N` counts
    are the control: random bytes clear a per-word check about half the time,
    so short chains appear in bulk and prove nothing.
    """
    end = min(len(data), 1 << 20) if quick else len(data)
    print(f"  scanning {end // 4} aligned offsets"
          f"{' (--quick: first 1 MB)' if quick else ''}")
    for n_ch in (1, 2):
        for codec4 in (True, False):
            best_b, best_o, best_why = 0, 0, ""
            hist = Counter()
            for o in range(0, end - 4, 4):
                b, why = walk_chain(data, o, n_ch, codec4)
                hist[b] += 1
                if b > best_b:
                    best_b, best_o, best_why = b, o, why
            ge = lambda k: sum(v for kk, v in hist.items() if kk >= k)  # noqa: E731
            print(f"    ch={n_ch} codec{4 if codec4 else 3}: "
                  f"longest={best_b} blocks @0x{best_o:06X} ({best_why})  "
                  f">=8:{ge(8)} >=20:{ge(20)} >=50:{ge(50)} >=200:{ge(200)}")


# --- compressed or encrypted -------------------------------------------------


def entropy(b):
    counts = Counter(b)
    n = len(b)
    return -sum((c / n) * math.log2(c / n) for c in counts.values())


def chi_squared(b):
    """Against a uniform byte distribution. ~255 for random; huge for biased."""
    counts = Counter(b)
    expected = len(b) / 256
    return sum((counts.get(i, 0) - expected) ** 2 / expected for i in range(256))


def report_randomness(data, label):
    mid = len(data) // 2
    sample = data[mid : mid + WINDOW]
    if len(sample) < WINDOW // 4:
        sample = data[-WINDOW:]
    ratio = 100 * len(zlib.compress(sample, 9)) / len(sample)
    print(f"    {label:28} entropy={entropy(sample):7.4f} b/B  "
          f"chi2={chi_squared(sample):12.1f}  zlib={ratio:5.1f}%")


def probe(path, quick):
    data = Path(path).read_bytes()
    print(f"\n=== {Path(path).name} ===")
    codec4 = report_container(data)
    print("\n  -- NW1 block framing --")
    scan_framing(data, quick)
    print("\n  -- compressed or encrypted --")
    baseline = os.urandom(WINDOW)
    print(f"    {'[baseline] os.urandom':28} entropy={entropy(baseline):7.4f} b/B  "
          f"chi2={chi_squared(baseline):12.1f}  "
          f"zlib={100 * len(zlib.compress(baseline, 9)) / WINDOW:5.1f}%")
    report_randomness(data, "this file, 1 MB mid-body")
    return codec4


if __name__ == "__main__":
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    if not args:
        sys.exit(__doc__)
    quick = "--quick" in sys.argv
    for f in args:
        probe(f, quick)
