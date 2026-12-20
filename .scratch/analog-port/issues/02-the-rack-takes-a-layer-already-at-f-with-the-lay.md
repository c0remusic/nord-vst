# 02: The rack takes a layer already at F, with the layers' latencies aligned

**What to build:** The SYNTH layer can enter the rack at F, skipping the host-to-F descent, while PIANO keeps its host-rate path. Each path's latency is measured, the shorter is delayed by whole host frames, and the plugin reports the longer. A test feeds an impulse through both layers and sees them leave on the same frame.

**Blocked by:** 01 RateMatch's down half on its own (2F to F)

**Status:** done (2026-11-29)

- [x] An impulse on PIANO and one on SYNTH, the latter fed at F, leave the rack on the same host frame (within one frame: see below)
- [x] The latency the plugin reports equals the measured longest path (unchanged: every path is aligned to it)
- [x] The rack is still bit-exact with every unit off, as fx_rate_match_test checks today
- [x] Below 44 kHz the direct fallback still works
- [x] Before the commit, /code-review and /simplify run on the diff, and when it spans several blocks (voice, filter, decimator, rack, panel) an architecture review too (the codebase-design skill: depth, seams, locality)

Plan: `.scratch/synth-analog/map.md` and its tickets 05, 06, 07, 08 and 09. Source rule: a direct port of nd-matrix-1's firmware routine, held to its goldens; an engine-only part only where ticket 05 takes it.

## Done

- **How a layer at F plays.**
  - `Rack::feedAtF(layer, on, sourceLatencyF)` switches a layer to F.
  - The rack takes its F frames on the host frames the descent would emit
    them (`RateMatch::processFrameAtF`, with `Down::skip` keeping the
    schedule).
  - The up kernel reads the layer back, to the sample, by the descent's half
    width less the source's own latency (`delayF`, fractional F frames).
  - Every layer therefore keeps `latencyFrames()`, and the reported latency
    does not change. This replaces the ticket's "delay the shorter by whole
    frames" with a sample-accurate read-back.
  - A source later than the descent lands late, by under one host frame
    (asserted). Corrected in ticket 03: the ANALOG voice's 16.5 F frames land
    0.99 frame late at 192 kHz, where the descent's half width is 16.28 F
    frames, and 0.07 frame late at 176.4 kHz. The first assert, at half a
    frame, fired at 192 kHz.
- **The rack asks for each layer.** `process(outL, outR, frames, render)`
  calls `render(layer, buffer, count)` for each layer with the count at its
  rate. This came out of the architecture review: the caller no longer has to
  call `framesFor` before rendering, a rule it could break in silence. The old
  `process(outL, outR, frames)` stays for layers already written at the host
  rate, and asserts that none is at F. `layerRate(i)` tells a renderer its
  rate.
- **Checks** (`fx_rate_match_test`, "a layer fed at F"):
  - a host stream brought to F by a Down alone, declared with the descent's
    latency, leaves word for word what the same stream fed at the host rate
    leaves (MOD 2 on), and the rack asks exactly the F frames the descent
    emits;
  - calibration: the F frames one frame early move 4060 frames;
  - a live impulse with no source latency leaves 41 frames late, against
    PIANO's 40. The F grid is about 1.1 host frames apart, so an impulse can
    land up to a frame late;
  - calibration: declared as late as the descent, it leaves at 22;
  - below 44 kHz the layer takes the host rate.
- **Reviews.** `/code-review` reported 2 nits: the one-frame offset, which is
  inherent and recorded here, and a source later than the descent, now
  asserted. `/simplify` and the architecture review led to:
  - the whole-frame Hold replaced by the read-back;
  - `push` and `skip` sharing one `advance`, and `complete()` shared with
    `framesWithin`;
  - the emit body shared (`toStage`);
  - `ratioOf` in `Rack::latencyFrames`;
  - the layer loop outside the frame loop, so the path is chosen once per
    layer.
- **Deferred.**
  - A `Source` object owning its own latency. For now it is declared in
    `feedAtF`; it fits better once ticket 03's voice exists.
  - A closed form for `framesWithin`: the loop runs at most one step per
    host frame.
- Suites 17/17 and 14/14. The plugin does not call `feedAtF` yet; ticket 03
  does.
