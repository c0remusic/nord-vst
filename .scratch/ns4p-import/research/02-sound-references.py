"""Ticket 02: resolve every sound reference of a Nord Stage 4 factory backup (.ns4b).

Usage (files are untrusted data, run isolated, script outside the data dir):
    py -3 -I 02-sound-references.py <backup.ns4b> <dir with Program/, Piano Preset/, Synth Preset/ extracted>

The archive itself is only listed (zipfile namelist), never extracted by this script.
Bit positions follow nd-matrix-1 docs/specs/cbin-and-presets.md (MSB-first bit reader):
  program: piano section byte 0xE4 (tag 0x0C), synth section byte 0x177 (tag 0x1E)
  preset:  payload byte 0x30 (.ns4n tag 0x0C, .ns4y tag 0x1E)
  piano 0x0B layers at section bits 104 / 200, name hash at layer +28..+60
  synth 0x32 layers at section bits 248 / 656 / 1064, +8 is_osc_mode, sample hash at +26..+58
"""
import sys
import zipfile
from collections import Counter
from pathlib import Path, PurePosixPath

M = 0x5BD1E995
MASK = 0xFFFFFFFF


def murmur2(data: bytes, seed: int = 0, big_endian: bool = True, zero_to_one: bool = True) -> int:
    """MurmurHash2 (Appleby). nd-matrix-1 variant: h0 = len (seed 0), 4-byte chunks read big-endian."""
    h = (seed ^ len(data)) & MASK
    n4 = len(data) // 4 * 4
    for i in range(0, n4, 4):
        k = int.from_bytes(data[i:i + 4], "big" if big_endian else "little")
        k = (k * M) & MASK
        k ^= k >> 24
        k = (k * M) & MASK
        h = (h * M) & MASK
        h ^= k
    rem = data[n4:]
    if len(rem) == 3:
        h ^= rem[2] << 16
    if len(rem) >= 2:
        h ^= rem[1] << 8
    if rem:
        h ^= rem[0]
        h = (h * M) & MASK
    h ^= h >> 13
    h = (h * M) & MASK
    h ^= h >> 15
    if zero_to_one and h == 0:
        h = 1
    return h


def bits(buf: bytes, pos: int, n: int) -> int:
    v = 0
    for p in range(pos, pos + n):
        v = (v << 1) | ((buf[p >> 3] >> (7 - (p & 7))) & 1)
    return v


def refs_of(buf: bytes, piano_at, synth_at):
    """Yield (kind, layer, enabled_i, enabled_ii, is_osc, hash). piano_at/synth_at: byte offset or None."""
    if piano_at is not None:
        assert buf[piano_at] == 0x0C, "piano tag"
        s = piano_at * 8
        en_i, en_ii = bits(buf, s + 9, 2), bits(buf, s + 12, 2)  # [B:A]
        for i, base in enumerate((104, 200)):
            yield ("piano", "AB"[i], (en_i >> i) & 1, (en_ii >> i) & 1, None, bits(buf, s + base + 28, 32))
    if synth_at is not None:
        assert buf[synth_at] == 0x1E, "synth tag"
        s = synth_at * 8
        en_i, en_ii = bits(buf, s + 10, 3), bits(buf, s + 15, 3)  # [C:B:A]
        for i, base in enumerate((248, 656, 1064)):
            yield ("synth", "ABC"[i], (en_i >> i) & 1, (en_ii >> i) & 1,
                   bits(buf, s + base + 8, 1), bits(buf, s + base + 26, 32))


