# Map: Nord workflow plugin

Labels: `wayfinder:map`

> **The panel's rework has its own map, 2026-08-20.** The user ruled the panel
> reproduces the **Nord Stage 4** as a 3D-perspective render, control positions
> calqued from the manual's flat vector artwork. That effort is chartered
> separately at [`.scratch/stage4-3d/`](../stage4-3d/map.md); the panel numbers
> in this map's decision log (633 x 684 portrait, the one-knob effect units) are
> the state before it and are not the current panel. This map's own panel items
> stay as the record of how it got here.

## Destination

A specification complete enough to build from — every decision made, nothing
left to decide — for a personal, never-distributed plugin reproducing the
**Nord Electro 6** workflow over two sections, Piano and Sample, with sound
coming from Nord's own decoded content plus hosted plugins rather than from DSP
written here.

The map is done when someone could sit down and build it without another
decision needing to be made.

> **Where the destination actually stands, 2026-08-14.** Every ticket except
> 08 is resolved. The argument that opened this map is settled and the target
> instrument has changed, so the framing above is the current one rather than
> the original.
>
> **Why build it, in one paragraph.** Not Morph — that argument collapsed twice
> and then evaporated. Gig Performer, Cantabile and Live all ship signed-depth
> multi-parameter modulation of hosted plugins (ticket 01), and the Electro 6
> does not have Morph at all (ticket 05). What no product gives is **a Nord
> panel** — a user-supplied panel image with working controls on it, which a Gig
> Performer developer states flatly cannot be placed on a rack panel — and
> **running as a plugin inside a DAW**. That residue, plus the Nord program
> model, is the whole case. The user's own priority, stated directly, is that
> the plugin look like real Nord hardware, which is the same thing said from the
> other side.
>
> **The panel was the load-bearing risk and it is now the finished part.**
> Ticket 07 found straight-on **vector** panel artwork in the Electro 6 manual,
> rendering to 5081 × 1999 px at 1200 dpi with room above, and cropping to
> **2.54 : 1** — Piano, Program, Sample Synth and Effects contiguous, no seam,
> the Organ cut off at the left edge. This is the reason the target is the
> Electro and not the Stage, whose effects sit beyond an out-of-scope synth
> section.
>
> **The hosting risk is closed** (ticket 08). Every plugin this project plans to
> host publishes its full control set — UAD effects at 44, 12 and 8 parameters,
> and **Rhodes Anthology at 41**, including Timbre, Vel. Curve and Pedal Noise.
> The published-parameter ceiling is real and was hit exactly once, by a Nord
> Lead emulation that belongs to the out-of-scope VA synth section.
>
> ⚠️ **One risk remains, and it is content rather than architecture.**
> **The electric piano content is unreachable** (ticket 04). The user has no
> access to a Nord, and every route to the `.npno` audio — codec attack or
> sampling — needs one. The Sample half is healthy and now playable as SFZ; the
> Piano half has no source. Three options are open — drop the section, feed it
> otherwise, or park it until hardware access exists — and all three are the
> user's to take.

## Ceiling on the whole architecture

Ableton documents that **certain plugins do not publish all of their parameters**
to a host, and that unpublished parameters cannot be reached — with a dedicated
knowledge-base article on working around it. Some only surface a parameter once
its value has actually been moved.

No work in this repo reaches a parameter a plugin does not expose. The control
set the Nord panel needs must therefore be checked against the real plugins
before it is designed around, not after. Ticket *Plugin hosting prototype*
carries the measurement.

**Measured 2026-08-14, and it splits cleanly.** UAD effects publish everything:
44 parameters on the SSL E Channel Strip, 12 on the Distressor, 8 on the 1176 —
complete control sets, nothing hidden. **A virtual instrument on the same
machine published one parameter, `Device On`.** Live classes both as
`PluginDevice`, so it is the plugin's choice rather than the host's. The effects
half of the shell architecture is cleared; the instrument half is not, and
Rhodes Anthology is the read that decides it. One branch is untested and matters:
the Live manual says some plugins surface parameters only once moved, which
would turn "unreachable" into "needs warming up".

## Notes

**Domain**: audio plugin development. JUCE 9 + clap-juce-extensions, C++20,
Windows. The same stack and discipline as `C:\dev\tuple-vst` (pinned tags,
RTSAN, third-party licences tracked) — though this effort is personal and never
distributed, so licence compatibility is not a constraint on it.

**Consult each session**: `docs/effects-spec.md` (the effects section, rewritten
2026-08-14 **from the Nord Electro 6 manual** — the earlier Stage 4 version is
wrong for this target in almost every structural respect), `docs/references.md`
(file formats, what decodes and what does not, verified NW1 findings, and the
`map` section layout), `docs/capture-plan.md` (**contingency only** — ticket 04
closed the sampling route for want of hardware access; it also overlaps
`C:\dev\patchprint` substantially and should not be built out independently).

**Tools in the repo**: `tools/nsmp_decode.py` (NW1 decode to WAV),
`tools/nsmp_to_sfz.py` (`map` section to playable SFZ),
`tools/npno_probe.py` (measures how far the decoder reaches on `.npno`, and
whether a body is compressed or enciphered).

