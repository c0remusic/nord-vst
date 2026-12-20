# The hosted instrument brings its own effects

Type: grilling
Status: resolved
Blocked by: 10 — resolved 2026-08-18

## Question

Rhodes Anthology ships its own Chorus, Phaser, Delay and Reverb, and the panel
has all four. Ticket 08 opened this and did not take it.

Which one wins, and is it the same answer for every unit?

The three positions, and none is obviously right:

- **The panel drives the instrument's own effects.** One plugin instance, no
  extra hosting, and the effects are voiced for that instrument by the people
  who built it. But the panel's units then mean different things depending on
  which engine the layer holds — `fx2.rate` reaching a Rhodes chorus on one
  layer and a UAD chorus on the other — and a program stops being portable
  between engines.
- **The panel bypasses them and hosts its own.** Every layer's chain behaves
  identically whatever engine feeds it, which is what makes the per-layer
  topology in `docs/effects-spec.md` mean anything. Costs an instance per unit
  per layer, and ticket 08's measurement says the instances are reachable.
- **Split by unit.** Take the instrument's own where it is voiced into the sound
  — a Rhodes without its own tremolo is not a Rhodes — and host the rest.

What this decides downstream: how many plugin instances a program holds, whether
`docs/effects-spec.md`'s chain order survives, and whether a layer's effects
settings mean anything after its engine is switched.

Blocked on ticket 10 because the answer depends on which instrument actually
fills the Piano section — the argument is different for a plugin whose effects
are part of its voicing than for a bare sample library.

## Resolved 2026-08-18 — split by unit, and the line is voicing against chain

Ticket 10 settled what fills the section: **KORG SGX-2** for the acoustic piano
and **KORG EP-1** for the electric, both hosted, both publishing their whole
control set. That is what this ticket was waiting on, and it makes the argument
concrete rather than general.

**The third position, and the line is not "which sounds better".** An
instrument's own effect stays when it is part of the *voicing* and goes when it
is part of the *chain*:

- **Stays.** EP-1's `Preamp Volume`, `Preamp Vibrato Intensity`, `Preamp
  Vibrato Speed`, `Preamp Treble`, `Preamp Bass`, `Amp/Cabinet Enable`,
  `Amp/Cabinet Drive`. A Wurlitzer without its preamp vibrato is not a
  Wurlitzer — the vibrato sits in front of the pickup on the instrument itself,
  and the same is true of the Rhodes' own amp. Rhodes Anthology's `Amp Type`,
  `Mic Type` and `Drive` are the same class.
- **Goes.** Everything downstream of that: EP-1's and SGX-2's `FX1 AutoRev`,
  `FX1 BlkChor` and the rest of their racks, and Rhodes Anthology's EQ, chorus,
  phaser, delay and reverb. Bypassed, and the panel's own chain runs instead.

**Why the line is there.** The per-layer topology in `docs/effects-spec.md` only
means something if a layer's chain behaves identically whatever engine feeds it.
`fx2.rate` reaching a Rhodes chorus on one layer and a UAD chorus on the other
is not a chain, it is two — and a program stops being portable between engines,
which ticket 14 just made a program's whole point. A preamp is not in the chain;
it is in the instrument.

### What it decides downstream

- **Instances per program**: one instrument per section, plus the panel's own
  chain per layer. The instrument's rack is bypassed rather than removed — a
  bypassed unit costs a parameter write and no audio.
- **`docs/effects-spec.md`'s chain order survives**, because nothing of the
  instrument's is inside it.
- **A layer's effects settings mean the same thing after its engine is
  switched**, which is the property that was at stake.

### Not built

Nothing here is code yet. The bypass is a parameter write on a hosted plugin,
and hosting is [18-host-a-plugin.md](18-host-a-plugin.md).
