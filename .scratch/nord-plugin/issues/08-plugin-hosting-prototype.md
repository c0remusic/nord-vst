# Plugin hosting prototype

Type: prototype
Status: resolved

## Question

How fragile is hosting third-party plugins, really?

This is the riskiest assumption in the shell architecture and the one costed at
"about a week, and it is the fragile part". A prototype answers it far more
cheaply than discovering it in week four.

Build the smallest JUCE host that:

1. Scans and instantiates a VST3 - one the user owns and will actually put in
   this rack, such as Rhodes Anthology or a UAD effect.
2. Enumerates its parameters and reports their IDs, names and ranges.
3. Drives one parameter from a host-side control.
4. Saves and restores full plugin state across a close and reopen cycle.
5. Reports round-trip latency, and whether the plugin reports latency at all.

Then answer the questions that decide the architecture:

- Are VST3 parameter IDs stable enough to hand-map against, or do they move
  between plugin versions?
- Do UAD plugins host cleanly, given their hardware and licensing layer?
- What happens to saved state when a hosted plugin is missing or has been
  updated?

The last one matters most: a rack whose programs silently break on a plugin
update is not an instrument.

## Add the question the Live manual raised

Ableton documents that "certain plug-ins do not 'publish' all of their
parameters" to a host, and that unpublished parameters "cannot be added" to the
host's panel — with a dedicated knowledge-base article on working around it. It
also notes that some plugins only surface a parameter once its value is
*actually changed*.

This is the constraint that can kill the shell architecture outright, and it was
missing from the list above. **Enumerate what Rhodes Anthology and the UAD
plugins actually publish, and compare that against the control set the Nord
panel needs.** If a needed parameter is not exposed, no work in this repo
reaches it.

## Consider answering this in Live before writing any C++

Live is a mature plugin host and the user has a control MCP for it. Loading the
real plugins into Live and driving it would answer most of this ticket
empirically, on the actual plugins, without a line of JUCE:

- which parameters each plugin publishes, and whether some appear only after
  being moved
- whether Macro mappings with min/max and inversion behave as documented against
  these specific plugins
- what survives a save, close and reopen cycle
- what happens when a plugin is missing or has been updated

Write the JUCE host afterwards, knowing what it has to cope with — or discover
there that the architecture does not survive contact with these plugins, which
is much cheaper to learn this way.

### The bridge, located

