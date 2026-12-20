# 08 The firmware's path from 2F to F

Type: research
Status: resolved
Blocked by: 07

## Question

Ticket 07 runs the ANALOG section at 2F (86 804.69 Hz) and brings it down to F
(43 402.34375 Hz) before the rack. The answer must give three facts, each with
its coordinate (a file and line, a firmware address, or a research note):

1. Where the ORG Core 2 stage passes' output goes on the hardware, at what rate,
   and through what filter or decimator, if any, before it meets the voice gain
   at F and the FX. Is there a firmware routine for the 2F to F step, and does
   nd-matrix-1 have it captured or ported?
2. Whether nd-matrix-1's constants, rescaled for the host rate (for example
   `gain_pole_for(fs) = 0.979^(F / fs)`, and the two increments `dt = f / fs`
   and `i_sy = f / F`), land exactly on the firmware's when
   `SynthLayer::new(fs)` is given fs = 2F, or what else changes. Can a 2F
   render of nd-matrix-1 serve as reference vectors?
3. How nd-matrix-1 runs the envelopes at F / 2 and the gain at F when its
   voice runs at one rate, and what that means for a port at 2F.

## Answer

1. **No firmware 2F to F routine is known.** The Core 2 filter stage writes its
   4 samples a lane back into the channel record at 2F. On the captured stream
   no stage moves them on, and nd-matrix-1 lists the 2:1 step as open. The
   "voice gain at F" is SY1SY2's 0.979 smoother on the SAMPLES voices. Nothing
   puts the ANALOG voice through it (ASSUMED).
2. **A 2F render of nd-matrix-1 is not a firmware reference.**
   - Landing exactly at fs = 2F: the phase increment (to one ulp), the
     envelope period, and the filter's R.
   - Not landing:
     - `i_sy` stays f / F, so fades, width and sync see twice the firmware's
       per-sample increment;
     - the de-zipper pole changes;
     - the control tick runs at 21.7 kHz, not 24 kHz;
     - the cutoff word saturates at 10.9 kHz.
   - The per-stage goldens and Python models are already in stage samples, so
     they serve as 2F vectors as they stand.
3. **nd-matrix-1 holds the ADR between fractional pass ticks.** At 2F a port
   steps the ADR and the gate every 4 samples, the firmware's own cadence; where
   in the pass the level changes is unknown. nd-matrix-1 has nothing to copy for
   an F-rate gain or for the 2F to F step.

Findings: [research/08-chemin-2f-vers-f.md](../research/08-chemin-2f-vers-f.md).
This corrects ticket 07's check, and the decimator goes to the user as ticket 09.
