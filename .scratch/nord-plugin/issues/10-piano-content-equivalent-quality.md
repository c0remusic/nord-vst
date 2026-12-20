# Piano content of equivalent quality

Type: research
Status: resolved

## Question

Ticket 04 closed the Nord route for the electric piano: every published way to
the `.npno` codec needs physical access to a Nord and there is none. The section
was kept anyway and is to be **fed otherwise** — the user's words on 2026-08-17,
adding that this needs *"de la recherche de patchs de workstation de qualité
équivalente au moins pour la section piano"*.

So: what fills the Piano section, at a quality bar that survives sitting next to
Nord's own sample content in the same instrument?

Resolve specifically:

1. **What the user already owns.** Rhodes Anthology is known and measured —
   ticket 08 read 41 published parameters off it, including Timbre, Vel. Curve
   and Pedal Noise. What else is on the machine that plays acoustic or electric
   piano, and what does each publish?
2. **What a hosted instrument costs the panel.** A hosted plugin's controls are
   reachable only if it publishes them; ticket 08 found one instrument on this
   machine publishing a single parameter, `Device On`. Any candidate has to be
   read the same way before it is designed around.
3. **What our own player could take instead.** The Sample section already reads
   Nord's `.nsmp` natively. A library in SFZ or a raw multisample could feed the
   Piano section through the same player rather than through a host — which
   would make the two sections one engine with two libraries.
4. **The licence.** This project is personal and never distributed, so
   compatibility is not a constraint, but a library that forbids extraction into
   another player is still a wall for route 3.

Report candidates with: what plays it, what it publishes, disk footprint, and
which of the panel's Piano controls it can actually drive — `piano.type`,
`piano.timbre`, `piano.dynamics`, `piano.string_res`, `piano.soft_release`.

The panel is already drawn against those five and survives whatever answers
them; see `.scratch/nord-plugin/design/v23-ui-spec.md`.

## Resolved 2026-08-18 — KORG SGX-2 and EP-1, hosted, and the map is one to one

### 1. What is on the machine

Scanned with `nordvst_plugin_scan`, which loads each plugin and asks it. 102
VST3 packages installed; the ones that play a piano:

| plugin | published | what it is |
|---|---|---|
| **KORG SGX-2** | **3642** | the Kronos acoustic piano engine |
| **KORG EP-1** | **4602** | the Kronos electric piano collection — Rhodes, Wurlitzer, CP-80, clav |
| **Rhodes Anthology** | **3081** | the Rhodes, by Rhodes |
| KORG TRITON / TRITON Extreme / TRINITY / M1 | 2574 and up | workstation banks with pianos in them |
| Roland XV-5080 | — | the same, from the other side |

### 2. What a hosted instrument costs the panel — nothing, and ticket 08 was wrong

This ticket's second bullet said any candidate has to be read the same way as
NodalRed2x, which published one parameter. **That reading was Ableton Live's,
not the plugin's**: NodalRed2x publishes 2443 through VST3. Every candidate
above publishes its whole control set. The cost this bullet was guarding
against does not exist.

### 3. The map onto this panel's Piano controls is one to one

Not "could probably drive" — these are the names the plugins publish, against
the controls the panel draws:

| panel | KORG SGX-2 | KORG EP-1 |
|---|---|---|
| `piano.select` | the piano type | **Model Type** |
| `piano.touch` | **Key Touch** | **Key Touch** |
| `piano.acoustics.string_res` | **String Resonance**, **String Resonance Depth** | **Harmonic Sound Level** |
| `piano.acoustics.ped_noise` | **Damper Noise**, **Damper Noise Level**, **Mechanical Noise** | **Noise Attack Level**, **Noise Hammer Width** |
| `piano.acoustics.soft_rel` | **Note Release**, **Note Release Level** | **Noise Release Level** |
| `piano.timbre` | **Lid Position**, **Stereo Perspective** | **Preamp Treble**, **Preamp Bass** |
| `piano.dyncomp` | **Velocity Bias**, **Velocity Intensity** | — |
| `piano.octave` | **Octave**, **Transpose** | **Pitch Bend Range Up/Down** |

SGX-2 carries the acoustic panel almost exactly, name for name. EP-1 carries the
electric one and brings its own preamp and cabinet, which is ticket 11's
question.

### 4. Route 3 — our own player reading SFZ — is rejected

The Sample section reads `.nsmp` natively and that stands. Feeding the Piano
section the same way would mean a library in a format we can read, converted or
bought, and then **writing the engine those two plugins already are**: a piano's
sound is in its release samples, its damper resonance and its velocity
crossfades, and SGX-2 publishes a control for each. Building that to avoid
hosting, when hosting is measured as fully reachable, is work with nothing at
the end of it.

### 5. Licence — moot

Route 3 was the only one that needed extraction. Hosting a plugin the user owns
raises no licence question at all.

### What this leaves open

**Nothing in this ticket, and two things after it.** Ticket 11 — whether the
panel drives the hosted instrument's own effects or bypasses them — and ticket
18, which builds the hosting. The `.npno` wall of ticket 04 is untouched and
stays: this is not Nord's electric piano, it is a good one.

## Superseded (2026-11-26)

The PIANO section no longer hosts a plugin. It plays the Nord Piano Library natively: a second
`nsmp::Player` on its own `.npno` (`NordVstProcessor::loadPiano`), gated by `piano.zone`, with the
sustain pedal (CC 64) on both sections. `PluginHost` and its test are removed. A saved state carries
the piano by name (`piano` property); the hosted plugin's child in older states is ignored.
