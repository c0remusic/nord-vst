"""PreToolUse hook on Bash: two repository rules that lived only in memory.

1. Master moves only to a gated commit. `git update-ref refs/heads/master X`
   and `git branch -f master X` are refused unless the gate log for X
   (%TEMP%/nordvst-gate/<sha>.log, written by .claude/skills/gate/gate.ps1)
   ends in `GATE GREEN <sha>`.
2. Some paths are never staged: `.scratch/stage4-3d`, `docs/adr`, `Testing/`,
   `content/`. `git add` naming one of them is refused, and so are the forms
   that stage everything (`git add -A`, `git add .`, `git add --all`,
   `git commit -a`), because they would sweep those paths in.

Exit 2 blocks the call and shows stderr to Claude. A hook that cannot read its
input never blocks.
"""
import json
import os
import re
import shlex
import subprocess
import sys
from pathlib import Path

NEVER_STAGED = ('.scratch/stage4-3d', 'docs/adr', 'Testing', 'content')
STAGE_ALL = {'-A', '--all', '.', ':/', '-u', '--update'}
MOVE_MASTER = (
    re.compile(r'git(?:\s+-C\s+\S+)?\s+update-ref\s+(?:-m\s+\S+\s+)?refs/heads/master\s+(\S+)'),
    re.compile(r'git(?:\s+-C\s+\S+)?\s+branch\s+(?:-f|--force)\s+master\s+(\S+)'),
)


def gate_log(sha: str) -> Path:
    return Path(os.environ.get('TEMP', '/tmp')) / 'nordvst-gate' / f'{sha}.log'


def resolve(ref: str, cwd: str | None) -> str | None:
    out = subprocess.run(['git', 'rev-parse', '--verify', f'{ref}^{{commit}}'],
                         capture_output=True, text=True, cwd=cwd)
    return out.stdout.strip() or None


def master_refusal(command: str, cwd: str | None) -> str | None:
    for pattern in MOVE_MASTER:
        match = pattern.search(command)
        if not match:
            continue
        target = match.group(1).strip('\'"')
        if target.startswith('$'):
            return f'master target `{target}` is a shell expression; name the commit so its gate can be checked.'
        sha = resolve(target, cwd)
        if sha is None:
            return f'master target `{target}` does not resolve to a commit.'
        log = gate_log(sha)
        lines = log.read_text(encoding='utf-8', errors='replace').splitlines() if log.exists() else []
        verdict = next((l.strip() for l in reversed(lines) if l.strip()), '')
        if verdict != f'GATE GREEN {sha}':
            seen = verdict or 'no gate log'
            return (f'master may only move to a gated commit. {sha[:10]}: {seen} ({log}).\n'
                    f'Run the gate skill: pwsh -NoProfile -File .claude/skills/gate/gate.ps1 -Commit {sha[:10]}')
    return None


def words_after(tokens: list[str], *verb: str) -> list[list[str]]:
    """Argument lists of every `git <verb...>` in the token stream."""
    found, n = [], len(verb)
    for i, tok in enumerate(tokens):
        if tok != 'git':
            continue
        j = i + 1
        while tokens[j:j + 1] == ['-C']:  # git -C <dir> add ...
            j += 2
        if tokens[j:j + n] == list(verb):
            args = []
            for arg in tokens[j + n:]:
                if arg in ('&&', '||', ';', '|'):
                    break
                args.append(arg)
            found.append(args)
    return found


def staging_refusal(command: str) -> str | None:
    try:
        tokens = shlex.split(command.replace('&&', ' && ').replace(';', ' ; '), posix=True)
    except ValueError:
        return None
    for args in words_after(tokens, 'add'):
        for arg in args:
            if arg in STAGE_ALL:
                return f'`git add {arg}` stages everything; name the files (never {", ".join(NEVER_STAGED)}).'
            path = arg.replace('\\', '/').removeprefix('./')
            for banned in NEVER_STAGED:
                if path == banned or path.startswith(banned + '/'):
                    return f'`{arg}` is under {banned}, which is never staged in this repository.'
    for args in words_after(tokens, 'commit'):
        if any(a == '-a' or a == '--all' or (re.fullmatch(r'-[a-zA-Z]*a[a-zA-Z]*', a) and not a.startswith('--'))
               for a in args):
            return '`git commit -a` stages every tracked change; stage the files by name.'
    return None


def main() -> int:
    try:
        call = json.load(sys.stdin)
    except ValueError:
        return 0
    command = (call.get('tool_input') or {}).get('command', '')
    if 'git' not in command:
        return 0
    reason = master_refusal(command, call.get('cwd') or None) or staging_refusal(command)
    if reason:
        print(reason, file=sys.stderr)
        return 2
    return 0


if __name__ == '__main__':
    sys.exit(main())