`C:\dev\tuple\tools\live-mcp\` — a full MCP bridge to the Live Object Model,
generic read and write across the whole LOM. Six tools: `live_ping`, `live_get`,
`live_set`, `live_call`, `live_dir`, `live_search`. 31 tests, verified by
mutation. It is declared for the `tuple` project scope, which is why it does not
appear in a session rooted at `C:\dev`.

Two ways in:

1. Run the session from `C:\dev\tuple`, where the MCP tools load normally.
2. **From anywhere**, talk to the same socket without the MCP layer — the README
   states `probe.mjs` bypasses it:

   ```
   cd C:\dev\tuple
   node tools\live-mcp\probe.mjs ping
   ```

**Status 2026-08-14**: bridge present, Live not running. `probe.mjs ping` returns
the documented `Live injoignable sur 127.0.0.1:39041`. Prerequisites, from its
README: Live open, and `TupleMCP` selected in a free Control Surface slot
(Preferences → Link, Tempo & MIDI), Input and Output left at `None`.

**Safety**: the bridge has no undo — a mistargeted write changes the open set
with no history. This ticket only needs reads (`live_dir`, `live_get`), which are
safe. Anything that writes belongs on a disposable set. Expect roughly 100 ms per
call: the LOM is not thread-safe, so the socket is polled from Live's own tick.

### The read that answers this ticket

Load Rhodes Anthology and a UAD effect onto a track, then `live_dir` the device
and walk its `parameters`, reading `name`, `min`, `max` and `value` for each.
That is the published-parameter set, measured on the actual plugins, and it
either clears the shell architecture or kills it — before a line of JUCE.

## Partial answer — the published-parameter question is settled, and it splits

Measured 2026-08-14 on the user's machine, on the user's own plugins, **without
a single write**. Live was launched with the user's permission; the bridge
answered `pong` on port 39041 with Live 12.2.1 and `TupleMCP` already in a
Control Surface slot.

**No plugins were loaded and nothing was modified.** The set that opened is a
real working project — tracks `1 KICK`, `2 CLAP`, `DRUM BUS`, `BASS` — not a
blank one, and the bridge has no undo. It already contained everything needed.

### What the plugins actually publish

| plugin | published parameters |
|---|---|
| UADx SSL E Channel Strip | **44** |
| UADx Empirical Labs Distressor | **12** |
| UADx 1176 FET Compressor | **8** |
| **NodalRed2x** (Nord Lead 2x emulation) | **1** |

The UAD figures are complete control sets, not subsets. The SSL publishes the
whole console strip — mic and line gain, pad, phase, transformer, the full
compressor and expander, both filters, all four EQ bands with their Q and bell
switches, the dynamics side-chain routing, EQ type, output. The Distressor
publishes ratio, detector, audio input, attack, release, output, mix, headroom.
The 1176 publishes input, output, attack, release, ratio, meter. Nothing a Nord
panel would want from these is hidden.

**NodalRed2x publishes `Device On` and nothing else.**

Both are `class_name: PluginDevice` to Live, so this is not the host treating
them differently — it is what each plugin chooses to expose. This is exactly the
ceiling the map records from the Live manual, hit in practice, on a plugin the
user already owns.

### Which half of the architecture this clears, and which it does not

**The effects half is clear.** Every UAD effect measured publishes its full
control set. A Nord effects panel driving hosted UAD plugins is reachable.

**The instrument half is not.** NodalRed2x is a *virtual instrument* — the same
class of plugin this project must host for the Piano and Sample sections — and
it exposes nothing but its on/off switch. If Rhodes Anthology or a hosted
sampler behaves the same way, no panel control in this repo can reach any of
their parameters, and the section reduces to a bypass button.

**That is a genuine architectural risk and it is now measured rather than
feared.** It does not kill the shell architecture, because effects are cleared
and effects are most of the panel. It does mean the instrument sections need
their own answer.

### The one branch not tested, and why it matters here

The Live manual notes that **some plugins surface a parameter only once its
value has actually been moved**. NodalRed2x may be such a plugin — its list
could grow after its controls are touched. Testing that means writing to a
plugin's state, and the open set is the user's working project with no undo
available. **This needs a disposable set**, and it is the difference between
"instrument plugins are unreachable" and "instrument plugins need warming up
first". Worth doing before any conclusion is drawn about the instrument half.

### Still open from the original list

Answering these needs a disposable set or the JUCE host, not the read above:

- **State across save, close and reopen.**
- **What happens when a hosted plugin is missing or has been updated** — the
  ticket calls this the one that matters most, and it is untouched.
- **Round-trip latency** and whether plugins report latency at all.
- **Whether VST3 parameter IDs are stable across plugin versions**, which cannot
  be measured from one version.
- The JUCE host itself, which the ticket sensibly defers until after this read.

### Rhodes Anthology measured — 41 parameters. The architecture is cleared.

The user authorised writing to a Live set. A probe track was created at the end
of the set, the plugin loaded onto it, its parameter list read, and the track
deleted: **four tracks before, four after**, nothing existing touched.

`Rhodes Anthology.vst3` publishes its **complete** control set:

```
Device On   Amp Type   Mic Type   Tuning   Timbre   Drive   Volume
EQ On/Off   EQ Low Gain   EQ Mid Gain   EQ Mid Freq.   EQ High Gain
Pan On/Off  Pan Rate  Pan Sync On/Off  Pan Sync  Pan Depth
Vel. Curve  Curve Depth
Chorus On/Off  Chorus Rate  Chorus Sync On/Off  Chorus Sync  Chorus Depth
Phaser On/Off  Phaser Rate  Phaser Sync On/Off  Phaser Sync  Phaser Depth
Delay On/Off   Delay Time   Delay Sync On/Off   Delay Sync
Delay Feedb.   Delay Mix
Reverb On/Off  Reverb Predly  Reverb Time  Reverb Time Spring  Reverb Mix
Pedal Noise
```

**Nothing a Nord Piano panel needs is hidden.** Timbre, Vel. Curve, Pedal Noise,
Amp Type and Mic Type are exactly the Nord-facing controls, and every one is
reachable.

### The ceiling is real and does not bind this project

| plugin | published | in scope? |
|---|---|---|
| UADx SSL E Channel Strip | 44 | yes — effects |
| UADx Empirical Labs Distressor | 12 | yes — effects |
| UADx 1176 FET Compressor | 8 | yes — effects |
| **Rhodes Anthology** | **41** | **yes — Piano section** |
| NodalRed2x | 1 | **no** |

**NodalRed2x is the only plugin that publishes nothing, and it is out of scope
anyway** — it is a Nord Lead 2x emulation, so it belongs to the VA synth
section, ruled out by the user at the start of the map. The single instrument
that hits the ceiling is the one this project does not host.

The Live manual's warning stands as a general fact and should be re-checked
against any *new* plugin brought into the rack. Every plugin currently planned
publishes what it needs to.

### One design question this opens

Rhodes Anthology ships its own Chorus, Phaser, Delay and Reverb, and the Nord
Electro's effects section has the same units. Two chains of the same effects now
sit in the signal path. Whether the panel drives the Rhodes' internal effects or
bypasses them in favour of hosted UAD equivalents is a routing decision the
panel design has to make rather than inherit.

### Untestable through this route

Whether NodalRed2x's list grows after a control is moved — the Live manual says
some plugins surface parameters only once touched — **cannot be tested through
the LOM**, because moving it means operating the plugin's own GUI, which the
bridge does not reach. It stops mattering here: the plugin is out of scope.

## Reopened 2026-08-18 — it was marked resolved on a partial answer, and nothing was built

Audited on the user's instruction to check the closed tickets were *entirely*
resolved. This is the one that is furthest from it. The section that closed it
is headed **"Partial answer"** and names two gaps in its own words:

1. **"The instrument half is not [clear]."** NodalRed2x publishes `Device On`
   and nothing else. Whether Rhodes Anthology or a hosted sampler behaves the
   same way was never measured, and the whole Piano section rests on it.
2. **"This needs a disposable set."** The Live manual says some plugins surface
   a parameter only once its value has been moved. Testing that means writing to
   a plugin's state, and the open project had no undo. Never done. It is the
   difference between *instrument plugins are unreachable* and *instrument
   plugins need warming up first*.

And a third gap the ticket could not have known, because it is about what came
after: **no hosting exists in the plugin.** `source/plugin/` has a processor, an
editor, a panel painter and a parameter tree; it loads no plugin, opens no
editor, and routes no audio through one. The panel draws a HOSTED block with
PIANO, FX A, FX B and FX C, and all four caps are toggles that nothing reads —
`tests/panel_params_test.cpp` says they are declared, and that is the whole of
it.

The measurement that *is* done stands and does not need retaking: the effects
half is clear, at 44, 12 and 8 published parameters across three UAD units.

What this ticket now needs is in its own two bullets plus the third, and the
third is the one that gates a playable instrument.

## Resolved 2026-08-18 — both measurements are in, and the first one was wrong

`tools/plugin_scan.cpp` and the `nordvst_plugin_scan` target: JUCE's own VST3
host loads a plugin, asks it for its parameters and shuts it down. No DAW, no
open project, nothing written, no editor. Output kept at
`.scratch/nord-plugin/measurements/published-parameters.txt`.

### Gap 1 — the instrument half. Closed, the other way.

| plugin | published, through VST3 | through Live |
|---|---|---|
| **NodalRed2x** | **2443** | **1** |
| Rhodes Anthology | 3081 | 41 |
| KORG EP-1 | 4602 | — |
| KORG SGX-2 | 3642 | — |
| KORG TRITON | 2574 | — |
| UADx Capitol Chambers | 2094 | — |

**NodalRed2x is the ticket's own counter-example and it publishes 2443.** The
`Device On` reading was Ableton Live's exposure of the plugin, not the plugin's
own — Live curates what a VST3 offers and the plugin decides nothing about it.
So the architectural risk this ticket recorded, in its own words *"if Rhodes
Anthology or a hosted sampler behaves the same way, no panel control in this
repo can reach any of their parameters"*, **does not exist**. It was measured
through the wrong interface.

The lesson is worth more than the finding: the first measurement was taken
through the only host that happened to be open, and its answer was a property
of that host.

### Gap 2 — do parameters appear only once moved? No, on five plugins.

`--move` nudges every parameter and puts it back, then counts again. **Not one
list grew.** The Live manual's warning is about Live's own list, which is the
same explanation as gap 1.

### Gap 3 — hosting is not built, and that is now construction

This ticket asked whether hosting is *reachable*. It is, and the scanner is the
first piece of it: it finds, instantiates and releases a VST3 already. What is
left — audio routing, the plugin's editor, its state in a program — is a build
with no open question in it, so it is [18-host-a-plugin.md](18-host-a-plugin.md)
rather than the rest of this ticket.
