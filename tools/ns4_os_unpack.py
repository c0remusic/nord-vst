"""Unpack a Nord Stage 4 OS update: installer .exe -> firmware segments, verified.

Standard library only. The container layout was published by nd-matrix-1
(docs/specs/cbin-and-presets.md, section 5). This re-derives it from the bytes and
checks it with the firmware's own checksums, on OS v1.64 and v1.66:

    installer .exe   PE resource type "BIN", id 101 = the OS image
    OS image         u32 BE header size (0x20), image 0 length,
                     image 1 start, image 1 length
    each image       20-byte sub-header (segment count, u32 BE at +0x10), then
                     44-byte segment records from +0x14:
                       tag[4]  offset  size  load  checksum   (u32 BE each)
                       CODE adds: compressed length, checksum of the compressed bytes
    segments         SRAM (load 0x80000000) and ARM0 (load 0xFFFF0020) are raw;
                     CODE (load 0xC0000000) is LZO1X-compressed
    checksum         0xFFFFFFFF - (sum of the bytes & 0xFFFFFFFF)

Every segment's checksum must match, CODE both before and after decompression.
The image is cut into bank<N>_<TAG>.bin files.

Usage:
    python ns4_os_unpack.py <Update Nord Stage 4 OS vX.exe> <outdir>
    python ns4_os_unpack.py --check <installer.exe>...   verify only; exit 1 on failure
"""

import struct
import sys
from pathlib import Path

# Where the installer keeps the OS image.
OS_RESOURCE = ("BIN", 101)


def pe_resource(data, type_name, res_id):
    """Bytes of the resource `type_name`/`res_id` in a PE file."""
    pe = struct.unpack_from("<I", data, 0x3C)[0]
    if data[pe:pe + 4] != b"PE\0\0":
        raise ValueError("not a PE file")
    nsec, = struct.unpack_from("<H", data, pe + 6)
    optsz, = struct.unpack_from("<H", data, pe + 20)
    opt = pe + 24
    dirs = opt + (96 if struct.unpack_from("<H", data, opt)[0] == 0x10B else 112)
    res_rva, = struct.unpack_from("<I", data, dirs + 16)
    if res_rva == 0:
        raise ValueError("no resource directory")
    sections = [struct.unpack_from("<IIII", data, opt + optsz + 40 * i + 8)
                for i in range(nsec)]

    def at(rva):
        for vsize, va, rsize, raw in sections:
            if va <= rva < va + max(vsize, rsize):
                return rva - va + raw
        raise ValueError(f"RVA {rva:#x} in no section")

    base = at(res_rva)

    def name(n):
        if not n & 0x80000000:
            return str(n)
        o = base + (n & 0x7FFFFFFF)
        length, = struct.unpack_from("<H", data, o)
        return data[o + 2:o + 2 + 2 * length].decode("utf-16-le")

    def entries(o):
        named, ids = struct.unpack_from("<HH", data, o + 12)
        for i in range(named + ids):
            yield struct.unpack_from("<II", data, o + 16 + 8 * i)

    for t_name, t in entries(base):
        if name(t_name) != type_name:
            continue
        for i_name, i in entries(base + (t & 0x7FFFFFFF)):
            if name(i_name) != str(res_id):
                continue
            for _, leaf in entries(base + (i & 0x7FFFFFFF)):
                rva, size = struct.unpack_from("<II", data, base + leaf)
                return data[at(rva):at(rva) + size]
    raise ValueError(f"no resource {type_name}/{res_id}")


