# Morph scope

Type: grilling
Status: superseded

## Question

Is Morph in, and covering which destinations?

The terms changed once the manual was read, and both directions matter:

- Morph is **not** "any parameter". It is a fixed list. Within this scope that
  is nine effects destinations - Mod 1 Rate and Amount, Mod 2 Amount, Delay
  Tempo, Delay Feedback, Delay Dry/Wet, EQ Mid or Filter Freq, Drive Amount,
  Reverb Dry/Wet - plus Layer Level.
- For the **Piano section the only morph destination is Layer Level**, which is
  the mixer fader made continuous. The instinct that "the mixer is enough" was
  therefore substantially right for the piano.

So the real question is narrower than the one already argued: Morph here is an
**effects** feature. Does it earn its place when the effects are hosted plugins,
where every destination must be hand-mapped to a third-party parameter that can
move between plugin versions?

The earlier four-day estimate assumed a native parameter model. Over hosted
plugins the cost is different and probably higher. Ticket 08 informs this.

## Live's Macro Controls are already this

Checked against the Live manual on 2026-08-14. A Macro Control is "a bank of
knobs, each capable of addressing any number of parameters from any devices in a
Rack", and the manual's own phrase for the use case is "defining exotic,
**multi-parameter morphs**". The Mapping Browser lists each mapping with **Min
and Max ranges**, editable at any time and "quickly **inverted**" from a context
menu.

One source, many hosted-plugin parameters, each with its own range and
direction. That is signed-depth modulation over hosted plugins, shipped, with a
management UI — in software the user already owns.

So the argument that Morph is the irreplaceable differentiator was wrong twice
over: wrong about its scope (a fixed ten-entry list, not any parameter), and
wrong about its uniqueness. Resolve this ticket knowing that.

**Hard constraint from the same source**, which applies to every route: "certain
plug-ins do not 'publish' all of their parameters" to a host, and unpublished
parameters "cannot be added" to the host's panel. Ableton has a dedicated
knowledge-base article about it. No amount of work in this repo can reach a
parameter a plugin does not expose, so the destination set has to be checked
against the actual plugins before it is designed around.

## Correction before this is grilled — two of the premises above are false

Ticket 06 read the stored format on 2026-08-14 (OpenNord's generated offset map,
406 parameters, bit-exact). Three statements in this ticket do not survive it,
and grilling the ticket as written would grill the wrong question.

**"Nine effects destinations" is wrong, and so is the list.** There are **ten**
morphable destinations per FX instance, identical in all three engine groups:

```
Mod 1 rate        Mod 1 amount      Mod 2 rate        Mod 2 amount
Amp sim/EQ freq   Amp sim/EQ drive  Delay tempo       Delay mix
Delay feedback    Reverb amount
```

**Mod 2 Rate is morphable and was omitted.** **EQ Mid is not morphable** —
`FX amp sim/EQ mid` has no wheel, A.T. or pedal companion in the format; the
morphable EQ destination is **freq**.

**"For the Piano section the only morph destination is Layer Level" is false.**
Group `p` carries **eleven** morphable parameters per piano layer — volume plus
all ten above — across two layers. The conclusion drawn from it, that "the mixer
is enough was substantially right for the piano", has no support in the format.

**"A fixed ten-entry list, not any parameter" understates it by a factor of
five.** Across the whole program: **53 distinct morphable parameters, 118
instances, 354 stored morph fields**, each an 8-bit signed offset centred on
127, from three independent sources (wheel, aftertouch, control pedal). Morph is
much closer to "every continuous value" than to a short fixed list.

**What survives.** Morph is still not unique — Live, Gig Performer and Cantabile
all ship signed-depth multi-parameter modulation of hosted plugins (ticket 01),
so it cannot carry the argument for building this. And the published-parameter
constraint above is untouched and still decides the whole shape.

**So the question to grill is not "is Morph in".** It is: *given ten hosted-FX
destinations per instance, six instances, and a plugin set that may not publish
what those destinations need, is any of it reachable at all?* Ticket 08 measures
that, and this ticket cannot be settled before it.

## Answer — the ticket dissolves. The Electro 6 has no Morph.

Checked 2026-08-14 against both manuals, by word count:

| manual | occurrences of "morph" |
|---|---|
| Nord Stage 4 v1.6X | **102**, across 30 pages |
| **Nord Electro 6 v2.6x** | **0** |

Ticket 02 settled the target as the Electro 6. **Morph is a Stage-line feature
and does not exist on the instrument this project reproduces.** There is no
scope to decide, no destination list to argue over, and no hosted-parameter
mapping problem to solve. The ticket is answered by the instrument choice.

### What the Electro has instead, and it is far smaller

The Electro's whole expression story is **per-section pedal routing**, two
switches per section:

- **SUSTPED** (`Shift` + Octave Up) — activates an attached sustain pedal for
  that section.
- **CTRLPED** (`Shift` + Octave Up) — assigns an attached control pedal as
  **volume control** for that section.

Both exist independently on the Piano section and the Sample Synth section.
There is one more, in the effects: **CTRLPED on Effect 1** (`Shift` + Effect 1
selector) routes the control pedal into that unit — controlling *amount* for
Tremolo and Pan, which has no panel control at all, and mirroring the knob for
Wah and RM.

That is the complete list. A control pedal doing section volume, and one pedal
route into one effect unit. Against 53 morphable parameters and 354 stored morph
fields on the Stage, this is a different order of thing entirely.

### Two things worth keeping from the argument this ticket had

**The published-parameter constraint survives and still decides the
architecture.** It was never really about Morph. Ticket 08 measured it: UAD
effects publish their full control sets, and a virtual instrument published a
single parameter. That constraint applies to any panel control reaching any
hosted plugin, morph or not.

**The corrections recorded above were right, and are now about a different
instrument.** The ten-destination list, the omission of Mod 2 Rate, EQ Mid not
being morphable, the eleven morphable parameters per piano layer — all verified
against the Stage 4 binary in ticket 06 and all still true of the Stage 4. They
simply no longer describe what is being built. That work is documentation of
Nord's internals, not specification of this plugin.

### The irony, recorded deliberately

Ticket 01 was framed on Morph being the one thing nothing else does, and was
resolved by showing three products already do it. Ticket 06 then measured Morph
five times wider than the map claimed. This ticket existed to decide its scope.
**The instrument decision removed the feature.** Worth remembering the next time
a single feature carries the argument for a project: the cheapest way to settle
a long dispute about a feature's scope turned out to be choosing the hardware
that does not have it.

## Superseded 2026-08-18 — by ticket 13, and on the same ground as ticket 02

Audited with the closed tickets. This one dissolved Morph by saying *"Ticket 02
settled the target as the Electro 6"* and that the Electro has no Morph. Ticket
02 is superseded, so the premise is gone.

The measurement in it stands and is not repeated in 13: the word count over both
manuals — 102 occurrences against 0 — is what says Morph is a Stage-line
feature, and that is now an argument *for* it rather than against, the reference
having moved to the Stage 4.

[13-morph-back-in-scope.md](13-morph-back-in-scope.md) is where it is decided.
