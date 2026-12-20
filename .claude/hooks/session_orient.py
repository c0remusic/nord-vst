"""SessionStart hook: where the repository stands, in a few lines of context.

Several sessions share this repository and its master. A session that starts
without knowing which commit master is on, whether it was gated, and which
side branches are not merged yet, rediscovers it by hand, or acts on a stale
picture. Printed to stdout, which a SessionStart hook adds to the context.
"""
import os
import subprocess
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
GATE_LOGS = Path(os.environ.get('TEMP', '/tmp')) / 'nordvst-gate'


def git(*args: str) -> str:
    out = subprocess.run(['git', '-C', str(ROOT), *args], capture_output=True, text=True)
    return out.stdout.strip()


def verdict(sha: str) -> str:
    log = GATE_LOGS / f'{sha}.log'
    if not log.exists():
        return 'not gated'
    lines = [l.strip() for l in log.read_text(encoding='utf-8', errors='replace').splitlines() if l.strip()]
    last = lines[-1] if lines else ''
    if last.startswith('GATE '):
        return last.split(' ')[1].lower()
    return 'gate running' if time.time() - log.stat().st_mtime < 3600 else 'gate interrupted'


def main() -> int:
    master = git('rev-parse', 'master')
    if not master:
        return 0
    lines = [f"master {master[:9]} ({verdict(master)}): {git('log', '-1', '--format=%s', master)}"]
    head = git('rev-parse', 'HEAD')
    if head and head != master:
        ahead = git('rev-list', '--count', f'{master}..{head}')
        lines.append(f'HEAD {head[:9]} ({verdict(head)}), {ahead} commit(s) ahead of master, not landed')
    running = [p.stem[:9] for p in GATE_LOGS.glob('*.log')
               if p.stem not in (master, head) and verdict(p.stem) == 'gate running']
    if running:
        lines.append('gate running on ' + ', '.join(running))
    for branch in git('for-each-ref', '--format=%(refname:short)', 'refs/heads/claude/').splitlines():
        ahead = git('rev-list', '--count', f'{master}..{branch}')
        if ahead and ahead != '0':
            behind = git('rev-list', '--count', f'{branch}..{master}')
            lines.append(f'{branch}: {ahead} commit(s) not in master, {behind} behind (merge only on the user\'s word)')
    print('Repository state (session_orient.py):\n  ' + '\n  '.join(lines))
    return 0


if __name__ == '__main__':
    sys.exit(main())
