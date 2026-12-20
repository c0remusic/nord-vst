# 01: RateMatch's down half on its own (2F to F)

**What to build:** The down half of RateMatch runs alone, so a stream at 2F comes down to F through the same Blackman-windowed sinc the round trip uses (ticket 09). Nothing plays differently yet: this is the prefactor that makes the decimator one call, not new DSP.

**Blocked by:** None (can start immediately)

**Status:** done (2026-11-29)

- [x] Built for an input rate of 2F, the down half is word-identical to the down half of the existing round trip at the same ratio
- [x] Its latency is reported and tested (in input frames, see below)
- [x] The existing RateMatch golden test (against nd-matrix-1's Rust dump) still passes, bit for bit
- [x] Before the commit, /code-review and /simplify run on the diff, and when it spans several blocks (voice, filter, decimator, rack, panel) an architecture review too (the codebase-design skill: depth, seams, locality)

Plan: `.scratch/synth-analog/map.md` and its tickets 05, 06, 07, 08 and 09. Source rule: a direct port of nd-matrix-1's firmware routine, held to its goldens; an engine-only part only where ticket 05 takes it.

## Done

- `RateMatch::Down` is the down half, and `RateMatch` now runs its own Down, so
  the two emit the same words. `Down::push(in, emit)` calls `emit` on each F
  frame it completes. `RateMatch::ratioOf` holds the float-cast ratio rule,
  which used to be copied four times.
- `fx_rate_match_test`, "the down half alone":
  - at 2F the ratio is exactly 2;
  - fed the dump's noise at 2F and at 48 kHz, Down alone is the round trip's
    down half, word for word;
  - calibration: a 1e-3 nudge of one input moves 31 words;
  - an impulse at 2F input 100 peaks on F frame 50 and leaves 33 inputs late
    (`Down::latencyFrames`, the kernel's half width);
  - calibration: the same claim fails on 48 kHz tables.
- The latency is given in input frames: 33 at 2F, which is 16.5 F frames.
  That is the figure ticket 02 needs to align the paths. It is exact at an
  integer ratio, and within a frame of it otherwise.
- Found on the way: at 2F the kernel is half-band. Its taps are zero at every
  even offset from the centre, so an input on an even index reaches only one F
  frame.
- Not done: an architecture review, because the change stays inside one
  block, RateMatch. The up kernel is still built for Down-only users, about
  33 KB once per rate and off the audio thread; splitting Tables was judged not
  worth it.
- Suites 17/17 and 14/14.
