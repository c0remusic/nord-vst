"""Restore `content/reference/` from its manifest, and report what drifted.

The photographs are the ground truth every number in `tools/blender/` derives
from, and until now nothing in the repository guaranteed they survive: they live
under the ignored `content/` tree, fetched by hand across a dozen sessions from
a host that can rename or drop a file whenever it likes. Meanwhile 30 MB of
iteration renders *were* tracked — renders that one command regenerates.

That was backwards. The renders are outputs; the references are inputs, and an
input that only exists on one machine is not an input, it is a memory.

What is committed is the manifest rather than the images. It carries provenance,
which a directory of JPEGs does not, and it keeps Nord's own photographs out of
the history — the map records that the borrowed material is usable only because
this is personal and never distributed, and a manifest keeps that true if a
remote is ever added.

    python tools/fetch_references.py            # fetch what is missing
    python tools/fetch_references.py --verify   # check digests, fetch nothing

A digest mismatch is not automatically wrong: Nord re-encodes its renditions. It
means the file measured is not the file the numbers were taken from, which is
worth knowing before trusting a comparison.
"""

import argparse
import hashlib
import json
import sys
import urllib.error
import urllib.request
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
MANIFEST = ROOT / 'content' / 'reference-manifest.json'
REFERENCE = ROOT / 'content' / 'reference'


def digest(data):
    return hashlib.sha256(data).hexdigest()[:16]


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--verify', action='store_true',
                        help='check what is present, fetch nothing')
    args = parser.parse_args()

    manifest = json.loads(MANIFEST.read_text(encoding='utf-8'))
    REFERENCE.mkdir(parents=True, exist_ok=True)

    missing, drifted, ok, failed = [], [], 0, []

    for entry in manifest['files']:
        target = REFERENCE / entry['file']

        if target.exists():
            if digest(target.read_bytes()) == entry['sha256_16']:
                ok += 1
            else:
                drifted.append(entry['file'])
            continue

        if args.verify:
            missing.append(entry['file'])
            continue

        try:
            with urllib.request.urlopen(entry['url'], timeout=30) as response:
                data = response.read()
        except (urllib.error.URLError, TimeoutError) as exc:
            failed.append((entry['file'], str(exc)))
            continue

        target.write_bytes(data)
        if digest(data) == entry['sha256_16']:
            ok += 1
        else:
            drifted.append(entry['file'])

    print(f'{ok} of {manifest["count"]} match the manifest')

    for name in drifted:
        print(f'  drifted  {name}   — re-encoded upstream, or a different file')
    for name in missing:
        print(f'  missing  {name}')
    for name, why in failed:
        print(f'  failed   {name}   {why}')

    # Fail loudly rather than leaving a half set that later measurements would
    # quietly average over.
    return 1 if (failed or missing) else 0


if __name__ == '__main__':
    sys.exit(main())
