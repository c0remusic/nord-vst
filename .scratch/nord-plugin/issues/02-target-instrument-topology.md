# Target instrument topology

Type: grilling
Status: superseded

## Question

Electro or Stage?

They are not the same rack and it is not a preset difference:

- **Stage 4** splits Rotary, Amp Sim and Compressor into separate blocks, runs
  three layers, and puts a full effects chain on every layer - six instances of
  every effects unit per program.
- **Electro** merges Rotary, Amp Sim and Compressor into one "Speaker/Comp"
  block and has a simpler section layout.

The choice fixes the panel, the number of effect instances, and the routing
model. The parameter model and all panel work sit downstream of it.

## Answer — Electro, on the grounds the user actually named

The user's input, 2026-08-14: *"electro ou stage je m'en fiche, du moment que la
section effet est pareille. Ce qui m'importe c'est le design du plugin
ressemble à un vrai synthé hardware nord."*

**One half of that condition cannot be met, and the other half decides the
ticket outright.**

### The effects sections are not the same. Electro's is simpler.

Compared from the Electro 6 panel artwork against the Stage 4 parameter model
ticket 06 extracted from the binary:

| block | Nord Stage 4 | Nord Electro 6 |
|---|---|---|
| Mod 1 | A-PAN, TREM, RM, A-WAH, WAH, **PUMP** | PAN1, PAN2, TREM1, TREM2, WAH, RM |
| Mod 2 | PHAS, FLANG, CHOR, VIBE, **ENS, SPIN** | PHAS1, PHAS2, FLANG, CHOR1, CHOR2, VIBE |
| Amp / Speaker | Amp Sim/EQ **separate** from Comp; off, TWIN, JC, SMALL, TO ROTARY, LP FILTER, HP FILTER | **SPKR/COMP merged**; TWIN, JC, SMALL, ROTARY, COMP |
| EQ | treb / mid / bass / freq / drive, inside Amp Sim | **standalone** Bass / Freq 200–8K / Gain / Treble |
| Delay | + filter type LP/HP/BP, + effects ENS/VIBE/CHOR/FLAM/SPACE | tempo, feedback, dry–wet, ping pong, tempo tap |
| Reverb | 6 types: SPRING, BOOTH, ROOM, STAGE, HALL, CATH, + dark/bright | 3 types: HALL, STAGE, ROOM, + Bright |
| **instances** | **six** — 1 organ-global, 2 piano, 3 synth | **one**, shared |

Every even algorithm on the Stage carries an odd "variation" twin (ticket 06),
and the Electro exposes its variants as separate selector positions instead.
They are the same *chain* — two modulation slots, amp/speaker, compression, EQ,
delay, reverb — with different algorithm sets and a different instance count.

So "as long as the effects section is the same" is not satisfiable by choosing.
What *is* true: **the Electro's effects section is materially simpler and is a
single shared instance**, which is the right shape for a two-section instrument.
Six per-layer instances only make sense on a three-layer synth.

### The design condition decides it, and decides it hard

```
Electro 6    ORGAN | PIANO | PROGRAM | SAMPLE SYNTH | EFFECTS
Stage 4      ORGAN | PIANO | PROGRAM | SYNTH/EXTERN | LAYER EFFECTS
```

This project is Piano + Sample + Effects. Organ and VA synth are out of scope.

- On the **Electro**, everything wanted lies to the right of the Organ, and the
  Sample Synth section is one of the wanted parts. **One straight cut at the
  left edge yields the entire scope contiguous, seam-free** — a real Nord panel
  with its left end trimmed. Ticket 07 measured the result at **2.54 : 1**,
  which fits a plugin window, from vector artwork that renders to 5081 × 1999 px
  at 1200 dpi and higher on demand.
- On the **Stage**, the effects are at the far right with the Synth section
  between them and Program. Removing Organ and Synth leaves two non-adjacent
  fragments with a synth-shaped hole. Closing that gap means compositing across
  a seam — and a seam is exactly what stops a panel looking like real hardware.

Given that looking like real Nord hardware is the stated priority, the Stage
route contradicts the priority and the Electro route satisfies it for free.

**Decision: Nord Electro 6.**

### What this costs, stated plainly

- **`docs/effects-spec.md` was rewritten from the Stage 4 manual.** It now
  describes the wrong instrument's effects and needs redoing against the
  Electro 6 manual, which is on disk.
- **Ticket 06's parameter model is Stage 4 and does not transfer.** It came from
  OpenNord's `src/lib/ns4` offset map; that tree carries `ns2`, `ns3` and `ns4`
  decoders — the Stage line — and no Electro module. There is no equivalent
  binary model for Electro to be had.
- **That loss is smaller than it looks, because of ticket 04.** The parameter
  model's stated value was collapsing the importer to an identity function so
  Nord programs could be read. With no access to a Nord and the `.npno` audio
  unreadable, importing Nord programs to reproduce Nord sounds is not on the
  table. What survives from ticket 06 is general knowledge — the chain shape,
  the 7-bit/8-bit-morph convention, the algorithm × variation pattern — which
  transfers as understanding even though the offsets do not.
- **The Morph destination work in ticket 05 is Stage-derived too** and needs the
  same caveat.

