# 09 Which 2F to F step, given no firmware source

Type: grilling
Status: resolved
Blocked by: 08

## Question

Ticket 08 finds no firmware routine that takes the ANALOG section from 2F to F,
and nd-matrix-1 has none to copy. The step is this project's own DSP and needs
the user's explicit agreement. Which does the port use?

- A 2:1 decimator of nord-vst's own, for example a half-band FIR.
- The section's 2F output fed straight to the rack's RateMatch, set up for
  2F to host instead of F to host. No new filter, but the rack's FX then see
  the ANALOG layer at host rate, not at F.
- Another arrangement.

And whether the ANALOG voice takes a gain smoother at F at all, since the
0.979 smoother is VERIFIED only on the SAMPLES voices.

## Answer

Decided by the user on 2026-11-29 ("oui à tout").

- **Decimator: RateMatch's own down kernel, at a ratio of 2.**
  - `RateMatch::Tables` builds its down kernel for any `fs / F`
    (`source/fx/rate_match.h` l.54). At `hostRate = 2F` that kernel is an
    exact 2:1 decimator: Blackman-windowed sinc, 16 zero crossings a side,
    cut-off F / 2.
  - No new kernel, and it is already word-identical to nd-matrix-1. Its shape
    is nd-matrix-1's ASSUMED one, not firmware.
  - It is taken as an explicit exception, the same code already accepted for
    the FX.
  - Rejected: a half-band FIR of the project's own, which is invented DSP, and
    2F fed straight to host, which would take the FX off F.
- **Gain smoother: the 0.979 pole at F, after the decimator.** This is the
  firmware constant, not rescaled. It is marked ASSUMED on the ANALOG path in
  the spec, since it is VERIFIED only on the SAMPLES voices.
- **Latency between layers.** An ANALOG layer skips the host-to-F descent,
  about 17 host frames at 48 kHz, and takes the decimator instead, about 16 F
  frames or roughly 17.7 host frames; both are estimates. Each path is measured
  by impulse response, as in the rack's latency test. The shorter one is
  delayed by whole frames, and the plugin reports the longer.
