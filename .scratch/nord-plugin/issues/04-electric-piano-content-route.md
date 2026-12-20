# Electric piano content route

Type: grilling
Status: resolved
Blocked by: 03

## Question

Where does the electric piano audio actually come from?

The stated condition is Nord's own EP sounds, with substitutes explicitly
refused. Three routes exist and one must be chosen:

- **Crack the `.npno` audio codec.** Unbounded. A community project attempted it
  and stopped. Ticket 03 establishes how far the existing decoder gets.
- **Sample a real Nord's audio output.** Bounded and known to work - and better
  than raw samples would be, since the Nord EP character lives substantially in
  the engine, which renders it for you. Gated on physical access to hardware.
  `docs/capture-plan.md` is already written against this.
- **Redraw the requirement.** Only if the user chooses to; refused twice

## Answer

Settled 2026-08-14 by the user: **"Je n'ai pas accès à un Nord."**

That closes both routes at once, and it closes them for the same reason.

**Route 1, crack the `.npno` codec — closed.** Ticket 03 measured how far the
existing decoder reaches: nowhere. The NW1 block framing is absent at all
3.1 million aligned offsets of a 12 MB file, and the body is compressed rather
than encrypted, so the wall is an undocumented framing. Every published way past
it needs the hardware: OpenNord's own list is a JTAG dump, a DSP RAM capture, an
instrumented boot, or a community drop — and its `NPNO-RECORDING-RECIPE.md`
needs someone to play five named root notes on a Nord with a CP80 loaded into a
line out, so the correlation attack can find the block-header layout.

**Route 2, sample a real Nord — closed by the same sentence.** It was always
gated on physical access. Ticket 03 established it *dominated* route 1: same
prerequisite, less work, and it renders the engine — the pedal-up and pedal-down
layers, release samples, pedal noise and velocity crossfades that
`docs/references.md` argues are most of where the Nord EP sound actually lives.
Dominating a dead route is worth nothing when the shared prerequisite is what is
missing.

**So the electric piano content requirement, as stated, cannot be met.** Not
"expensive", not "unbounded" — unreachable with what is on hand. The 26 `.npno`
files in Downloads are the sounds, they are simply not readable, and nothing in
this repo or in the community can read them without an instrument to measure
against.

### What this does not close

**The Sample section is unaffected and is in good shape.** `.nsmp` decodes,
verified three ways, and now emits playable SFZ with the keyboard layout
correct — see ticket 09. The Nord Sample Library is a free public download
needing no hardware. Half the content requirement is met.

It is only the **Piano/EP half** that is walled, and specifically the `.npno`
audio codec.

### The decision that is now the user's, and only theirs

The map records that substitutes were offered three times and refused, and that
re-proposing them wastes a turn. This ticket does not re-propose them. It
reports where the wall stands, which is what `CLAUDE.md` asks for.

But the choice has changed shape. It is no longer *Nord content versus
substitutes* — that comparison assumed Nord content was reachable at some price.
It is now:

1. **No Piano section**, and the plugin is a Sample section plus effects.
2. **A Piano section fed by something other than Nord's EP samples.**
3. **Park it** until hardware access exists — a borrowed instrument, a shop
   visit with a recorder, or someone else's `.npno` crack. The recording recipe
   is written and takes minutes with an instrument in front of you.

Nothing here recommends among those. Option 3 is the only one that keeps the
original requirement intact, and it costs nothing to hold open.
  already and not to be re-proposed unasked.

This is the blocking decision of the whole map. Until it resolves, the plugin
has a Piano section with nothing to put in it.