def main(ns4b: str, extracted: str):
    names = zipfile.ZipFile(ns4b).namelist()
    stems = {"piano": [PurePosixPath(n) for n in names if n.lower().endswith(".npno")],
             "synth": [PurePosixPath(n) for n in names if n.lower().endswith(".nsmp4")]}
    print({k: len(v) for k, v in stems.items()})
    nonascii = [str(p) for v in stems.values() for p in v if not p.stem.isascii()]
    print("non-ASCII stems:", nonascii)

    variants = {
        "rule: BE murmur2, seed 0 (h0=len), exact stem UTF-8": lambda p: murmur2(p.stem.encode()),
        "bad: little-endian chunks (stock MurmurHash2)": lambda p: murmur2(p.stem.encode(), big_endian=False),
        "bad: seed 0x9747B28C": lambda p: murmur2(p.stem.encode(), seed=0x9747B28C),
        "bad: file name with extension": lambda p: murmur2(p.name.encode()),
        "bad: stem uppercased": lambda p: murmur2(p.stem.upper().encode()),
        "bad: stem lowercased": lambda p: murmur2(p.stem.lower().encode()),
        "bad: double spaces collapsed": lambda p: murmur2(" ".join(p.stem.split()).encode()),
        "bad: path inside archive, no extension": lambda p: murmur2(str(p.with_suffix("")).encode()),
    }
    tables = {}
    for vname, f in variants.items():
        tab = {}
        for kind, lst in stems.items():
            t = {}
            for p in lst:
                t.setdefault(f(p), []).append(str(p))
            tab[kind] = t
        tables[vname] = tab
    rule = tables[next(iter(variants))]
    for kind, t in rule.items():
        coll = {h: v for h, v in t.items() if len(v) > 1}
        print(f"{kind}: {len(t)} distinct hashes for {len(stems[kind])} stems, collisions: {coll}")

    root = Path(extracted)
    files = ([("program", p, 0xE4, 0x177) for p in sorted((root / "Program").rglob("*.ns4p"))]
             + [("piano preset", p, 0x30, None) for p in sorted((root / "Piano Preset").rglob("*.ns4n"))]
             + [("synth preset", p, None, 0x30) for p in sorted((root / "Synth Preset").rglob("*.ns4y"))])
    print("files:", Counter(f[0] for f in files))

    refs = []  # (source kind, file, kind, layer, en_i, en_ii, is_osc, hash)
    for src, p, pa, sa in files:
        buf = p.read_bytes()
        for r in refs_of(buf, pa, sa):
            refs.append((src, p.relative_to(root).as_posix()) + r)

    def outcome(r, tab):
        kind, is_osc, h = r[2], r[6], r[7]
        if h == 0:
            return "hash 0"
        if kind == "synth" and is_osc:
            return "osc mode"  # an oscillator layer plays no sample
        return "resolves" if h in tab[kind] else "unresolved"

    print()
    print("== Rule ==")
    c = Counter((r[0], r[2], outcome(r, rule)) for r in refs)
    for k in sorted(c):
        print(k, c[k])
    c2 = Counter((r[2], outcome(r, rule), "on" if (r[4] or r[5]) else "off") for r in refs)
    print("by layer enabled in scene I or II:")
    for k in sorted(c2):
        print(" ", k, c2[k])
    osc = [r for r in refs if r[2] == "synth" and r[6]]
    print("osc-mode layers:", len(osc), "hash 0:", sum(1 for r in osc if r[7] == 0),
          "stale hash that resolves:", sum(1 for r in osc if r[7] and r[7] in rule["synth"]),
          "stale hash that does not:", sum(1 for r in osc if r[7] and r[7] not in rule["synth"]))
    zero_sample = [r for r in refs if r[7] == 0 and not (r[2] == "synth" and r[6])]
    print("sample-or-piano layers with hash 0:", Counter((r[0], r[2], "on" if (r[4] or r[5]) else "off") for r in zero_sample))
    unresolved = [r for r in refs if outcome(r, rule) == "unresolved"]
    print("unresolved refs:", len(unresolved))
    for r in unresolved[:40]:
        print("  ", r[0], r[1], r[2], r[3], "en", r[4], r[5], "osc", r[6], f"{r[7]:08x}")
    uh = Counter((r[2], r[7]) for r in unresolved)
    print("distinct unresolved hashes:", len(uh), [(k, f"{h:08x}", n) for (k, h), n in uh.most_common(20)])

    used = {k: set() for k in stems}
    for r in refs:
        if outcome(r, rule) == "resolves":
            used[r[2]].update(rule[r[2]][r[7]])
    for k in stems:
        print(f"{k}: {len(used[k])}/{len(stems[k])} archive sounds referenced")

    print()
    print("== Known-bad variants: non-zero refs that resolve (synth osc-mode layers excluded) ==")
    live = [r for r in refs if r[7] and not (r[2] == "synth" and r[6])]
    for vname, tab in tables.items():
        n = sum(1 for r in live if r[7] in tab[r[2]])
        print(f"{n:5d}/{len(live)}  {vname}")
    print("chance hit rate per ref ~", f"{max(len(v) for v in stems.values()) / 2**32:.1e}")

    print()
    print("Astoria Grand Lrg 6.1 ->", f"{murmur2(b'Astoria Grand Lrg 6.1'):08x}", "(nd-matrix-1 test: 444ebb81)")
    print("Ac Guitar Finger_ST Mart 4.1 ->", f"{murmur2(b'Ac Guitar Finger_ST Mart 4.1'):08x}", "(test: a281b28c)")


def stale(ns4b: str, extracted: str, other_zips: list):
    """Osc-mode synth layers keep a sample hash. Look the ones absent from the backup up in other sample zips."""
    inb = {murmur2(PurePosixPath(n).stem.encode()) for n in zipfile.ZipFile(ns4b).namelist() if n.lower().endswith(".nsmp4")}
    ext = {}
    for z in other_zips:
        for n in zipfile.ZipFile(z).namelist():
            if n.lower().endswith(".nsmp4"):
                ext.setdefault(murmur2(PurePosixPath(n).stem.encode()), (Path(z).name, PurePosixPath(n).name))
    root = Path(extracted)
    miss = Counter()
    for sub, pat, off in [("Program", "*.ns4p", 0x177), ("Synth Preset", "*.ns4y", 0x30)]:
        for p in sorted((root / sub).rglob(pat)):
            for t in refs_of(p.read_bytes(), None, off):
                if t[4] and t[5] not in inb:
                    miss[t[5]] += 1
    print()
    print("== Stale hashes on osc-mode layers, absent from the backup ==")
    print("refs:", sum(miss.values()), "distinct:", len(miss), "found in other zips:", sum(n for h, n in miss.items() if h in ext))
    for h, n in miss.most_common():
        print(f"  {h:08x} x{n}", ext.get(h))


if __name__ == "__main__":
    main(sys.argv[1], sys.argv[2])
    if len(sys.argv) > 3:
        stale(sys.argv[1], sys.argv[2], sys.argv[3:])