### What it buys

The panel problem is solved rather than estimated: a real, straight-on, vector
Nord panel covering exactly this project's scope, at unlimited resolution, with
no compositing. That was the load-bearing item after ticket 01 struck Morph from
the justification — the panel is the entire remaining case for building this,
and it is now the part that is finished first rather than the risk.

The user named "nord stage/electro" together at the outset and has not been
asked to separate them since the scope narrowed to Piano + Sample.

## Revised 2026-08-15: the instrument is a hybrid, deliberately

The Electro was chosen above for one reason — **panel contiguity**. On the
Electro 6 the wanted sections run Piano | Program | Sample Synth | Effects, so
cutting the organ leaves the scope contiguous with no seam; on the Stage 4 the
Effects sit beyond an out-of-scope Synth section, which would have meant
compositing two non-adjacent pieces.

**That argument was about cropping an image, and the panel is no longer a
cropped image.** A control vocabulary arrived that draws every element in code
(`ui-mockup/`), and drawing dissolves the constraint entirely: a layout can put
any section anywhere, because nothing is being cut out of a photograph.

So the exclusivity goes with it. What survives from each side:

- **From the Electro**: the effects model in `docs/effects-spec.md` — one
  instance of each unit carrying a SOURCE assignment, rather than a full chain
  per layer. That decision stands on its own merits and is unaffected.
- **From the Stage**: a **mixer with per-engine level faders**. The repository
  was already hybrid without admitting it, since ticket 06's parameter model
  came from Stage 4 programs while the effects spec came from the Electro 6
  manual.

**The faders stay, and the caveat is resolved rather than tolerated.**
`ui-mockup/README.md` flags them as outside Electro vocabulary, "moving the
reference towards a stage piano". With two engines to balance while playing,
that is the right move: a fader has a long throw, reads from a distance and can
be found without looking. The Electro uses Level knobs because a drawbar organ
eats the panel space — a constraint this instrument does not have. The preview's
own note puts it exactly: *playing levels — the only controls the musician
touches during a piece.*

### And the effects come from the Stage as well

Decided the same day, and the reason is stronger than "richer".

**Layering is the point of the mixer.** The faders exist so Piano and Sample
stack and blend, and a blend is only musical if each layer keeps its own
treatment — a Rhodes with its tremolo under Mellotron strings with their reverb,
both sounding, balanced on the faders.

The Electro cannot express that. Its single instance per unit carries a SOURCE
assignment, which is a **switch**: tremolo on the Rhodes *or* on the Mellotron,
never both. `docs/effects-spec.md` had recorded this as a limit "to be designed
around rather than worked around". The Stage's per-layer chains remove it rather
than accommodate it.

It is also better provided on every unit:

| unit | Electro 6 | Stage 4 |
|---|---|---|
| Mod 1 | PAN1/2, TREM1/2, WAH, RM | A-PAN, TREM, RM, A-WAH, WAH, **PUMP**, each with a variation |
| Mod 2 | FLANG, CHOR1/2, PHAS1/2, VIBE | PHAS, FLANG, CHOR, VIBE, ENS, **SPIN**, each with a variation |
| Amp/EQ | TWIN, JC, SMALL, ROTARY, COMP | plus **LP FILTER**, **HP FILTER** |
| Delay | tempo, mix, feedback, ping-pong | plus **LP/HP/BP filter** and **ENS/VIBE/CHOR/FLAM/SPACE** |
| Reverb | five types | **six**, plus dark/bright |
| Morph | absent from the Electro entirely | **ten destinations per instance** |

**This puts ticket 06 back on target.** Its field-level parameter model — 406
parameters, 883 bit spans with no collisions, extracted from `.ns4p` binaries —
was set aside as off-target when the Electro was chosen. It is the model of the
architecture now adopted, and applies directly.

Cost: two chains where there was one, so twice the hosted plugin instances.
Ticket 08 measured those plugins and they publish their full control sets, so
the cost is instances rather than reachability.

## Superseded 2026-08-18 — the instrument this answers for is not the one being built

Audited on the user's instruction to check the closed tickets were *entirely*
resolved. This one is not: its answer is **Electro**, and the project has not
been building an Electro since 2026-08-15.

What changed, from `CLAUDE.md`:

> L'Electro avait été choisi le 2026-08-14 pour la contiguïté de son panneau —
> une découpe, pas un raccord — et ce motif est mort le 2026-08-15, quand le
> vocabulaire s'est mis à dessiner chaque élément en code. Les effets viennent
> du Stage, une chaîne par couche ; depuis le 2026-08-17 la référence de design
> est le **Nord Stage 4**.

**The ticket's reasoning survives its own conclusion**, which is why this is a
supersession and not a reversal. Its table of the two effects sections is still
the measurement the panel's blocks are drawn from, and its finding that "as long
as the effects section is the same" cannot be satisfied by choosing is what
forced the hybrid. What died is the single ground it decided on — panel
contiguity, a crop rather than a composition — and it died the day the panel
started being composed in code.

The target now: a deliberate hybrid. Stage 4 as the design reference over four
photographs, the Electro's effects complement from `docs/effects-spec.md`, one
chain per layer, and the control list this project's own.
