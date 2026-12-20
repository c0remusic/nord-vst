# Program model scope

Type: grilling
Status: resolved

## Question

How much of Nord's program model does a plugin in a DAW actually need?

The hardware's shape: the Electro stores **416 programs in 26 banks of 16**,
four to a page, with Live Mode as a separate auto-saving state. The Stage adds
its own preset libraries per section on top of that.

A plugin's host already owns most of what that model exists for. The DAW saves
the plugin's state with the project, offers its own preset browser, and
automates program changes. Reproducing 26 banks inside a plugin that a host is
already versioning is either faithful or redundant, and which one it is has
never been argued.

The panel has already committed to a shape without the argument being had, which
is the reason to have it now: `.scratch/nord-plugin/design/v24-layout.png` draws
**eight program buttons plus PAGE**, a PROGRAM knob, STORE and STORE AS, and a
PRESET LIBRARY box with PIANO and SYNTH. That is a guess taken from the
photographs, not a decision.

Resolve:

1. How many programs, in how many banks, and whether banks exist at all.
2. Whether STORE writes into the plugin's own store or asks the host to.
3. What Live Mode means when the host is already auto-saving — a mode, or
   nothing.
4. Whether the per-section preset libraries are a separate thing from programs,
   as they are on the Stage, or the same thing.
5. Whether a program is portable between machines, which decides whether it
   references hosted plugin state by value or by name.

Point 5 reaches furthest: a program that stores its hosted plugins' state by
value is self-contained and large; one that stores it by name breaks when the
plugin is not installed. Tickets 11 and 12 decide how many hosted instances a
program even holds, but they do not decide this — it can be settled first.

## Resolved 2026-08-18 — a program is a file, and there are no banks

### 1. No banks, and as many programs as the store holds.

The panel deleted PROGRAM 1..8 on 2026-08-18 and put a browser where they were.
**A bank is a navigation idea, and a browser is what replaced the thing it was
there to navigate** — 26 banks of 16 exist on hardware because sixteen buttons
and a page control are the whole interface. Programs are files in a directory,
exactly as the samples already are, and there are as many as the directory
holds.

### 2. STORE writes the plugin's own store.

The host already saves this plugin's state with the project, so a STORE that
asked the host to do that again would be a button for something already
automatic. STORE exists for the other thing — **recalling a program in a
different project** — and only a file the plugin owns can do that.
`programDirectory()` sits beside the content, `.nordprog`, written on demand.

The bytes are the same ones `getStateInformation` hands the host. A program
that saved a different shape would be two state formats to keep in step, and
the second would rot.

### 3. Live Mode is nothing here, and the cap came off.

It exists on hardware so the last state survives a power cut with no explicit
save. A DAW saves the plugin's state with the project, so there is nothing left
for the cap to mean. **MODE and LAYER SCENE are off the panel** — SHIFT / EXIT
was a modifier for reaching menus without a mouse, and LAYER SCENE is the
Stage's four-scene feature on an instrument with two layers per section and no
scenes.

`program_more()` is kept as a function returning nothing, because `filled` is
the mode that asks *what else does the Stage carry here* and "nothing this
project can use" is worth being able to read.

### 4. A section preset is one section's sound; a program is the whole panel.

They are different things and PRESET LIBRARY is what says which the browser is
walking: **SYNTH held browses the sample library, otherwise the browser walks
the programs**. That gives those two caps a job they did not have and makes the
browser the single place a sound or a program is chosen, which is what deleting
PROGRAM 1..8 committed to.

### 5. By value for what this plugin owns; by name for what it hosts.

A program stores its own parameters by value — that is the round trip tested
below. Hosted plugin state, when there is any, goes **by name plus the host
plugin's own state blob**: a reference alone breaks when the plugin is missing,
and there is no way to store a third-party plugin's sound by value except by
asking it for its blob. **Deferred to ticket 08**, which has to build hosting
before there is anything to store.

### What is built and tested

`tests/program_store_test.cpp`: set a control of each kind off its default,
store, and load into a **fresh processor** — the case that matters, because
loading into the one that saved could pass while carrying state in members the
file never held. Every parameter comes back, and loading a program that is not
there fails rather than throws. The test writes to a temporary directory of its
own and never touches the store beside the content.

### One consequence outside the ticket

Taking MODE and LAYER SCENE off left a 465 x 70 mm hole, 26 % of the PROGRAM
band. The browser is what fills it, and legitimately: this ticket just made it
the only thing that chooses a program, over a directory whose rows are the
library. Swept at 360, 480, 560 and 640 mm wide — **560 x 132 closes the hole**
and leaves one on the whole panel, SYNTH's. 640 closes the same hole and costs
another 18 mm of sheet.

    978 x 422 mm, two holes  ->  978 x 458 mm, one

## Comments

2026-12-13: point 1 reopened by `.scratch/patch-nav/spec.md`, decision 2. The rack puts PAGE and BANK back on the panel, so programs are addressed again as bank A–H, page, position, read from each file's CBIN header; banks are per source.
