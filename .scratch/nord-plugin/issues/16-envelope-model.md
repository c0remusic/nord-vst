# Envelope model: the panel draws A / D / R, the player has A / S / DR

Type: grilling
Status: resolved
Opened: 2026-08-18

## Question

The SYNTH panel draws three envelope knobs — **ATTACK, DECAY, RELEASE** — and
`source/nsmp/player.hpp` carries a different envelope:

```cpp
void setAttack(float seconds);
void setDecayRelease(float seconds);   // one constant for both falls
void setSustain(float level);
```

with a comment naming the reason: *"The Sample Synth panel carries exactly three
envelope controls — Attack, Sustain and Decay/Release"*. That was the **Electro**
panel, which this project stopped composing on 2026-08-14. The three knobs on
the panel now are not those three, and wiring them without settling this would
put a knob printed DECAY onto a control that sets a level.

## What the reference shows

`content/reference/stage4/stage4_synth.webp` draws the envelope as a display
with three legends under it — ATTACK, DECAY, RELEASE — reading

    3.0 ms        Inf        3.0 ms

So on the hardware **DECAY at its top means an infinite hold**: sustain has no
knob because it is what DECAY not falling *is*. That is a reading of one
photograph and it is the whole of the evidence; the Stage's manual would say it
plainly and this project has no manual for the Stage 4.

## Resolve

1. Does the player split `decayRelease` into a decay and a release, or does the
   panel's RELEASE knob drive both falls as today?
2. If DECAY carries the sustain, what does its top position mean numerically —
   an infinite time constant, or a sustain level of 1.0 with a decay that never
   completes? Those are not the same envelope on note-off.
3. **The ranges are not measured and nothing in this repository can measure
   them.** The photograph's `3.0 ms` is the minimum at one setting of one
   instrument; the top of each knob is unknown. Either a range is declared as
   chosen — which is allowed if it says so — or the knobs stay unwired.
4. Whether the AMP ENVELOPE display on the panel shows the three values, which
   is what the hardware's does, and therefore whether the display is a readout
   the engine writes rather than an aperture the painter draws.

## Why it is a ticket rather than a slice

Ruled 2026-08-18 by the user, asked directly: the envelope is a **model**
decision, not a wiring one. Two of the three knobs would need the player's
envelope rebuilt, and the third would need a range nothing has measured. The
level and toggle families are wired and tested (`master.level`,
`plugin.bypass`); this is the first control whose meaning is not settled.

Related: [15-split-and-zone-scope.md](15-split-and-zone-scope.md) and
[14-program-model-scope.md](14-program-model-scope.md) are the other two places
the panel is ahead of the model.

## Resolved 2026-08-18 — Attack, Decay, Release, and sustain is implied

### 1. The player splits decay from release.

A knob printed RELEASE that sets a level is a lie on the faceplate, and the
panel prints three. `setDecayRelease` and `setSustain` are gone; `setAttack`,
`setDecay` and `setRelease` replace them, each with its own one-pole
coefficient so its time holds at any sample rate.

### 2. DECAY at its top is an infinite time constant, and sustain falls out of it.

The two readings the ticket names differ only on note-off, and note-off now
belongs to RELEASE — so the question answers itself once the knobs are
separate. **Sustain is not missing, it is implied**: DECAY at the top means the
held note never falls, which *is* a sustain of 1, and anywhere below it the
note decays to nothing, which is a sustain of 0. One knob spans both, and a
second could only disagree with it.

Only the very top is infinite, not a soft region near it. A control that shaded
into never-ending over its last tenth would have no position meaning *a long
decay*, which is the one every piano-like sound wants.

A voice whose decay reaches zero is freed now, not only one that was released —
a voice left active at silence held an allocation for nothing.

### 3. The floor is read, the tops are declared.

`stage4_synth.webp` reads `3.0 ms | Inf | 3.0 ms`, so **3 ms** is the floor and
it comes off the hardware. The tops — **5 s attack, 30 s decay, 10 s release** —
are chosen, and they are named in the test so changing one has to be
deliberate.

Exponential, and the test holds what that *means* rather than restating the
formula: half way up the control is the **geometric** mean of its ends. A linear
knob would put 2.5 s where this puts 0.12, so the two cannot both pass.

### 4. The display is a readout.

The hardware's shows the three values and so does this one — the editor writes
`3.0 ms   Inf   3.0 ms` into `synth.envelope` from the same functions the engine
is set from. It is drawn in the editor rather than in `PanelPainter`, which has
no processor and should not grow one, and it is **not covered by an automated
test**: `painter_check.py` compares the painter's sheet, and the readout is not
on it.

### Tested

- The times, at the bridge: both ends of each knob against the declared
  numbers, the geometric middle, DECAY's `Inf` at the top and only there, and
  that DECAY is monotone over a hundred positions.
- The behaviour, at the audio seam: a held note — never released — falls to
  nothing with DECAY down and does not fall at all with DECAY at the top. So
  RELEASE cannot account for either reading. Calibrated by forcing DECAY to
  `Inf` in the processor, which fails with `got 0.151810 against 0.151810`.
