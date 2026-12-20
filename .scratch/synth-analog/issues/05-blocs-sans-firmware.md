# 05 Which engine-only blocks the user agrees to take

Type: grilling
Status: resolved
Blocked by: 01, 02

## Question

For each block of the ANALOG voice that ticket 01 finds without a firmware
source (nd-matrix-1's own engine), does the user take it as an explicit
exception, as for DELAY's line, or leave the block out (and what the panel then
shows for it)?

## Answer

Decided by the user on 2026-11-29 ("oui à tout"). Every engine-only block is
taken as an explicit exception, so nothing is left out and the panel has no dark
control for want of a source. Where a firmware port exists, even an opt-in one,
the port wins over nd-matrix-1's default.

| Block | Source taken |
|---|---|
| Voice allocation | nd-matrix-1's engine, explicit exception |
| MONO / LEGATO / GLIDE, UNISON level | nd-matrix-1's engine, explicit exception |
| LFO | nd-matrix-1's engine, explicit exception |
| The 9 waveforms without a stage port (PURE 0-5, SUB OSC 1-2, SYNC 0, SHAPE 1, SHAPE SINE 6) | nd-matrix-1's engine, each marked "engine" in the spec so a later firmware capture can replace it |
| FM | the opt-in firmware port, not the engine's default FM |
| Per-wave level and cutoff table | nd-matrix-1's EMPIRICAL fit, explicit exception, marked EMPIRICAL in the spec |
| Envelope rate tables, amp attack/sustain law, semitone cutoff law, osc-env pitch law | the opt-in firmware versions, never the engine defaults (the default rate tables are stale) |

Consequence for the slices (ticket 06): the port matches nd-matrix-1 in its
opt-in firmware configuration, and the goldens are captured on that
configuration, not on its default one.
