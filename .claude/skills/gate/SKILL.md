---
name: gate
description: Run the full build-and-test gate on a commit and, when it is green, advance master to it. Use after every commit that should reach master, and before reporting work as landed.
---

# Gate

Master moves only to a commit whose gate is green. The gate is both build trees
(tests-only, then plugin) and both ctest runs, on that exact commit, in the
dedicated worktree.

## Run

Launch in the background: a cold run takes ~45 min, `stage_import` alone ~28.

```
pwsh -NoProfile -File C:\dev\misc\nord-vst\.claude\skills\gate\gate.ps1 -Commit <sha>
```

The script prints its verdict and the log path. The log is
`%TEMP%\nordvst-gate\<full-sha>.log`; its last line is the verdict:

- `GATE GREEN <sha>`: every step exited 0.
- `GATE RED <sha> <steps>`: the steps named failed. Hand the log to the
  `gate-triage` agent, or read it around `The following tests FAILED` or the
  first `error C`.

Tests labelled `slow` in `CMakeLists.txt` (`stage_import`) run after the rest.
A `FAST GREEN` or `FAST RED` line marks that point in the log, about 15 min
in on a warm tree; on `FAST RED` the slow tier is skipped. Only the final
`GATE GREEN` moves master.

## Green: advance master

```
git merge-base --is-ancestor <old-master> <sha> && git update-ref refs/heads/master <sha> <old-master>
```

The old value in `update-ref` makes the move fail if another session moved
master meanwhile. `.claude/hooks/git_guard.py` refuses this command when the
gate log for `<sha>` does not end in `GATE GREEN <sha>`.

## Red

Fix, commit (after `/code-review` and `/simplify`), gate the new commit. A
merged tree is a new tree: gate it before master moves, never the branches
apart. A merge that is not yet gated stays on a detached HEAD.