**Instrument available**: `C:\dev\tuple\tools\live-mcp\` is a full MCP bridge to
Ableton's Live Object Model — generic read and write, six tools, 31 tests. It is
scoped to the `tuple` project, so its MCP tools do not load in a session rooted
elsewhere; `node tools\live-mcp\probe.mjs ping` from `C:\dev\tuple` talks to the
same socket without the MCP layer. Prerequisites: Live open, `TupleMCP` selected
in a Control Surface slot. **No undo** — reads are safe, writes belong on a
disposable set. This makes most of the hosting prototype answerable empirically,
on the real plugins, before any C++ exists.

**Standing preference**: the user cuts scope at nearly every turn and has never
once cut toward "I want to write the DSP myself". Treat proposals to add DSP
work with suspicion; treat proposals to remove it as probably right. The Morph
exception is closed: it was argued that removing Morph would hollow out the
product, then ticket 06 measured it *five times wider* than the map claimed,
then ticket 05 showed the Electro 6 does not have it at all. The preference held;
the one argument ever raised against it did not.

**Stated priority, in the user's own words (2026-08-14)**: *"Ce qui m'importe
c'est le design du plugin ressemble à un vrai synthé hardware nord."* This is
the acceptance criterion the panel work answers to, and it is what decided the
target instrument in ticket 02.

**Hard requirement stated by the user**: Nord's own sample banks and Nord's own
electric piano sounds. Substitutes were offered repeatedly and refused
explicitly. Do not re-propose them.

## Decisions so far

- [Organ section is out of scope](issues/) — user stated directly; a tonewheel
  engine plus Leslie is months of work for a section they do not want
- [VA synth section is out of scope](issues/) — discoDSP Discovery Pro, already
  installed, is a Nord Lead emulation and covers it
- [Sample section stays in, playing sample content](issues/) — chosen over
  dropping the third section entirely; in a shell architecture a section costs
  about a day, so dropping it would have saved nothing and lost half the
  content requirement
- [Architecture is a shell hosting existing plugins, not a monolith](issues/) —
  settled by inventory: the user already owns UAD Waterfall, Rhodes Anthology,
  Lexicon 224, Capitol Chambers, Galaxy Tape Echo, LA-2A, 1176, Pultec, Manley.
  Every block in the effects spec is covered better than it could be written
  here, which makes writing DSP for this project indefensible
- [No existing host already does this, but Morph is not why](issues/01-gig-performer-already-does-this.md)
  — Gig Performer, Cantabile and Live each ship signed-depth multi-parameter
  modulation of hosted plugins, so Morph is struck from the justification. What
  none of them ships is a user-supplied panel image with controls placed on it
  (a Gig Performer developer: *"No, it does not"*), or running as a plugin
  inside a DAW. **The panel is the entire remaining case for building this**,
  which promotes ticket 07 from downstream detail to load-bearing
- [**Morph is out — the Electro 6 does not have it**](issues/05-morph-scope.md)
  — "morph" appears **102 times in the Stage 4 manual and 0 times in the Electro
  6 manual**. The feature that framed ticket 01, that ticket 06 measured at 53
  morphable parameters and 354 stored fields, and that this ticket existed to
  scope, is a Stage-line feature absent from the target. The Electro's whole
  expression model is per-section **SUSTPED** and **CTRLPED** switches — control
  pedal as section volume — plus one pedal route into Effect 1. The
  published-parameter constraint survives the dissolution and still decides the
  architecture; it was never really about Morph
- [`docs/effects-spec.md` rewritten for the Electro 6](../../docs/effects-spec.md)
  — from chapter 8 of its manual. The architecture is the opposite of the Stage
  4's: **one instance of each unit, carrying a SOURCE assignment** (Organ /
  Piano / Sample Synth) rather than one chain per layer. So Effect 1 cannot
  process Piano and Sample at once, and that constraint has to be designed
  around rather than engineered away — a rack with one effect per engine would
  be easier and would not be the Nord workflow. Reverb is the sole global unit.
  Six units total against the Stage's six full chains: a much smaller surface.
  Three parameters have **no panel control** (Effect 1 amount, pedal only;
  Effect 2 DEEP, binary; Delay feedback, a four-position button), and two
  crucial behaviours are not parameters at all — the WAH's envelope following
  and the Rotary drive's dependence on input level
- [**The shell architecture is cleared — every planned plugin publishes what it needs to**](issues/08-plugin-hosting-prototype.md)
  — measured in Live on the user's own plugins. UAD effects publish their full
  control sets (SSL E Channel Strip 44, Distressor 12, 1176 8), and **Rhodes
  Anthology publishes 41** — Timbre, Vel. Curve, Pedal Noise, Amp Type, Mic Type,
  its whole EQ and effects chain. Nothing a Nord panel needs is hidden. The
  ceiling is real: **NodalRed2x publishes one parameter, `Device On`** — but it
  is a Nord Lead emulation, so it belongs to the VA synth section that was ruled
  out at the start. **The only plugin that hits the ceiling is the one this
  project does not host.** Opens a routing question: Rhodes ships its own
  Chorus, Phaser, Delay and Reverb, duplicating the Electro's effects section
- [**Target is the Nord Electro 6**](issues/02-target-instrument-topology.md) —
  decided on the user's own priority, that the plugin look like real Nord
  hardware. The Electro's section order puts everything in scope to the right of
  the Organ, so one straight cut yields a **seam-free, contiguous** panel; the
  Stage puts its effects beyond the synth section, so the same cut leaves a hole
  that must be composited across. The user's other condition — "as long as the
  effects section is the same" — **cannot be met**: the two differ in algorithm
  sets, in whether Comp is merged with Amp Sim, in reverb type count, and above
  all in instance count (Stage six, Electro one shared). Electro's is simpler
  and the right shape for two sections. Cost: `docs/effects-spec.md` and ticket
  06's parameter model are both Stage 4 and do not transfer
- [**The electric piano content requirement cannot be met**](issues/04-electric-piano-content-route.md)
  — the user has no access to a Nord. Both routes needed one: the codec attack
  through JTAG, a DSP RAM capture or a recording-correlation, and sampling
  through the instrument itself. Not expensive — unreachable. **The Sample half
  is unaffected and healthy** (`.nsmp` decodes, SFZ emits, the library is a free
  download). The open choice is the user's alone: no Piano section, a Piano
  section fed by something else, or park it until hardware access exists
- [**The panel image exists, is vector, and the crop is clean**](issues/07-panel-image-obtainable.md)
  — no photograph needed. Both manuals carry straight-on **vector** panel
  artwork; the Electro 6 overview renders to 5081 × 1999 px at 1200 dpi with
  room above. Cropped to Piano + Program + Sample Synth + Effects it measures
  **2.54 : 1**, which fits a plugin window. The earlier ~7 : 1 figure described
  the chassis, not the crop. **The load-bearing risk after ticket 01 is now the
  finished part**
- [Superseded — the panel photograph worry applied to the Stage only](issues/07-panel-image-obtainable.md)
  — partial, from published dimensions and needing no image. The full panel is
  **6.7 : 1** on a Stage 4 and **7.3 : 1** on an Electro 6D, against the ~1.7 : 1
  a plugin window normally takes; at 1:1 a Nord knob renders 20 px, and reaching
  a usable 40 px would need a 2564-px-wide window. But organ and synth are out of
  scope, and cutting them leaves roughly 3 : 1 — which fits. **The catch is that
  what remains is no longer a photograph of a panel**, it is a composite of
  non-adjacent regions joined across seams, with the Program section relocated.
  The estimate that a photograph halves the panel work assumed using the image
  whole, and does not survive. Whether to composite or simply draw is now an open
  design question
- [**The instrument is a hybrid of Electro and Stage, deliberately**](issues/02-target-instrument-topology.md)
  — revised 2026-08-15. The Electro was chosen for panel contiguity alone: its
  wanted sections are adjacent, so cropping the organ left no seam. That was an
  argument about cutting an image, and a control vocabulary that draws every
  element in code dissolves it — a drawn layout can put any section anywhere.
  **The effects come from the Stage too**, revised the same day: a full chain per
  layer rather than one instance with a SOURCE assignment. The reason is
  layering — the mixer exists so the two engines stack and blend, and a blend is
  only musical if each layer keeps its own treatment. The Electro's SOURCE is a
  switch, so tremolo lands on the Rhodes *or* the Mellotron, never both; an
  earlier spec recorded that as a limit "to be designed around", and the Stage's
  topology removes it instead. It is also richer on every unit — PUMP and SPIN
  algorithms, LP/HP amp modes, a delay filter and delay effects, six reverb
  types, and Morph on ten destinations per instance. **This puts ticket 06 back
  on target**: its 406-parameter model came from Stage 4 programs and was set
  aside as off-target, and is directly applicable again
- [**The Sample section reads Nord's files natively**](issues/09-decoded-samples-to-sfz.md)
  — decided by the user 2026-08-14. The plugin embeds its own player rather than
  feeding a hosted sampler; SFZ drops to a verification export. It deletes the
  last risk ticket 08 could not close, since a hosted sampler's published
  parameter set was the one remaining unknown in the shell architecture. The
  expensive half is already built — the codec is verified with **235 files as
  golden-file regression vectors**. Also avoids a measured 1.9× disk
  duplication, keeps Nord's files as the single source of truth, preserves the
  per-note four-velocity mapping, and makes the period-aligned loop fallback
  free at load time. Scope tension noted and accepted: a sample player is not
  the effects DSP the map ruled out. **Next: port `nsmp_decode.py` to C++ under
  `source/`.**
- [The whole Nord Sample Bank is decoded and mapped](issues/09-decoded-samples-to-sfz.md)
  — 233 factory `.nsmp3` files, a **free public download** that an earlier
  session wrongly reported unavailable. All codec 3, the one path never tested;
  it was wrong, and the guard caught it at **0/233** rather than emitting
  invented key ranges. Codec 3 has **two** zone layouts, both replacing codec 4's
  32-byte header with a count byte — 11-byte records (205 files), 16-byte (28).
  The `map` version does not distinguish them, so layout is now chosen by
  **reproducing the `stk` root keys**, not by a version field. **235/235
  identified, 233/233 converted, 4101/4101 regions.** Content sits in `content/`,
  gitignored
- [Decoded samples now emit playable SFZ, and the decoder got fixed doing it](issues/09-decoded-samples-to-sfz.md)
  — the `map` layout was deduced from bytes and verified twice: section length
  predicted to the byte on both files, and zone root keys equal `stk` root keys.
  **15/15 and 21/21 regions with loop points.** The fix came sideways: the
  stroke header's four region pointers are **32-bit words of the compressed
  stream, not samples** as OpenNord documents, so `end - start` gives the
  compressed length and the audio start becomes computable instead of searched.
  That recovers the stroke the repo recorded as undecodable, removes the
  dependence on the unreliable `peak` field, and exposes several strokes that
  were silently truncating. **The sample half of the content requirement is
  playable, not merely decoded**
- [The effects parameter model is one block instantiated six times](issues/06-effects-parameter-model-from-ns4p.md)
  — extracted from OpenNord's generated offset map, 406 parameters, no `.ns4p`
  download needed and the two decoders already reconciled upstream. Organ FX is
  a single global instance, piano two, synth three: **six, confirmed from the
  binary rather than the manual**. Every continuous value is 7 bits (0–127),
  every morph an 8-bit signed offset centred on 127, every mode a 4-bit
  *algorithm × variation* pair. The identity-function importer decision holds.
  The borrowed table was consistency-checked rather than trusted: **883 bit
  spans, zero collisions** within or across groups, and its 857-byte extent
  predicts the 868-byte size of OpenNord's own `.ns4p` fixtures.
  **The taper — what 0–127 means in dB, Hz, BPM — is the one thing this does not
  give** and stays open
- [`.npno` audio is not NW1, and is not encrypted](issues/03-can-nw1-read-npno-audio.md)
  — the block parser was run at all 3.1 million aligned offsets of a 12 MB file,
  both channel counts, both codec packings: longest chain 26 blocks against the
  thousands a real body needs, at a hit rate matching pure chance. But entropy
  6.7–6.9 and chi² in the millions against an `os.urandom` baseline say the body
  is **compressed, not enciphered**. The wall is an undocumented block framing.
  The cheap route — a small variant of the existing decoder — is closed. And
  cross-checking OpenNord showed its two notes contradict each other: one says
  the framing is known and only DSP coefficients are missing, the other opens by
  proposing a correlation attack to *find* the framing. The scan settles it for
  the second. Every published route to the codec — JTAG, a DSP RAM capture, an
  instrumented boot, or playing five root notes into a line out — **needs
  physical access to a Nord**, which is the same prerequisite as sampling it
  outright, for more work and a worse result
- [**The reference is the Nord Stage 4, and the panel is five of them**](design/v24-stage4-reference.md)
  — decided 2026-08-17 from four panel photographs the user supplied: PIANO,
  SYNTH, LAYER EFFECTS, the red PROGRAM panel, plus a fifth with no hardware to
  copy for the plugin's own controls. The Stage's idiom carries four elements
  this project had never modelled — pale sub-panel boxes titled on their top
  edge, a red chassis that carries controls with the slate panels as islands on
  it, faders with green LED ladders, and arrow rockers for two-column lists.
  **SYNTH comes back in scope without reopening what was ruled out**: its MODE
  switch reads SAMPLES / ANALOG / EXTERN and in SAMPLES it plays the Nord Sample
  Library, which is the content this project already decodes. SAMPLES only
- [**The panel is composed, not copied**](design/v23-ui-spec.md) — the faceplate
  built on 2026-08-17 punched the Electro 6's own arrangement, which is Clavia's
  panel: POWER ON/OFF, PANIC, MIDI, SYSTEM and the `O P S` SOURCE switches, the
  last of which are exactly what the per-layer topology exists to remove. The
  extracted artwork is demoted from *layout* to **metric source**, which is what
  it was always good for. Two slots per engine, each assignable; **the panel
  edits one and the mixer shows both**, which is the Stage's own arrangement and
  what keeps the panel readable
- [**Arrangement A, 1732 x 800, and the silkscreen sized for a screen**](design/v24-stage4-reference.md)
  — bands: PROGRAM and PLUGIN across the top, PIANO and SYNTH side by side,
  LAYER EFFECTS full width beneath. 866 x 400 mm at 2 px/mm. The resolution
  question turned out not to be about resolution: at the hardware's own ratio —
  2.90 mm of legend against a 24 mm cap — the silkscreen renders at 5.8 px and
  needs a 2600 px window to reach 8.7. Nord's legends are legible because the
  instrument is 60 cm away, not because they are large. So the legend is sized
  from a legibility target instead, 10 px of cap height, which is 1.72x
  hardware. **The only place on the panel where measured proportions are
  knowingly left.**

  **Revised 2026-08-19: the bands survive, the numbers do not.** The sheet is
  content-sized now — 633 x 684 mm, a 1266 x 1368 px window at 2 px/mm — and
  the legend settled at 4.50 mm, 1.55x hardware. Returning it to hardware scale
  was tried twice and refuted for good: the parts dominate the sheet, so the
  flip shrinks it 4 % while the window grows 49 %. Hardware proportion would
  have to come from density — parts and the spacing table — not from the type
- [**The faceplate is rendered, and the panel's colour was four numbers**](../../tools/panel_check.py)
  — the plate had drifted into four unmeasured values across the repository while
  it was only a proxy catching a shadow. Measured as a ratio against the cap
  beside it, over nine boxes in five photographs: the cap's plateau is parallel
  to the panel, so both take the same irradiance and their ratio is the ratio of
  their albedos. `tools/blender/panel.py` punches a sheet, lights it with the
  parts' own rig scaled up, and checks its own result by area on both faces —
  four wrong renders looked entirely plausible and every one was caught by
  arithmetic rather than by looking
- [Nord sample content decodes to audio](../../tools/nsmp_decode.py) — NW1
  codec implemented and verified three independent ways; 14/15 and 21/21
  strokes across two factory files. The sample half of the content requirement
  is **decoded, not yet playable** — see the open work below
- [**Every section's arrangement is transcribed from the photographs, and the
  packer no longer chooses any**](../../tools/compose_panel.py) — 2026-08-19.
  Read at the level a photograph settles: which column a group is in and what
  it sits beside. LAYER EFFECTS takes the hardware's two-column grid, PROGRAM
  its top strip over three columns with the plugin blocks as the right-edge
  utility column, PIANO its portrait select reaching the section's foot, SYNTH
  its display-topped centre. `BAND_W = 900` — swept five times to hold six
  effect blocks in a row the hardware never had — is deleted; the sheet takes
  its widest band: **633 x 684 mm, zero holes in both modes**, against six
  holes at 918 x 651. The displays were resized from the part rather than the
  sweep: both Stage 4 screens are one OLED, measured against the caps in their
  own frames at **84.0 x 43.5 mm**. Two verification defects fell out — the
  sheet camera's AUTO sensor fit framed the first portrait panel 8 % large
  (pinned HORIZONTAL), and the gate's base leg was re-checking the filled
  table because `--mode=base` writes beside the design docs (the skill now
  names the path)

## Prior art already on this machine

Found during wrap-up, not during the work — both were sitting in memory and
neither was consulted. Check them before writing anything new.

- **`C:\dev\patchprint`** (built 2026-08-13) — a CLI that reverse-engineers a
  synth patch from audio: demucs separation, partial tracking, filter and
  envelope fitting, additive resynthesis, variant scales for A/B. Its own note
  says to start from it for any sound-reproduction request rather than writing
  throwaway scripts. **`docs/capture-plan.md` overlaps it substantially.** If
  the EP route turns out to be sampling hardware, the analysis half of that
  plan should be patchprint, not new code. Runs under `py -3.13` (torch does
  not support 3.14).
- **`jun6v-format-preset-decode` in memory** — a preset format already
  reverse-engineered. Take the **method and the traps**, not the tool: the user
  states (2026-08-14) that `C:\dev\jun6v.py` itself is not yet very effective,
  so it is a source of technique, not a template to copy.

  What transfers: read the values the plugin itself wrote across every factory
  preset rather than guessing from documentation; expect quantisation grids
  (writing off-grid yields positions the plugin never uses); and expect that
  whatever you do not explicitly set is inherited silently from whatever you
  derived from. That last one is what cost that effort a session.

## Repository state

Settled 2026-08-14. `C:\dev\nord-vst` is a git repository — initial commit
`d61fe91`, twenty files. `CLAUDE.md` carries the `## Agent skills` block and
`docs/agents/` holds the three configuration files, so the skills that read them
are wired: local-markdown tracker under `.scratch/`, the five default triage
labels, single-context domain docs.

