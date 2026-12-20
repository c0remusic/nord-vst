"""PostToolUse hook on Edit|Write: a constant typed twice must hold one value.

CLAUDE.md, Méthode: "Une constante partagée ne se retape pas." Until each pair
is emitted from one side, `twin_constants.json` names every place where a C++
constant and a Python tool's constant mean the same thing (a sprite's solid
alpha, a codec's page size). After an edit to a file of a pair, both sides are
read and compared; a mismatch exits 2, which shows stderr to Claude.

    python .claude/hooks/check_twins.py --all   # every pair, exit 1 on mismatch

A side that can no longer be found is reported too: a rename must carry the
registry with it, or the pair stops being checked without anyone noticing.
"""
import json
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
REGISTRY = Path(__file__).with_name('twin_constants.json')


def value(path: Path, name: str):
    pattern = re.compile(rf'(?<![\w.]){re.escape(name)}\s*=\s*(-?(?:0[xX][0-9a-fA-F_]+|[0-9][0-9_]*\.?[0-9_]*(?:[eE]-?[0-9]+)?))[fF]?\b')
    try:
        match = pattern.search(path.read_text(encoding='utf-8', errors='replace'))
    except OSError:
        return None
    if not match:
        return None
    text = match.group(1).replace('_', '')
    return float(int(text, 16)) if text.lower().lstrip('-').startswith('0x') else float(text)


def problems(pairs) -> list[str]:
    found = []
    for pair in pairs:
        read = [(f, n, value(ROOT / f, n)) for f, n in pair['sides']]
        missing = [f'{f}: {n}' for f, n, v in read if v is None]
        if missing:
            found.append(f"{pair['what']}: cannot find {', '.join(missing)}")
        elif len({v for _, _, v in read}) > 1:
            shown = ', '.join(f'{f} {n} = {v:g}' for f, n, v in read)
            found.append(f"{pair['what']}: {shown}")
    return found


def main() -> int:
    pairs = json.loads(REGISTRY.read_text(encoding='utf-8'))
    if sys.argv[1:] == ['--all']:
        found = problems(pairs)
        print('\n'.join(found) if found else f'{len(pairs)} pairs agree')
        return 1 if found else 0
    try:
        call = json.load(sys.stdin)
    except ValueError:
        return 0
    raw = (call.get('tool_input') or {}).get('file_path')
    if not raw:
        return 0
    edited = Path(str(raw).replace('\\', '/')).as_posix()
    touched = [p for p in pairs if any(edited.endswith(f) for f, _ in p['sides'])]
    found = problems(touched)
    if found:
        print('Twin constants disagree (.claude/hooks/twin_constants.json). '
              'Change both sides, or emit one from the other:\n  ' + '\n  '.join(found), file=sys.stderr)
        return 2
    return 0


if __name__ == '__main__':
    sys.exit(main())
