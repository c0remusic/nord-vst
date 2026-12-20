"""Read a Nord Stage 4 program (.ns4p) or section preset (.ns4n piano, .ns4y synth) on the firmware
layout (tools/ns4_layout.json).

The format (.scratch/ns4p-import/research/01-field-layout.md, VERIFIED there on 1 728 files):
a 44-byte CBIN header, the body format version as a u32 BE at 0x2C, then 24 blocks, each a
length byte and that many bytes of MSB-first bit fields. The header holds the same version as a
u32 LE at 0x14 and the CRC-32 (zlib) of 0x2C..EOF as a u32 LE at 0x18. A field is addressed as
block + bit, from the first payload bit after the block's length byte.

Versions 3.04 to 3.13 are read and converted to 3.13 (ns4p-import ticket 03):
- the Amp Sim/EQ type: below 3.13 it is in a legacy 4-bit field (FX block bits 401..404),
  `ampTypeNew` follows from it by LEGACY_AMP (research 01 s4, 2 exceptions in 3 264 RevK blocks);
- VIBRATO's DLY TIME (`vibDly`): every Rev H (3.09) layer stores raw 0; it reads 7, the
  firmware's default and what RevK's DLY layers hold (analog-port ticket 15, decision 6). Only
  3.09: raw 0 is a legal value (1) in 3.13, and no other version is in a corpus here. Not presets:
  Nord's own RevK conversion of the synth presets kept raw 0, on all 72 layers in DLY mode.
The converted bytes are the model, not a file: the header (version, CRC) is left as read.

A preset is one whole section: the program's 5 piano blocks or 10 synth blocks, in the same chain
(KINDS), every layer of the section in them. It is read into a program whose other blocks are zero,
so the same fields apply, and the amp conversion below its current version. Which of its
layers a load onto a single layer takes is source_layer() (docs/references.md, "Section presets").

    py -3 tools/ns4_decode.py check ROOT          every .ns4p, .ns4n, .ns4y under ROOT, and known-bad inputs
    py -3 tools/ns4_decode.py golden ROOT OUT     one line per program: its fields' digest
    py -3 tools/ns4_decode.py presets CONTENT OUT the same of CONTENT/ns4n and ns4y, with the source layer
    py -3 tools/ns4_decode.py dump FILE [PREFIX]  the fields, converted (PREFIX: e.g. synthA)

"""
import json
import os
import struct
import sys
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))
LAYOUT = json.load(open(os.path.join(HERE, 'ns4_layout.json')))
BLOCKS = LAYOUT['blocks']
FIELDS = LAYOUT['fields']
BY_KEY = {f['key']: f for f in FIELDS}

VERSION_LE, CRC = 0x14, 0x18        # header words: the version again, the CRC-32 of BODY..EOF
RESERVED = 0x1C                     # zero up to BODY
BODY = 0x2C                         # the version word, then the block chain
CHAIN = 0x30
VERSIONS = range(304, 314)      # 3.04 .. 3.13
LEGACY_AMP_BIT, LEGACY_AMP_WIDTH = 401, 4
LEGACY_AMP = {1: 0, 2: 1, 3: 2, 4: 3, 5: 4, 6: 5, 7: 6, 8: 7, 10: 8, 12: 9}
VIB_DLY_VERSION, VIB_DLY_DEFAULT = 309, 7

# What a tag's file holds: the kind's name, its first block and how many, and the versions read, the last
# the current one. A preset's two are the Rev H and RevK factories', beside programs of 3.09 and 3.13
# (research 01 s1); ASSUMED that no other exists.
_first = {b['key']: i for i, b in enumerate(BLOCKS)}
KINDS = {
    b'ns4p': ('program', 0, len(BLOCKS), VERSIONS),
    b'ns4n': ('piano preset', _first['piano'], 5, range(202, 204)),
    b'ns4y': ('synth preset', _first['synth'], 10, range(207, 209)),
}
EXTENSIONS = tuple('.' + tag.decode() for tag in KINDS)

# The snapshot's block offsets are the chain's lengths summed: one truth for _start and validate.
_at = CHAIN - BODY
for _b in BLOCKS:
    assert _b['offset'] == _at, _b['key']
    _at += 1 + _b['length']


def _start(block, bit):
    return (BODY + BLOCKS[block]['offset'] + 1) * 8 + bit


def _bits(data, start, width):
    end = start + width
    word = int.from_bytes(data[start >> 3:(end + 7) >> 3], 'big')
    return (word >> (-end % 8)) & ((1 << width) - 1)


