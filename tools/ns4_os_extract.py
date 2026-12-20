"""Extract the Nord Stage 4 bank0_CODE image the WAVE bank reads its 46 tables from.

The plugin never ships the WAVE tables: they are firmware rodata (a registry of 28-byte records
at 0xC02FD4B0, nd-matrix-1 docs/research/synth-stage-models-13.md s2). This tool takes the user's
own official OS update and writes the raw bank0_CODE image to content/firmware/ns4_bank0_CODE.bin
(content/ is gitignored); source/synth/wave_bank.h builds the tables from it at prepare time.

Port of nd-matrix-1's os_update extraction (crates/nord-core/src/os_update/mod.rs, rev 88cceab):
the input is the firmware container itself, the updater .exe (the container found by a header
scan: u32 BE 0x20, image 0 size >= 0x40, image 1 at 0x20 + image 0 size, image 1 size > 0), or a
.zip holding one of them (nested at most once). The .dmg is not ported (the user's files are .exe
and .zip). The container is then cut by tools/ns4_os_unpack.py, which verifies every segment's
checksum and the CODE size after decompression, as nd-matrix-1's
FirmwareContainer::extract_segment(0, "CODE") reads it.

The update file is read as bytes only; nothing in it is executed or written out but the image.

Verified on the image: the size the container declares, the 46 WAVE records' layout (8, 512 row
words, rows_end = rows + 0x800, the table inside the image) and their names, which are
nd-matrix-1's docs/research/data/synth-wave-registry.csv (wave id order, Second = 0 ..
TubBells = 45).

Usage (py -3.13 -I):
    ns4_os_extract.py <Update Nord Stage 4 OS vX.YY.zip|.exe> [out.bin]
    ns4_os_extract.py --check [image.bin]      verify an extracted image; exit 1 on failure
The default out / image is content/firmware/ns4_bank0_CODE.bin.
"""

import io
import struct
import sys
import zipfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))  # -I leaves the script's own dir out
import ns4_os_unpack  # noqa: E402

DEFAULT_OUT = Path(__file__).resolve().parent.parent / "content" / "firmware" / "ns4_bank0_CODE.bin"
MAX_INPUT = 512 << 20  # os_update MAX_INPUT
HEADER = 0x20
MAX_DEPTH = 2  # zip -> exe

LOAD_BASE = 0xC0000000
REGISTRY = 0xC02FD4B0
RECORD_BYTES = 28
ROWS_WORDS = 0x200
WAVE_NAMES = [
    "Second", "Third", "JimmySmith", "Blues", "Gospel", "Church", "Squabble", "FullOrgan",
    "FullOrganPlus", "Principal", "Flute1", "Flute2", "Clarinet1", "Clarinet2", "AltoSax",
    "TenorSax", "2nd-spectra", "3rd-spectra", "4th-spectra", "5th-spectra", "6th-spectra",
    "7th-spectra", "8th-spectra", "SawRandom", "SawBright", "SqrBright", "SawNoFund", "EPiano1",
    "EPiano2", "EPiano3", "DX1", "DX2", "FullTines", "AcPiano", "Ice1", "Ice2", "Clav1", "Clav2",
    "Clav3", "Triplets", "Bell", "Bar1", "Bar2", "Tines", "Marimba", "TubBells",
]

NOT_AN_UPDATE = "this is not a Nord OS update: expected 'Update Nord Stage 4 OS vX.YY' as .exe or .zip"


def container_len_at(b, at=0):
    """Length of a well-formed container starting at b[at], or None (os_update container_len_at)."""
    if len(b) < at + 0x34:
        return None
    head, i0, i1_at, i1 = struct.unpack_from(">IIII", b, at)
    if head != HEADER or i0 < 0x40 or i1 == 0 or i1_at != HEADER + i0:
        return None
    total = HEADER + i0 + i1
    if at + total > len(b):
        return None
    segments, = struct.unpack_from(">I", b, at + 0x30)
    return total if segments > 0 else None


def find_container(b):
    """The container anywhere in b (PE resource data): os_update find_container."""
    at = b.find(b"\0\0\0\x20")
    while at >= 0:
        n = container_len_at(b, at)
        if n:
            return b[at:at + n]
        at = b.find(b"\0\0\0\x20", at + 1)
    return None