def lzo1x(src):
    """Standard LZO1X decompression. Raises on a match that reaches before the start."""
    def extend(ip, base):
        """A zero-run length extension: returns (extra length, new ip)."""
        extra = 0
        while src[ip] == 0:
            extra += 255
            ip += 1
        return extra + base + src[ip], ip + 1

    dst = bytearray()
    ip = state = 0
    if src[0] > 17:
        n = src[0] - 17
        dst += src[1:1 + n]
        ip, state = 1 + n, (4 if n >= 4 else n)
    while True:
        t = src[ip]
        ip += 1
        if t < 16:
            if state == 0:  # literal run
                if t == 0:
                    t, ip = extend(ip, 15)
                dst += src[ip:ip + t + 3]
                ip += t + 3
                state = 4
                continue
            far, length = (0x800, 3) if state == 4 else (0, 2)
            pos = len(dst) - 1 - far - (t >> 2) - (src[ip] << 2)
            ip += 1
            state = t & 3
        elif t >= 64:
            pos = len(dst) - 1 - ((t >> 2) & 7) - (src[ip] << 3)
            ip += 1
            length, state = (t >> 5) + 1, t & 3
        else:
            m3 = t >= 32
            mask = 31 if m3 else 7
            length = t & mask
            if length == 0:
                length, ip = extend(ip, mask)
            length += 2
            d16 = src[ip] | (src[ip + 1] << 8)
            ip += 2
            if m3:
                pos = len(dst) - 1 - (d16 >> 2)
            else:
                pos = len(dst) - ((t & 8) << 11) - (d16 >> 2)
                if pos == len(dst):
                    return dst  # end-of-stream marker
                pos -= 0x4000
            state = d16 & 3
        if pos < 0:
            raise ValueError(f"LZO1X match before the start, input offset {ip:#x}")
        if pos + length <= len(dst):
            dst += dst[pos:pos + length]
        else:  # the match overlaps its own output: it repeats with period len - pos
            period = dst[pos:]
            dst += (period * (length // len(period) + 1))[:length]
        dst += src[ip:ip + state]
        ip += state


def checksum(b):
    return 0xFFFFFFFF - (sum(b) & 0xFFFFFFFF)


def unpack(image):
    """Return [(name, bytes, failures)] per segment, every checksum verified.
    A structure that cannot be read raises ValueError; a segment that reads but
    does not verify carries its failures."""
    try:
        return list(_segments(image))
    except (struct.error, IndexError) as e:
        raise ValueError(f"unreadable OS image: {e}") from e


def _segments(image):
    header, len0, start1, len1 = struct.unpack_from(">IIII", image, 0)
    spans = [(header, len0), (start1, len1)]  # image 0 starts right after the header
    for start, length in spans:
        if start + length > len(image):
            raise ValueError(f"image {start:#x}+{length:#x} runs past the file ({len(image):#x})")
    for bank, (start, length) in enumerate(spans):
        img = image[start:start + length]
        count, = struct.unpack_from(">I", img, 0x10)
        for k in range(count):
            rec = 0x14 + 44 * k
            tag = img[rec:rec + 4].decode("latin-1")
            off, size, _load, want = struct.unpack_from(">IIII", img, rec + 4)
            fails = []
            if tag == "CODE":
                clen, want_c = struct.unpack_from(">II", img, rec + 20)
                packed = img[off:off + clen]
                if checksum(packed) != want_c:
                    fails.append(f"bank{bank} CODE compressed checksum")
                try:
                    data = lzo1x(packed)
                except (ValueError, IndexError) as e:
                    data, fails = b"", fails + [f"bank{bank} CODE: {e}"]
                if len(data) != size:
                    fails.append(f"bank{bank} CODE size {len(data):#x}, want {size:#x}")
            else:
                data = img[off:off + size]
            if checksum(data) != want:
                fails.append(f"bank{bank} {tag} checksum")
            yield f"bank{bank}_{tag}", data, fails


def load(path):
    """(segments, failures) for one installer; failures name what did not verify."""
    try:
        data = Path(path).read_bytes()
        segments = unpack(pe_resource(data, *OS_RESOURCE))
    except (ValueError, struct.error) as e:
        return [], [str(e)]
    return segments, [m for _, _, fs in segments for m in fs]


def main(args):
    if not args or (args[0] == "--check" and len(args) < 2):
        sys.exit(__doc__)
    if args[0] == "--check":
        bad = 0
        for f in args[1:]:
            _, fails = load(f)
            bad += bool(fails)
            print(("FAIL " if fails else "ok   ") + Path(f).name)
            for m in fails:
                print("       " + m)
        sys.exit(1 if bad else 0)
    segments, fails = load(args[0])
    if fails:
        sys.exit("refusing to write: " + "; ".join(fails))
    out = Path(args[1])
    out.mkdir(parents=True, exist_ok=True)
    for name, data, _ in segments:
        (out / f"{name}.bin").write_bytes(data)
        print(f"{name}.bin  {len(data):#x} bytes, checksum ok")


if __name__ == "__main__":
    main(sys.argv[1:])