def _put(data, start, width, value):
    for i in range(width):
        b = start + i
        bit = (value >> (width - 1 - i)) & 1
        data[b >> 3] = (data[b >> 3] & ~(1 << (7 - (b & 7)))) | (bit << (7 - (b & 7)))


def decode(field, raw):
    """A field's value from its raw bits (the layout's encodings)."""
    if field['enc'] == 'offset':
        return raw + field['min']
    if field['enc'] in ('twos', 'raw') and raw >= 1 << (field['width'] - 1):
        return raw - (1 << field['width'])
    return raw


def encode(field, value):
    if field['enc'] == 'offset':
        return value - field['min']
    return value & ((1 << field['width']) - 1)


class Program:
    """A program's bytes, checked, and converted to 3.13; a preset's, its section's blocks at the
    program's place and the others zero."""

    def __init__(self, data):
        problem = validate(data)
        if problem:
            raise ValueError(problem)
        self.kind, first, count, versions = KINDS[bytes(data[8:12])]
        self.version, self.current = version_of(data), versions[-1]
        self.data = bytearray(_at + BODY)
        self.data[:CHAIN] = data[:CHAIN]
        start = BODY + BLOCKS[first]['offset']
        self.data[start:start + len(data) - CHAIN] = data[CHAIN:]
        self.converted = convert(self)

    def raw(self, key):
        f = BY_KEY[key]
        return _bits(self.data, _start(f['block'], f['bit']), f['width'])

    def get(self, key):
        return decode(BY_KEY[key], self.raw(key))

    def set(self, key, value):
        f = BY_KEY[key]
        _put(self.data, _start(f['block'], f['bit']), f['width'], encode(f, value))


def source_layer(program):
    """The layer (0 A, 1 B, 2 C) of a preset that a single-layer load takes: the first its enables
    of scene I light, A when they light none (the firmware's 0xC00FFFE4)."""
    enables = program.get({'piano preset': 'piano.layerEnablePno_I', 'synth preset': 'synth.layerEnableSyn_I'}[program.kind])
    return next((layer for layer in range(3) if enables >> layer & 1), 0)


def version_of(data):
    return struct.unpack_from('>I', data, BODY)[0]


def validate(data):
    """None for a program or preset this reader takes, else why not."""
    if len(data) < CHAIN or data[:4] != b'CBIN':
        return 'not a CBIN file'
    if struct.unpack_from('<I', data, 4)[0] != 1 or bytes(data[8:12]) not in KINDS:
        return 'not a Stage 4 program or preset'
    kind, first, count, versions = KINDS[bytes(data[8:12])]
    if any(data[RESERVED:BODY]):
        return 'header reserved bytes not zero'
    version = version_of(data)
    if struct.unpack_from('<I', data, VERSION_LE)[0] != version:
        return 'header and body versions differ'
    if version not in versions:
        return f'{kind} version {version} not read'
    if zlib.crc32(bytes(data[BODY:])) != struct.unpack_from('<I', data, CRC)[0]:
        return 'CRC mismatch'
    p = CHAIN
    for b in BLOCKS[first:first + count]:
        if p >= len(data) or data[p] != b['length']:
            return f'block chain broken at {b["key"]}'
        p += 1 + data[p]
    if p != len(data):
        return 'block chain does not end at EOF'
    return None


def convert(program):
    """Converts a program or preset below its current version in place; returns the conversions made."""
    done = []
    if program.version >= program.current:
        return done
    for b, block in enumerate(BLOCKS):
        if not block['key'].endswith('Fx'):
            continue
        legacy = _bits(program.data, _start(b, LEGACY_AMP_BIT), LEGACY_AMP_WIDTH)
        key = block['key'] + '.ampTypeNew'
        if legacy and program.raw(key) == 0:
            if legacy not in LEGACY_AMP:
                done.append(f'{key} unmapped (legacy code {legacy})')
                continue
            program.set(key, LEGACY_AMP[legacy])
            done.append(key)
    if program.version != VIB_DLY_VERSION:
        return done
    for layer in 'ABC':
        key = f'synth{layer}.vibDly'
        if program.raw(key) == 0:
            program.set(key, VIB_DLY_DEFAULT)
            done.append(key)
    return done


def digest(program):
    """FNV-1a 64 of every field's value in layout order, each as an int32 LE."""
    h = 0xcbf29ce484222325
    for f in FIELDS:
        for byte in struct.pack('<i', program.get(f['key'])):
            h = ((h ^ byte) * 0x100000001b3) & 0xFFFFFFFFFFFFFFFF
    return h