def extract(data, depth=0):
    """The firmware container in `data`: os_update extract (no .dmg)."""
    n = container_len_at(data)
    if n:
        return data[:n]
    if data[:4] == b"PK\x03\x04":
        if depth >= MAX_DEPTH:
            raise ValueError("zip nested too deeply")
        last = "the zip holds no Nord OS update"
        with zipfile.ZipFile(io.BytesIO(data)) as z:
            for info in z.infolist():
                if info.file_size > MAX_INPUT:
                    continue
                try:
                    return extract(z.read(info), depth + 1)
                except ValueError as e:
                    last = f"{info.filename}: {e}"
        raise ValueError(last)
    if data[:2] == b"MZ":
        c = find_container(data)
        if c is None:
            raise ValueError("this program holds no Nord Stage 4 firmware (wrong updater?)")
        return c
    raise ValueError(NOT_AN_UPDATE)


def bank0_code(path):
    """The verified bank0_CODE image of an update file, or ValueError naming what failed."""
    path = Path(path)
    if path.stat().st_size > MAX_INPUT:
        raise ValueError(f"{path}: too big to be a Nord OS update")
    container = extract(path.read_bytes())
    code = None
    for name, data, fails in ns4_os_unpack.unpack(container):
        if fails:
            raise ValueError("; ".join(fails))
        if name == "bank0_CODE":
            code = bytes(data)
    if code is None:
        raise ValueError("the container has no bank 0 CODE segment")
    return code


def word(code, addr):
    off = addr - LOAD_BASE
    if off < 0 or off + 4 > len(code):
        raise ValueError(f"address {addr:#x} outside the image")
    return struct.unpack_from("<I", code, off)[0]


def cstr(code, addr):
    off = addr - LOAD_BASE
    end = code.index(b"\0", off, off + 64)
    return code[off:end].decode("latin-1")


def check_registry(code):
    """[] when the 46 WAVE records read as fw_wave_tables.rs build() expects, else the faults."""
    faults = []
    for k, want in enumerate(WAVE_NAMES):
        rec = REGISTRY + RECORD_BYTES * k
        try:
            name, end, eight, rows, n, data, count = (word(code, rec + 4 * j) for j in range(7))
            got = cstr(code, name)
            if eight != 8 or n != ROWS_WORDS or end != rows + 4 * ROWS_WORDS:
                faults.append(f"record {k}: foreign layout")
            if got != want:
                faults.append(f"record {k}: name {got!r}, want {want!r}")
            word(code, end - 4)
            if data - LOAD_BASE + 2 * (count + 1) > len(code):
                faults.append(f"record {k}: table beyond the image")
        except ValueError as e:
            faults.append(f"record {k}: {e}")
    return faults


def main(args):
    if not args or args[0] in ("-h", "--help"):
        sys.exit(__doc__)
    if args[0] == "--check":
        path = Path(args[1]) if len(args) > 1 else DEFAULT_OUT
        if not path.exists():
            sys.exit(f"FAIL {path}: absent (run ns4_os_extract.py on the OS update first)")
        faults = check_registry(path.read_bytes())
        for m in faults:
            print("  " + m)
        print(("FAIL " if faults else "ok   ") + f"{path}: {len(WAVE_NAMES)} WAVE records")
        sys.exit(1 if faults else 0)
    out = Path(args[1]) if len(args) > 1 else DEFAULT_OUT
    try:
        code = bank0_code(args[0])
    except (ValueError, OSError, zipfile.BadZipFile) as e:
        sys.exit(f"refusing to write: {e}")
    faults = check_registry(code)
    if faults:
        more = f"; and {len(faults) - 3} more" if len(faults) > 3 else ""
        sys.exit("refusing to write, unsupported Nord OS version, WAVE registry not found: "
                 + "; ".join(faults[:3]) + more)
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_bytes(code)
    print(f"{out}: bank0_CODE {len(code):#x} bytes, checksums ok, {len(WAVE_NAMES)} WAVE records ok")


if __name__ == "__main__":
    main(sys.argv[1:])
