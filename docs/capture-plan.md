# Capture plan — session on a borrowed Nord

> **Status 2026-08-14: contingency, not plan.** Ticket 04 closed the sampling
> route — the user has no access to a Nord, and both routes to the electric
> piano content needed one. This document stays because it costs nothing to
> hold open and would take minutes to act on if an instrument ever comes within
> reach. Two things to know before executing it:
>
> - **The analysis half should be `C:\dev\patchprint`, not new code.** That CLI
>   already does demucs separation, partial tracking, filter and envelope
>   fitting and additive resynthesis, and its own note says to start from it for
>   any sound-reproduction request. This plan overlaps it substantially.
> - **OpenNord's `docs/NPNO-RECORDING-RECIPE.md` wants a different capture** —
>   five named root notes from a CP80-loaded Nord into a line out, to correlate
>   against the `.npno` and pin its block-header layout. If hardware access ever
>   happens, doing both in one session costs almost nothing extra.

Written to be executed against an instrument held for a limited time (a rental
weekend, an hour in a shop). The plan exists so the session is spent capturing,
not improvising. Build and dry-run the whole rig against any MIDI synth before
the Nord arrives.

Nothing here needs the firmware, the file formats, or any protection to be
defeated. It is black-box characterisation of a device in hand.

> **Before building any of the analysis half of this, read `C:\dev\patchprint`.**
> It already does partial tracking, filter and envelope fitting, additive
> resynthesis and A/B variant generation from a recording, and its own notes say
> to start from it rather than writing throwaway analysis scripts. This plan was
> written without checking. What remains genuinely new here is the *capture*
> discipline — rig, session order, dry references, MIDI automation — not the
> measurement code.

## Rig

- Audio interface, line in from the Nord's main outs, stereo, 48 kHz / 24-bit
  minimum. Record 32-bit float if available — it removes clipping as a failure
  mode entirely.
- MIDI out from the same machine to the Nord's MIDI in. Everything is driven by
  script; no playing by hand.
- **Loopback latency calibration first.** Send a click, record it, measure the
  round trip, store the offset. Every later capture is trimmed by it. Do this
  once at the start and once at the end to confirm it did not drift.
- Fixed gain staging for the entire session. Write the interface gain down. If
  it ever changes, note it — captures at different gains cannot be compared.
- Record a spoken slate at the head of every take: instrument, section, model,
  settings. Filenames get lost, slates do not.

## Order

Most perishable first. If the session is cut short, the earlier items are the
ones that cannot be reconstructed later.

1. Effects characterisation (needs the box; nothing else can produce it)
2. Velocity and timbre curves (small, high information density)
3. Bulk multisampling (long, unattended, the most replaceable by other content)

## 1. Effects

For every capture: record the **dry reference through the same path** with the
effect bypassed. Without a dry reference, a wet recording characterises nothing.

### Linear blocks — EQ, Filter, reverb tails

Logarithmic sine sweep, 20 Hz to 20 kHz, 10 s, into the block. Deconvolve
against the sweep to get the impulse response.

Sweep each control across its range in fixed steps — EQ gain at min / -6 / 0 /
+6 / max, mid frequency at 6 points across 200 Hz – 8 kHz, filter cutoff at 8
points, resonance at 4. Every combination is not needed; one control at a time
from a known neutral is enough to fit a model.

Reverb: capture each of the six algorithms, both Dark and Bright, both
Variation and Chorale. That is the biggest single matrix in the session —
budget for it.

### Nonlinear blocks — Amp/Speaker, Tube Amp, Drive

A sweep is useless here; the nonlinearity smears it. Instead:

- Slow sine, 1 kHz, held at 12 amplitudes from -60 to 0 dBFS. Each gives one
  point of the static transfer curve. Fit the waveshaper to the set.
- Repeat at 100 Hz and 5 kHz to detect frequency-dependent behaviour (it will
  be there — cabinet and bias effects).
- Two-tone intermodulation test, 1 kHz + 1.1 kHz, to catch what single tones
  miss.
- Repeat for all three models (Twin, JC, Small) and each Variation, at 4 drive
  positions.

### Compressor

Step response. A tone that jumps from -30 to -6 dBFS, holds 3 s, drops back,
holds 3 s. The envelope of the output gives attack, release, ratio and knee
directly. Repeat at 5 Amount positions, then all of it again in Fast mode.

Add a programme-material pass: a real EP phrase through it, dry and wet, to
catch programme-dependent release.

### Delay

- Fixed tempo, single click input, capture the repeat train. Gives feedback
  gain and the filter in the loop.
- Repeat with the Feedback Filter at HP, LP and BP.
- **Analog mode tempo sweep** — start repeats sounding, then move the tempo
  control. Capture the pitch bend. This is the block's signature behaviour and
  a static capture will completely miss it.
- Ping-pong: verify channel routing with a mono click.

### Mod 1 and Mod 2

Sustained tone in, capture 20 s per setting so several LFO cycles are present.

- Every effect, at 3 Rate positions and 3 Amount positions.
- Each effect's Variation, at one mid setting, to identify what varies.
- Tremolo vs Auto Pan must be captured in **stereo** — the difference between
  them is entirely in the channel relationship.

### Rotary

Deprioritised for this project, but it is cheap and cannot be reproduced later:

- Settle on Slow, then throw to Fast, capture 20 s. Then Fast to Slow, 20 s.
  Then Stop from each. Sustained tone input.
- Repeat for all three Electro 7 microphone positions if the instrument has
  them.

## 2. Velocity and timbre curves

Small captures, very high value — this is the part of the piano engine that
cannot be obtained any other way.

For one representative note (C4, then C2 and C6 to check key-dependence):

- All 127 MIDI velocities, one note each, all effects bypassed.
- Repeat for each Timbre setting (Soft / Mid / Bright / Dyno).
- Repeat for each electric piano model.

That is 127 × 3 notes × 4 timbres per model — about 25 minutes per model
unattended. From it you get the velocity-to-level curve, the velocity-to-
brightness curve, and exactly what each Timbre setting does, per model.

## 3. Bulk multisampling

Fully automated, run it overnight.

Per instrument: 88 notes × 8 velocity layers, note held 3 s, 2 s of tail and
gap. Roughly 47 minutes per instrument. Ten electric piano variants is about
eight hours — one unattended night.

Settings:
- All effects bypassed. Effects are being modelled separately; baked-in effects
  cannot be removed later.
- Timbre at its neutral setting. The curves from step 2 reconstruct the others.
- Capture release behaviour: a second pass with short notes for release tails.
- A third pass with the sustain pedal held, to capture string/sympathetic
  resonance.

Slice on silence, detect root note per file, write an SFZ from the note and
velocity grid. That converter is the same one needed for the `.nsmp` route, so
write it once.

## Discipline

- Never change two things between takes.
- Capture the dry reference for every wet take, in the same session, at the
  same gain.
- Write settings down as you go. Reconstructing them afterwards from audio is
  possible but expensive, and this is exactly the cost the plan exists to avoid.
