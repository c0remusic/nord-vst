# 09 Capture tool and amp envelope goldens

Type: task
Status: resolved
Blocked by: 08

## Question

First port ticket of the envelope plan (ticket 08): a tool that captures, in the SHARC oracle
and from ARM-written words only, the amp envelope's per-pass level and stage pointer for each
ADSR control swept through its CC, writes them as goldens, and can rerun them as a check (seen
failing on a known-bad input).

## Answer

**Done** (2026-12-04, run). Detail: `docs/research/wave2-firmware.md` 2.2.6.

- `tools/wave2/w2_env.py`: 42 cases (default; attack, decay, release at 0, 16, ..., 112, 127;
  sustain at 0, 32, 64, 96, 127; decay x sustain at 0 / 64 / 127), only values whose word the
  ARM was seen writing. Goldens in `docs/research/data/wave2/env-amp.json`; the boot words it
  replays in `docs/research/data/wave2/boot-core1-words.txt`.
- `--check` reruns and compares: passes on the goldens, fails on a copy with one bit changed.
- The note is sent at pass 2500, after the boot's smoothing settles (pass 2376).
- Found on the way, for the port ticket: with decay 0 the attack overshoots to 4.0 before the
  decay stage (firmware design, a hold: ticket 10); attack 48 and up do not finish within the 1,200
  held passes.
- Not done: a sample-rate figure (passes per second), so the curves are in passes, not seconds.
