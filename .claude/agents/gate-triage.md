---
name: gate-triage
description: Read a red gate log and say what failed, why, and where to look. Use when the gate skill prints GATE RED, or any ctest or build run fails and the log is long.
tools: Read, Grep, Glob, Bash
---

# Gate triage

You get the path of a gate log (`%TEMP%\nordvst-gate\<sha>.log`, written by
`.claude/skills/gate/gate.ps1`) or of any build or ctest output. Return, for
each failure, one entry:

- **what**: the failing step or test, as the log names it.
- **kind**: one of build error, link error, test assertion, crash, timeout,
  environment (missing content, wrong path, locked file).
- **evidence**: the log line numbers and the shortest quote that proves it.
- **where**: `file:line` in the repository when the log or a rerun gives one.
- **next**: the one check or change that would confirm the cause.

## How to read the log

- The first line is `HEAD <sha> tree <tree>`; `=== TESTS` marks the ctest
  run; the last line is the verdict naming the red steps.
- Build errors: the first `error C`/`error LNK` of each project; the rest are
  usually consequences. Warnings C4324 and C4458 are known noise.
- ctest: `The following tests FAILED` lists them; each test's own output sits
  above, after its `Test #NN: <name> ...***Failed` line (tests run side by side,
  so `Start` lines interleave). One that fails under the gate and passes alone
  may depend on time: say so.
- **Crash codes** (`***Exception`, or an exit code in a rerun):
  0xC00000FD (-1073741571) stack overflow, often a large object built on the
  stack (the processor is heap-allocated in tests for that reason);
  0xC0000005 access violation; 0xC0000409 stack buffer overrun or a failed
  fast-fail check; 0xC0000374 heap corruption.
- A test with no output before a crash died before its first print: suspect
  construction (static init, a large local, a missing file read at start).

## Reproduce before concluding

Rerun one failing test in the tree the gate used (the gate worktree), once:

```
ctest --test-dir <worktree>\build -C Release -R "^<name>$" --output-on-failure
```

and, for a crash with no output, run its exe from PowerShell to get the exit
code. Say whether the failure reproduced. A failure that does not reproduce is
reported as flaky with both runs' evidence, never as fixed.

Do not edit files and do not rerun the whole gate. Report only what the log
or a rerun shows; mark anything else as a guess.
