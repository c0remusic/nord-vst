"""Unpack a Nord Stage 4 sound bundle (.ns4pbundle) into the plugin's content folder.

A bundle is a plain ZIP, every entry stored (method 0), read on the 12 bundles of
the Nord Stage 4 Sound Library and two downloads (2026-12-09). Its layout is the
same in all of them:

    Program/Bank X/<name>.ns4p     the programs
    Piano/<category>/<name>.npno   the pianos they use
    Samp Lib/<category>/<name>.nsmp4
    meta.xml                       <file name=... depCnt=N dep0=... dep1=.../> per program

The plugin lists programs from its patch folder, and finds pianos in content/piano
and samples in content/samples (flat, by file name: a program names its sample by
the hash of its stem). So the programs go to <patch folder>/<bundle name>/Bank X/,
and the pianos and samples to the flat content folders, never over a file of that
name already there (one of another size is named KEPT).

Every dependency meta.xml lists must be in the bundle or already in content;
one that is in neither is reported and the exit code is 1.

Usage:
    python ns4pbundle_extract.py <bundle.ns4pbundle> [content dir] [patch folder]

The patch folder defaults to the plugin's, Nord VST in the Windows Documents folder
(the known folder, as JUCE resolves it, so a OneDrive redirection is followed). The
tests read a frozen fixture, content/programs: pass that as the patch folder to add
a bundle to it.
"""

import pathlib
import shutil
import sys
import xml.etree.ElementTree as ET
import zipfile

ROUTES = {'.ns4p': None, '.npno': 'piano', '.nsmp4': 'samples', '.nsmp3': 'samples', '.nsmp': 'samples'}


def documents() -> pathlib.Path:
    """The Documents folder JUCE's userDocumentsDirectory gives: SHGetSpecialFolderPath, CSIDL_PERSONAL."""
    if sys.platform != 'win32':
        return pathlib.Path.home() / 'Documents'
    import ctypes
    buf = ctypes.create_unicode_buffer(260)
    ctypes.windll.shell32.SHGetFolderPathW(None, 5, None, 0, buf)  # 5 = CSIDL_PERSONAL
    return pathlib.Path(buf.value)


def target(content: pathlib.Path, patches: pathlib.Path, bundle: str, entry: str) -> pathlib.Path | None:
    path = pathlib.PurePosixPath(entry)
    suffix = path.suffix.lower()
    if suffix not in ROUTES or '..' in path.parts or path.is_absolute():
        return None
    if suffix == '.ns4p':
        return patches / bundle / pathlib.Path(*path.parts[1:])  # drop "Program/"
    return content / ROUTES[suffix] / path.name


def extract(bundle_path: pathlib.Path, content: pathlib.Path, patches: pathlib.Path) -> int:
    bundle = bundle_path.stem
    written = skipped = 0
    with zipfile.ZipFile(bundle_path) as z:
        names = set(z.namelist())
        for info in z.infolist():
            out = target(content, patches, bundle, info.filename)
            if out is None:
                continue
            if out.exists():
                # never overwritten: a bundle can carry another build of a sound content already holds
                # (Ballad EP2  Sml 5.2.npno, 18 bytes longer in a Signature bank, other velocity bytes)
                if out.stat().st_size != info.file_size:
                    print(f'  KEPT {out.name}: content holds another build than the bundle\'s')
                skipped += 1
                continue
            out.parent.mkdir(parents=True, exist_ok=True)
            with z.open(info) as src, open(out, 'wb') as dst:
                shutil.copyfileobj(src, dst, 1 << 20)
            written += 1
        missing = []
        if 'meta.xml' in names:
            for f in ET.fromstring(z.read('meta.xml')).iter('file'):
                for i in range(int(f.get('depCnt', '0'))):
                    dep = f.get(f'dep{i}')
                    out = target(content, patches, bundle, dep)
                    if dep not in names and (out is None or not out.exists()):
                        missing.append((f.get('name'), dep))
    print(f'{bundle_path.name}: {written} written, {skipped} already there')
    for program, dep in missing:
        print(f'  MISSING {dep} (used by {program})')
    return 1 if missing else 0


if __name__ == '__main__':
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    root = pathlib.Path(__file__).resolve().parent.parent
    content = pathlib.Path(sys.argv[2]) if len(sys.argv) > 2 else root / 'content'
    patches = pathlib.Path(sys.argv[3]) if len(sys.argv) > 3 else documents() / 'Nord VST'
    sys.exit(extract(pathlib.Path(sys.argv[1]), content, patches))