**No remote.** Local history only, nothing is pushed anywhere. `.gitignore`
excludes `*.wav`, which is right for decoded output but will silently swallow a
reference recording if one is ever meant to be committed.

Since then `tools/npno_probe.py` and `tools/nsmp_to_sfz.py` were added and
`tools/nsmp_decode.py`, `docs/effects-spec.md`, `docs/references.md`, the map and
all nine tickets were rewritten. Everything lives on `master`; there is no other
branch.

**The GUI is a render pipeline now, added 2026-08-17.** Parts are modelled in
real millimetres in `tools/blender/`, lit by one rig, and blitted by
`ui-mockup/Source/UI/ElectroSkin.*`, which falls back to the painter when the
assets are absent so a bare checkout still builds:

    tools/blender/button.py        the cap, and the rig every other part shares
    tools/blender/knob.py          the knob, and its 99-frame filmstrip
    tools/blender/led.py           six indicator sprites, lit and unlit
    tools/blender/render_assets.py the twelve cap assets, one command

Nothing in them is a chosen number. Five instruments measure the hardware and
each reports a distribution rather than a reading, because every value in this
project that arrived from a single read has since been wrong:

    tools/profile_check.py   the cap's section against the photograph's
    tools/grain_check.py     moulding grain, per material, per frame
    tools/knob_check.py      diameter, flute count, pointer span
    tools/shadow_check.py    the contact shadow, at matched millimetres
    tools/verify_assets.py   every asset beside its reference, several angles

