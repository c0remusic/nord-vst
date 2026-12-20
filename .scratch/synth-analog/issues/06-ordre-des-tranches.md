# 06 The porting slices and their order

Type: grilling
Status: resolved
Blocked by: 01, 03, 04, 05, 07, 08, 09

## Question

Into which vertical slices does the port cut (for example: one oscillator type
through one filter and one envelope, playable, then the rest), in what order,
and what check closes each (golden vectors, a rendered note against
nd-matrix-1's render of the same program)? The answer is the input of
`/to-tickets`.

## Answer

Decided by the user on 2026-11-29 ("oui à tout"). Together with tickets 05, 07,
08 and 09, this is the plan `/to-tickets` cuts from.

### Architecture

- **One voice code**, its rate a parameter: 2F for ANALOG, F for SAMPLES. This
  reverses ticket 07 on SAMPLES, which now runs at F as SY1SY2 does on the
  hardware. A SAMPLES voice skips the decimator. The shared filter and
  envelopes work at both rates.
- **Blocks of 4 stage samples**, the firmware's call shape, which leaves room
  for SIMD.
- **Stages are pure functions**, each ported one by one on the model of
  `source/fx/*`.
- **One pool of 46 voices** for the three layers (ticket 07).
- **The ANALOG path**:
  1. the voice at 2F;
  2. RateMatch's down kernel at a ratio of 2;
  3. the 0.979 gain at F;
  4. the layer's rack at F, with each layer path's latency measured and
     aligned (ticket 09).

### Slices, in order

1. **Tracer bullet.** A playable ANALOG voice through the whole architecture:
   - one VERIFIED firmware waveform, LP24, and the amp ADR on the firmware
     tables;
   - the voice at 2F, the decimator, and the gain at F;
   - the rack at F, with latency aligned;
   - the 46-voice pool in plain poly;
   - the MODE selector on the panel.
2. **Filters:**
   - LP12, Ladder24, BP, HP and LP+HP;
   - the filter envelope, cutoff, resonance and KBD TRK, on the firmware laws.
3. **Oscillators:**
   - the 25 firmware stages, with WAVEFORM SELECT (TYPE/CAT/WAVE), OSC CTRL,
     the osc envelope and the firmware FM;
   - then the 9 engine waves, marked "engine".
4. **SAMPLES through the shared voice, at F.**
   - `nsmp::Player` keeps its zones, loops, interpolation and key-off strokes.
   - It loses its envelope, gain and allocation stages.
5. **Voice modes:** MONO, LEGATO, GLIDE, UNISON (no extra voice), vibrato.
6. **LFO.**
7. **Arpeggiator**, on the firmware timing.
8. **Import** of the Stage programs' ANALOG fields (`.scratch/ns4p-import/`).

### What closes a slice

All of these, each green:

- every ported stage word-identical to nd-matrix-1's per-stage goldens or
  Python bit-exact models, the check calibrated on a known-bad input;
- `panel_audio_test`: a note sounds, and a control moves it;
- latency measured by impulse response;
- the panel gate and the suites.

A whole-voice render of nd-matrix-1 is a listening comparison only, never a
criterion.

### Performance

- Slice 1 measures the worst case: 46 voices at 2F, at 48 kHz.
- That measurement fixes the budget, in place of the 40 % estimate.
- No later slice goes over it without the user's agreement.
- The bench runs on every slice.

### The P block (OQ22)

- Slices 1 to 7 use nd-matrix-1's EMPIRICAL fit, marked as such.
- Who writes the P block is looked at again in slice 8, when imported programs
  first need the right words.
