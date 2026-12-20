"""PreToolUse hook on Bash: refuse to run a tool binary older than its sources.

CLAUDE.md, Méthode: "Un artefact plus vieux que sa source fait mentir la
vérification." The panel render binary once ran eleven minutes behind
`PanelPainter.cpp`, and the first control render of a fix still showed the
defect it fixed.

A command that runs one of the binaries below is refused when the binary is
older than any of its sources. Exit 2 blocks the call and shows stderr to
Claude. Extend BINARIES when another built tool feeds a verification.
"""
import json
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]

# binary name -> sources compiled into it (repo-relative)
BINARIES = {
    'nordvst_panel_render': [
        'tools/panel_render.cpp',
        'source/plugin/PanelPainter.cpp',
        'source/plugin/PanelPainter.h',
        'source/plugin/PanelLayout.h',
    ],
}


def main() -> int:
    try:
        call = json.load(sys.stdin)
    except ValueError:
        return 0
    command = (call.get('tool_input') or {}).get('command', '')
    cwd = Path(call.get('cwd') or ROOT)
    for name, sources in BINARIES.items():
        # The path stops at '=' too: `e=build/.../x.exe && $e ...` runs it
        # through a variable, and the assignment is where its path is written.
        for match in re.finditer(rf'([^\s=\'"]*{name}(?:\.exe)?)(?=\s|$|["\'])', command):
            exe = Path(match.group(1).replace('\\', '/'))
            if not exe.is_absolute():
                exe = cwd / exe
            if not exe.exists() and exe.with_suffix('.exe').exists():
                exe = exe.with_suffix('.exe')
            if not exe.is_file():
                continue  # a name in a message or a path to build: not a run
            built = exe.stat().st_mtime
            newer = [s for s in sources if (ROOT / s).exists() and (ROOT / s).stat().st_mtime > built]
            if newer:
                print(f'{exe} is older than {", ".join(newer)}: its output would show the old code.\n'
                      f'Rebuild first: cmake --build build --config Release --target {name}', file=sys.stderr)
                return 2
    return 0


if __name__ == '__main__':
    sys.exit(main())