def programs(root, extensions=('.ns4p',)):
    found = []
    for d, _, names in os.walk(root):
        found += [os.path.join(d, n) for n in names if n.lower().endswith(extensions)]
    return sorted(found, key=lambda p: os.path.relpath(p, root).replace(os.sep, '/'))


def _resealed(data):
    """The CRC recomputed, so a chain fault is the chain check's to catch, not the CRC's."""
    data = bytearray(data)
    struct.pack_into('<I', data, CRC, zlib.crc32(bytes(data[BODY:])))
    return data


def check(root):
    files = programs(root, EXTENSIONS)
    bad = []
    versions = {}
    for path in files:
        data = open(path, 'rb').read()
        problem = validate(data)
        if problem:
            bad.append((path, problem))
            continue
        version = version_of(data)
        versions[version] = versions.get(version, 0) + 1
        # known-bad inputs, each of which must be refused
        flipped = bytearray(data)
        flipped[CHAIN + 10] ^= 0x01
        longer = bytearray(data)
        longer[CHAIN] += 1
        other = bytearray(data)
        other[8:12] = b'ns4y' if data[8:12] != b'ns4y' else b'ns4n'
        cases = {'a payload bit flipped': flipped,
                 "another kind's tag": other,
                 'the first block length + 1': _resealed(longer),
                 'truncated by a byte': _resealed(data[:-1]),
                 'padded by a byte': _resealed(data + b'\0')}
        for what, case in cases.items():
            if validate(case) is None:
                bad.append((path, f'known-bad input accepted: {what}'))
    print(f'{len(files)} files, versions {dict(sorted(versions.items()))}, '
          f'5 known-bad inputs each, {len(bad)} failures')
    for path, why in bad[:20]:
        print(f'  {os.path.relpath(path, root)}: {why}')
    return 0 if files and not bad else 1


def read_all(root, extensions):
    """Every program under root as (path, Program); None, the refusals printed, if one is refused."""
    read, bad = [], []
    for path in programs(root, extensions):
        try:
            read.append((path, Program(open(path, 'rb').read())))
        except ValueError as e:
            bad.append(f'{os.path.relpath(path, root)}: {e}')
    if bad:
        print('\n'.join(bad))
        return None
    return read


def golden(root, out, command='golden', folders=('',), extensions=('.ns4p',)):
    """One line per file of root's folders: its version, a preset's source layer, its fields' digest."""
    read = []
    for folder in folders:
        found = read_all(os.path.join(root, folder), extensions)
        if found is None:
            return 1
        read += found
    layer = 'source layer\t' if command == 'presets' else ''
    with open(out, 'w', encoding='utf-8', newline='\n') as f:
        f.write(f'# GENERATED by tools/ns4_decode.py {command} {os.path.basename(os.path.normpath(root))}\n')
        f.write(f'# path\tversion\t{layer}digest of the converted fields (FNV-1a 64)\n')
        for path, p in read:
            rel = os.path.relpath(path, root).replace(os.sep, '/')
            source = '' if p.kind == 'program' else 'ABC'[source_layer(p)] + '\t'
            f.write(f'{rel}\t{p.version}\t{source}{digest(p):016x}\n')
    return 0


def dump(path, prefix=''):
    p = Program(open(path, 'rb').read())
    print(f'version {p.version}, converted: {", ".join(p.converted) or "nothing"}')
    for f in FIELDS:
        if not prefix or f['key'].startswith(prefix + '.'):
            print(f'{f["key"]:44} {p.get(f["key"])}')
    return 0


if __name__ == '__main__':
    cmd = sys.argv[1] if len(sys.argv) > 1 else ''
    if cmd == 'check' and len(sys.argv) == 3:
        sys.exit(check(sys.argv[2]))
    if cmd == 'golden' and len(sys.argv) == 4:
        sys.exit(golden(sys.argv[2], sys.argv[3]))
    if cmd == 'presets' and len(sys.argv) == 4:
        sys.exit(golden(sys.argv[2], sys.argv[3], cmd, ('ns4n', 'ns4y'), ('.ns4n', '.ns4y')))
    if cmd == 'dump' and len(sys.argv) in (3, 4):
        sys.exit(dump(sys.argv[2], sys.argv[3] if len(sys.argv) == 4 else ''))
    print(__doc__)
    sys.exit(2)