`content/reference/` holds 39 press photographs, fetched from Nord's own asset
host across the Electro 6, Stage 3, Piano 5, Piano 6, Grand 2 and Wave 2 pages —
the parts are shared, so a Wave 2 close-up measures an Electro cap. Retailers
all refuse a fetch. Renders live in `content/skin/rendered/`, ignored and
regenerable.

## Not yet specified

Rewritten 2026-08-14. Most of the original list was resolved by the Electro
decision or dissolved with it; what follows is what genuinely remains.

- ~~What the Sample section's player is~~ — settled 2026-08-14: the plugin
  reads `.nsmp` natively and embeds its own player. What remains is the work,
  not the decision: port the decoder to C++, then a voice pool, pitch
  interpolation, an amplitude envelope and looping.
- ~~How the Piano section handles duplicated effects~~ — graduated 2026-08-18
  into [The hosted instrument brings its own effects](issues/11-hosted-instrument-own-effects.md).
- ~~What the Piano section plays~~ — graduated 2026-08-18 into
  [Piano content of equivalent quality](issues/10-piano-content-equivalent-quality.md),
  after the user asked for workstation patches of equivalent quality rather than
  dropping or parking the section.
- ~~Split scope~~ — graduated 2026-08-18 into
  [Split and zone scope](issues/15-split-and-zone-scope.md).
