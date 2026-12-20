"""PreToolUse hook on Bash: a `git commit` that stages code reminds the agent of
the review rule (CLAUDE.md, Méthode): /code-review then /simplify on the change
before it is committed. Skipped on 2026-12-09/10 for six commits in a row
because the rule lived only in a memory file.

Reads the tool call as JSON on stdin; prints the reminder as additional
context and never blocks. Exit 0 always: a reminder, not a gate.
"""
import json
import subprocess
import sys

CODE = ('source/', 'tests/', 'tools/', 'CMakeLists.txt')
REMINDER = (
    "RAPPEL CLAUDE.md (Méthode) : ce commit porte du code ({files}). "
    "/code-review puis /simplify sur ce diff AVANT le commit, constats corrigés ou "
    "écartés nommément. Déjà faits sur ce diff : continuer. Pas faits : arrêter, les lancer."
)


def main() -> int:
    try:
        call = json.load(sys.stdin)
    except ValueError:
        return 0
    command = (call.get('tool_input') or {}).get('command', '')
    if 'git commit' not in command:
        return 0
    # Staged now, plus what the same command stages first (`git add ... && git commit`).
    staged = subprocess.run(['git', 'diff', '--cached', '--name-only'], capture_output=True, text=True,
                            cwd=call.get('cwd') or None).stdout.split()
    code = sorted({f for f in staged + command.split() if f.startswith(CODE)})
    if not code:
        return 0
    shown = ', '.join(code[:4]) + (f' +{len(code) - 4}' if len(code) > 4 else '')
    print(json.dumps({'hookSpecificOutput': {'hookEventName': 'PreToolUse',
                                             'additionalContext': REMINDER.format(files=shown)}}))
    return 0


if __name__ == '__main__':
    sys.exit(main())
