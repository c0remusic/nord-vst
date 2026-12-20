"""Fail when the generated panel header no longer matches its table.

Wired as a PostToolUse hook. `tools/emit_layout.py --check` already knows how
to answer this; nothing was running it, so the answer only appeared when a
person remembered to ask.

One table feeds four consumers — the punch list Blender cuts, the mockup PNG,
the clickable HTML and the plugin's own header. Three of them are regenerated
in the same breath as the table. The header is the one that can be left behind,
and a header that disagrees with the table puts the plugin's controls somewhere
the drawing does not, which reads as a rendering bug rather than a stale build.

`--check` regenerates the header text from the table and compares content, not
timestamps, so a hand edit is caught as surely as a missed regeneration.
Both outcomes were exercised before this hook was trusted: it returns 2 against
a desynchronised header and 0 against a matching one.

Only fires for edits to the files upstream of the header. Anything else exits 0
without running the check, so the hook costs nothing on unrelated work.
"""

import json
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]

# Editing any of these can make source/plugin/PanelLayout.h stale.
WATCHED = (
    ('tools', 'compose_panel.py'),
    ('tools', 'blender', 'panel_openings.json'),
    ('tools', 'emit_layout.py'),
)


def touches_panel(raw: str) -> bool:
    parts = Path(raw.replace('\\', '/')).parts
    return any(
        len(parts) >= len(tail) and tuple(parts[-len(tail):]) == tail
        for tail in WATCHED
    )


def main() -> int:
    try:
        payload = json.load(sys.stdin)
    except (json.JSONDecodeError, ValueError):
        return 0

    raw = (payload.get('tool_input') or {}).get('file_path')
    if not raw or not touches_panel(str(raw)):
        return 0

    result = subprocess.run(
        [sys.executable, 'tools/emit_layout.py', '--check'],
        cwd=ROOT,
        capture_output=True,
        text=True,
    )
    if result.returncode == 0:
        return 0

    detail = (result.stdout + result.stderr).strip()
    print(
        'source/plugin/PanelLayout.h is stale against its table.\n'
        f'{detail}\n'
        'Regenerate before trusting any render or painter check:\n'
        '  python tools/compose_panel.py && python tools/emit_layout.py',
        file=sys.stderr,
    )
    return 2


if __name__ == '__main__':
    sys.exit(main())
