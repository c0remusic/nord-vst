# Which owned plugin fills each effect block

Type: grilling
Status: resolved
Blocked by: 11 — resolved 2026-08-18

## Question

The panel now has six effect blocks per layer — MOD 1, MOD 2, AMP SIM/EQ,
DELAY, COMP, REVERB — each drawn with a rocker over a list of algorithms
(`.scratch/nord-plugin/design/v24-layout.png`). The shapes do not match what is
installed.

**A Nord block is a selector over several algorithms; an owned plugin is one
algorithm.** MOD 1 alone offers RM, TREM, A-PAN, A-WAH, WAH and PUMP. The
inventory that settled the shell architecture — UAD Waterfall, Lexicon 224,
Capitol Chambers, Galaxy Tape Echo, LA-2A, 1176, Pultec, Manley, Rhodes
Anthology — is a set of single-algorithm units.

So each block needs a decision:

1. **One plugin per position**, switched by the rocker — six instances loaded
   for MOD 1, five idle at any moment. Faithful, expensive, and multiplied by
   two layers.
2. **One plugin per block**, with the rocker choosing a preset inside it —
   cheap, and only works where one plugin covers the whole list.
3. **A short list**, cut to the positions an owned plugin actually covers. The
   panel then has fewer lamps than a Nord and says so honestly.
4. **Write the trivial ones.** Tremolo and auto-pan are a gain modulation and a
   pan modulation; the map's standing preference is against writing DSP, and
   this is the narrowest case where the preference could be argued with.

Resolve per block rather than globally — REVERB has Lexicon and Capitol
Chambers and can afford option 1; PUMP has nothing installed and forces 3 or 4.

Two behaviours in `docs/effects-spec.md` are not parameters and constrain the
answer: **WAH follows the envelope** — the manual is explicit that it uses the
signal's amplitude to drive the sweep — and **the Rotary's drive depends on its
input level**. A hosted unit that cannot be amplitude-driven loses the thing
that makes the position useful.

Blocked on ticket 11 because whether the instrument's own effects are in play
changes which blocks need an owned plugin at all.

## Resolved 2026-08-18 — per block, and it comes out differently for each

Resolved per block as the ticket asked, against the installed inventory read off
`C:\Program Files\Common Files\VST3` — 102 packages — rather than off memory.

### EFFECT 1 — TREM 1, TREM 2, PAN 1, PAN 2, WAH, RM

**Nothing owned covers a single position.** No tremolo, no auto-pan, no wah, no
ring modulator, in any of the 102. This is the block the ticket said would force
option 3 or 4, and it does.

**Option 4 for four of them, option 3 for the fifth.** A tremolo is a gain
modulated by an LFO, an auto-pan is a pan modulated by one, and a ring modulator
is a multiply — three LFOs and three multiplications, which is the narrowest
case the map's standing preference against writing DSP could be argued with, and
this is it. TREM 1 / TREM 2 and PAN 1 / PAN 2 are the same two units at their
two rates, so the whole block is **one LFO and three destinations**.

**WAH comes off the list.** `docs/effects-spec.md` is explicit that it follows
the signal's amplitude, so it needs an envelope follower driving a resonant
filter — not a modulation, a filter design — and nothing owned can be
amplitude-driven from outside. A position with nothing behind it is worse than a
list with five names.

### EFFECT 2 — PHAS 1, PHAS 2, FLANG, CHOR 1, CHOR 2, VIBE

**Option 1, one plugin per position, for five of six.** Owned: `Phaser-DDL`,
`Fix Phaser`, `ADA Flanger`, `Fix Flanger`, `uaudio_brigade_chorus`,
`uaudio_studio_d_chorus`, `Triad Chorus v6`, `bx_bluechorus2`, `Water Chorus` —
two phasers, two flangers and five choruses, which is more than the list needs.

**VIBE has nothing** and is a Uni-Vibe, which is neither a phaser nor a chorus.
It comes off with WAH.

### SPKR / COMP — SMALL, JC, TWIN, ROTARY, COMP 1, COMP 2

**Split, and it is the block with the most owned.** ROTARY is
`uaudio_waterfall_rotary_speaker`, which the map already names, with `Leslie v6`
behind it. COMP 1 and COMP 2 are `uaudio_ua_1176` and
`uaudio_teletronix_la-2a` — the two compressors any keyboard player reaches for,
and both already in the inventory the shell architecture was chosen on.

The three amp voices are the soft spot: `uaudio_dream_amp` and
`uaudio_showtime_amp` are owned, the Ampegs are bass amps, and **no JC-120 and
no Twin**. SMALL, JC and TWIN become whichever two of the owned amps sit closest,
named honestly on the panel, or the list shortens to what is owned. Deferred to
the build, because the choice is by ear and there is nothing to hear yet.

**The rotary's drive depends on its input level**, which the ticket flags:
Waterfall has its own drive control, so the panel's DRIVE reaches that rather
than the input gain, and the dependency is inside the plugin where it belongs.

### DELAY — `uaudio_galaxy_tape_echo`

One unit, option 2, and the map already named it. `bx_delay2500`, `Space Delay
v6`, `Delay Lab v6` and `Pulsar Echorec` are behind it.

### REVERB — ROOM 1, ROOM 2, STAGE, HALL, CATH, SPRING

**Option 1, comfortably.** `uaudio_lexicon_224` covers room, hall and plate
programs on its own; `uaudio_capitol_chambers` and `uaudio_hitsville_chambers`
are the chambers; `uaudio_pure_plate`; `CSR Hall`, `CSR Room`, `CSR Plate`,
`CSR Inverse`, `The Farm Stone Room`; and SPRING is `Dual Spring v6`. Six
positions, more than six units.

### EQUALIZER — bass, freq, gain, treble

One unit, and the map already named `uaudio_pultec_eqp-1a`. `helios_type_69`,
`hitsville_eq` and the whole bx_ console range are behind it.

### What this changes on the panel

Two positions come off — **WAH** from EFFECT 1 and **VIBE** from EFFECT 2 — and
the honesty is the point: the panel has fewer lamps than a Nord and says so,
which is the ticket's own option 3. Everything else keeps its list.

### Not built

Nothing here is code. Every position needs hosting, which is
[18-host-a-plugin.md](18-host-a-plugin.md), and the three written units of
EFFECT 1 need a ticket of their own once there is a chain to put them in.

## Reversed (2026-11-26)

WAH and VIBE are back: the Stage 4 ruling of 2026-08-20 restores them, and the
effects are ported rather than hosted (ADR 0001, ADR 0002). `docs/effects-spec.md`
now reads Nord Stage 4 User Manual v1.6X Edition N, chapter 9.
