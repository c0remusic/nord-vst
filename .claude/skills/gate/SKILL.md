---
name: gate
description: Run the full build-and-test gate on a commit and, when it is green, advance master to it. Use after every commit that should reach master, and before reporting work as landed.
---

# Gate

Master moves only to a commit whose gate is green. The gate is both build trees
(tests-only, then plugin) and every test, run once from the plugin tree, on that
exact commit, in the dedicated worktree.

## Run

Launch in the background, with no other build or bench on the machine: tests run
eight at a time, and those that measure time (`RUN_SERIAL` in `CMakeLists.txt`)
alone.

```
pwsh -NoProfile -File C:\dev\misc\nord-vst\.claude\skills\gate\gate.ps1 -Commit <sha>
```

The script prints its verdict and the log path. The log is
`%TEMP%\nordvst-gate\<full-sha>.log`; its last line is the verdict:

- `GATE GREEN <sha>`: every step exited 0.
- `GATE RED <sha> <steps>`: the steps named failed. Hand the log to the
  `gate-triage` agent, or read it around `The following tests FAILED` or the
  first `error C`.

`stage_import` runs in four parts (`stage_import_0`..`3`), labelled `slow`:
`ctest -LE slow` leaves them out of a quick run by hand. The gate runs them all.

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