- ~~Program model scope~~ — graduated 2026-08-18 into
  [Program model scope](issues/14-program-model-scope.md).
- ~~How the six effect units map onto owned plugins~~ — graduated 2026-08-18
  into [Which owned plugin fills each effect block](issues/12-effect-blocks-onto-owned-plugins.md).
- ~~Morph is out~~ — **reopened 2026-08-18** as
  [Is Morph back in scope](issues/13-morph-back-in-scope.md). Ticket 05 struck
  it because the *Electro* has none; the target is now a deliberate hybrid whose
  reference photographs are a Stage 4, and MORPH ASSIGN is on its program panel.
- ~~**The window is portrait now, and nobody has ruled on it.**~~ **Ruled
  2026-08-20 — the arrangement, not the shape.** The portrait came from stacking
  the four bands in three rows (PROGRAM; PIANO beside SYNTH; LAYER EFFECTS),
  which left the sheet's whole right half as bare chassis above and below the one
  full-width row: bands covered **61.7 %** of a 633 x 684, 0.93 : 1 sheet. The
  user's call was to re-arrange rather than accept it or chase density. Pairing
  the bands into two height-matched columns — PROGRAM over PIANO on the left
  (174 + 265.5), SYNTH over LAYER EFFECTS on the right (222 + 208.5, a 9 mm
  difference) — spends that slack as a Nord does: the red body shows only in the
  `BAND_GAP` between sections. The sheet is **660 x 466.5 mm, 1.42 : 1 landscape,
  86.7 % covered**, `layout_check` clean in both modes, and the full gate green —
  painter 0/0 shifted at 92.4 % ink, --table 185/185 inked, sprite aspect 1.415
  matching the table, align 0, tests 8/8. The `compose()` tail now packs two
  columns; the transcribed *intra-band* arrangement is untouched. The one axis
  that could still move it is density, which the record below refutes eleven ways.
