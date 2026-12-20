# 01: The rack's five layers

Status: built (2026-12-16), the full gate pending
Blocked by: none

**What to build:** `fx::Rack` takes PIANO A, PIANO B, SYNTH A, B and C. It names its first SYNTH layer, which
the constructor, `process` and the SPRING lanes count from in place of 1. PIANO B renders nothing yet.
PIANO A stays layer 0, last, with the GLOBAL bus; PIANO B runs on its own at the host's rate.

- [x] The plugin's output is the same, sample for sample: the rack's word-for-word tests against RateMatch,
      the units alone and GLOBAL's sum pass with the SYNTH layers moved
- [x] A test plays a sound through PIANO B's chain beside A's, and neither hears the other