- ~~The bands cover the openings they stand over~~ — **resolved 2026-08-20.**
  The two reverted attempts had blamed the plate's 0.4 mm; the failure was
  tessellation — MANIFOLD tearing a plain cube exactly the keyhole-polygon way
  the sheet's own `plate()` documents. Bands are grid-subdivided at the sheet's
  CELL now and all 75 openings punch through them, top and bottom face areas
  exact to 0.16 mm² per band (`punch_bands()` checks every run). Prototyped in
  the live Blender before a line of `panel.py` changed.
- **Panel control mapping detail.** Every control now has an id, a scope and a
  position — `tools/blender/panel_openings.json`, written by
  `tools/compose_panel.py`. What remains is which *hosted plugin parameter* each
  id drives, and that waits on tickets 11 and 12.
- **What the display shows.** The panel draws two displays — the program panel's
  and the synth envelope — and nothing decides what either renders. The Stage's
  is graphical: envelope curves, level bars, a program name and its layers.

Opened by the 2026-08-17 session and not closed by it:

- ~~The faceplate decision is deferred, and it blocks the rest~~ — **resolved
  by the work itself, and this entry outlived the resolution.** The second
  option won: `tools/blender/panel.py` renders the faceplate with punched
  openings and baked silkscreen, `PanelSkin` blits the parts onto it, and the
  flat painter survives as the fallback the headless checks compare. The
  repository-state section of this same file has said so since 2026-08-17;
  reconciled 2026-08-19 when the contradiction was noticed during wrap-up.
- ~~The LED sprites are rendered but not wired~~ — **closed in `808bc62`, and
  this entry recorded the job at the wrong level.** It expected `Led::paint` to
  stop calling `ElectroLookAndFeel::drawLed`; the wiring went inside `drawLed`
  instead, which blits `skin::led` and keeps the halo in the painter — so the
  glow lands on the panel, which a transparent sprite physically cannot do, and
  every existing caller (`Led`, and `RubberButton`'s cap lens) picked the
  renders up without changing. The painted lens survives as the fallback.
- **One knob size class exists.** The strip is the 17.3 mm section knob.
  `metric::knobLarge` (66 px) is the 24.4 mm Master Level and has no strip of its
  own, so it is currently the medium one scaled up. Measured, not assumed: the
  two diameters were read against a cap calibrated in the same frame.
- **Three measured gaps left open, with their numbers**, all from
  `tools/verify_assets.py` and the check tools beside it:
  - the portrait cap's pad is wider than the reference's. Same moulding turned,
    so either the reference is a different part or `PLATEAU` is wrong for it;
  - the flat-on knob's pointer is shorter than the hardware's, which runs from
    near the centre to the rim. `pointer_in` is 0.42 and the measurement's
    median was 0.48 with quartiles 0.21 .. 0.69 — too scattered to set from;
  - the red cap reads **160 65 60** against the hardware's **164 65 53**. Three
    rounds got the red and green right; the blue is seven counts high.
- **The contact shadow measures lighter than the hardware and was reported as
  darker.** `tools/shadow_check.py`: penumbra 0.4–1.6 mm out reads **0.99**
  against the hardware's **0.86**, and the front wall reads **0.64** of the
  plateau against **0.05**. Left alone rather than tuned, because the hardware
  figures come off press JPEGs with crushed blacks — the same trap that made the
  trough look unreachable. What would settle it is one photograph of a Nord panel
  that is not a press shot. The user has one on a phone; it never reached
  `content/reference/`.
- ~~`.scratch/nord-plugin/design/` is 30 MB of tracked PNGs~~ — **settled
  2026-08-17, and the tracking was backwards.** The renders are outputs that one
  command regenerates; the 39 photographs every number derives from were the
  ignored ones, fetched by hand across a dozen sessions from a host that can
  rename a file whenever it likes. Now `content/reference-manifest.json` is
  committed — URL, size and digest per file — and `tools/fetch_references.py`
  restores or verifies the set. The manifest rather than the images, because it
  carries provenance a directory of JPEGs does not and it keeps Nord's own
  photographs out of the history, which is what makes the borrowed-material
  position survive a remote ever being added. `ASSETS.md` stays tracked; only
  the PNGs are ignored.
- **Two tools are superseded and still present.** `tools/trace_button.py` (the
  bitmap-to-SVG tracer from the Discovery pass) has no reference outside the map
  and `ui-mockup/README.md`; `tools/overlay_check.py` has none at all. Both
  worked; neither is in any current path.
- **No git remote.** `git remote -v` is empty, so nothing in this repository has
  ever been pushed. Every wrap-up so far has committed and stopped there.

Opened by the 2026-08-15 session and not closed by it:

- ~~The button does not look like hardware yet~~ — **closed 2026-08-15, and two
  of the three causes were bugs rather than shading.** Measured against the
  reference bitmap the drawn button now matches it: crest 189 against 190 and
  six pixels wide rather than one, cap 18 against 18–20, body 8–20 against
  20–25. The `shoulder (-dWell, …)` sign cut the well everywhere it is not, so
  the housing was a two-pixel ring and every shading change to it was invisible;
  `drawImage` inherits the context's fill opacity, so every control was
  composited at 80 % over the panel; and the height scale is fixed by the
  shader's `nzRaw`, not free as its comment claimed. Details, numbers and the
  two remaining cosmetic gaps in `ui-mockup/README.md`. **The 9-slice fallback
  is no longer needed.**
- ~~The buttons are painted from measured tones~~ — **superseded 2026-08-17:
  they are rendered.** The painter survives only as the fallback when
  `content/skin/rendered/` is absent. Four shapes and three gradients could not
  carry continuous curvature, a grazing reflection, the panel bouncing back into
  the moulding or a penumbra; a renderer computes all four from one description
  of the part.
- ~~The buttons come from Discovery's skin, traced to vector~~ — Decided by
  the user 2026-08-15 after three shading attempts: discoDSP Discovery is a Nord
  Lead emulation, so its button art is drawn from Nord hardware and is a better
  starting point than anything derived by hand. `tools/trace_button.py` turns
  the dithered 8-bit bitmaps into SVG — de-dither, band, marching squares — and
  `ElectroSkin` nine-slices them so the ends stay moulded while the middle
  stretches. The shader stays as the fallback and for the two mouldings the set
  does not hold. See `ui-mockup/README.md`.
- ~~Nord's buttons have light grey caps~~ — **that was read off a drawing, and
  the drawing was wrong.** Corrected 2026-08-15 against photographs now in
  `content/reference/`: caps are **black** nearly everywhere, light grey only
  where a button modifies the next action, red on the one that overwrites. The
  face of a cap is flat; the part reads as hardware from a one-pixel lit top
  edge, a cast shadow beneath, and a black line round the frame. Numbers and
  the shader's new shadow term in `ui-mockup/README.md`.

  What survives from the drawing-based pass: the legend belongs on the panel,
  not on the cap. That is right on the photographs too.
- ~~The panels may be the wrong colour~~ — settled: slate, with the ink
  inverted to match, in `ElectroTheme.h`. What decided it is what sits on the
  plate — near-black mouldings read as pasted on over pale silver.
- **The section order is the user's, and the plugin is wired last.** Stated
  2026-08-15: finish the vocabulary and the sections, then take knobs, faders
  and LEDs to surface shading, then wire the plugin — that last one *once the
  buttons are decent*. Program and the global bar are built
  (`ui-mockup/Source/UI/ElectroSections.*`); Piano is next.
- ~~Knobs, faders and LEDs are still drawn as outlines~~ — **knobs and LEDs
  closed 2026-08-17; faders remain.** The knob ships as a 99-frame filmstrip
  (`content/skin/rendered/knob_medium@2x.png`) and the panel blits it through
  `skin::knobFrame`. The LEDs render as six sprites — red, green and yellow, lit
  and unlit — and are blitted by `ElectroLookAndFeel::drawLed`, which keeps the
  halo painted so it falls on the panel rather than inside the sprite. Faders
  are untouched and are the last control class still drawn as an outline.
- **The plugin still shows the artwork image, not the drawn vocabulary.** Two
  UIs now exist in the repo and neither is wired to the other: the running
  plugin paints `content/panel/*.png`, while the control vocabulary compiles but
  is assembled nowhere.

Opened by the 2026-08-14 session and not closed by it:

- **Superseded 2026-12-16**: the loop is `[+0x24, end]`, stored already faded; see `docs/references.md`, *The loop points*.
  What follows is the wrong verdict it replaces.
- ~~SFZ loops are not emitted~~ — **closed 2026-08-14: the pointers were right
  and the test was wrong, twice.** Both rejections measured waveform continuity
  at the splice, once directly and once as a correlation with a 0.999 yardstick.
  Nord loops are **crossfaded** (`m_loopXFadeLengthLong`), so the samples either
  side of the splice are not meant to match — the blend happens at playback.
  The valid test is stationarity, and the pointers pass: over 230 looped strokes
  the level differs by |log ratio| **0.189** against **0.897** for a control
  window in the attack, and zero-crossing rate by **0.0078** against **0.0157**.
  Structurally **744/744** loop points land exactly on a block boundary, and
  `end − start` matches the compressed word count at a median ratio of
  **1.0000** over **1031 strokes**. Loops now emit. The period-aligned fallback
  is no longer needed. *Lesson: calibrating a test is not validating it — the
  0.999 yardstick was correctly calibrated and measured the wrong quantity.*
- **The firmware route is characterised, not opened.** Prompted by the user's
  observation that the DSP56300 already has an emulator running original ROMs
  (`gearmulator`, whose Nord Lead 2x target is the `NodalRed2x` already on this
  machine). Measured on the Electro 6 OS v2.66 installer: the image is resource
  `BIN/101`, two blobs behind legible 32-byte headers carrying `SRAM` and load
  address `0x80000000`; the payload is **compressed but not enciphered**
  (entropy 7.1–7.2), by **no standard scheme**; and there is **no 24-bit word
  packing**, so no visible 563xx code. Gearmulator emulates *machines* of the
  1990s–2000s, not a bare CPU, and a 2017 SoC needs a new machine target. Three
  unbounded walls in series. But the position moved: OpenNord calls firmware RE a
  dead end because the coefficient table is nowhere, and it is now a located
  image with a parseable container and a finite compression problem. Details and
  the header layout in `docs/references.md`.
- **⚠️ The only two `.nsmp4` files on the machine live in
  `AppData\Local\Temp`.** A `find` across both drives turns up exactly two, both
  in a Claude session scratchpad. They are the sole inputs behind the decode
  that `docs/references.md` documents as verified three independent ways. **A
  temp cleanup destroys the evidence for that claim and the ability to re-run
  any of this.** They need a permanent home; the choice of where is the user's.
- **The panel artwork is Clavia's copyright.** Ticket 07's answer is vector art
  lifted from the Nord Electro 6 manual, not something drawn here. The map's own
  framing — personal, never distributed — is what makes that usable, and it
  stops being usable the moment the plugin goes anywhere. Recorded so the
  constraint travels with the decision rather than living in one conversation.
- ~~`docs/capture-plan.md` not re-labelled~~ — done at wrap-up: it now opens
  with a contingency banner naming both the `patchprint` overlap and OpenNord's
  recording recipe, so a future hardware session captures for both purposes at
  once.

Removed from this list, and why:

- ~~Morph~~ — the Electro does not have it (ticket 05).
- ~~Layer Scene scope~~ — a Stage-line feature; the Electro has no layer scenes.
- ~~Which instrument is the target~~ — Electro 6 (ticket 02).
- ~~Whether a usable panel image exists~~ — it does, vector, measured (ticket 07).
- ~~Sampling a real Nord~~ — no access (ticket 04). `docs/capture-plan.md` is
  now contingency rather than plan, and the map already notes it overlaps
  `C:\dev\patchprint` substantially.

## Out of scope

- **Organ section** — ruled out by the user.
- **VA synth section** — ruled out by the user; already covered by an owned
  plugin. Narrowed 2026-08-18 rather than reversed: the Stage's SYNTH *panel* is
  in scope, in its **SAMPLES** mode only. What stays out is the ANALOG engine
  and the blocks that exist only to serve it — OSCILLATORS, WAVEFORM SELECT and
  the MODE selector itself — plus EXTERN, which is a hardware MIDI feature.
- **Rotary speaker DSP** — the user owns UAD Waterfall. `rotary_rotor.h` and
  its measured constants stay in the repo as finished work, not as a route.
- **Writing the ~27 effects algorithms** — superseded by the shell decision.
- **Substituting non-Nord content for the EP sounds** — offered and explicitly
  refused; re-proposing it wastes a turn.
