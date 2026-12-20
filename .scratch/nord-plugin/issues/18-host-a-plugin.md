# Host a plugin: audio, editor, state

Type: feature
Status: resolved
Opened: 2026-08-18
Split from: 08

## What is settled

Ticket 08 asked whether hosting is *reachable* and the answer is yes, measured
rather than hoped: every candidate publishes its whole control set through VST3
— Rhodes Anthology 3081, KORG EP-1 4602, KORG SGX-2 3642, NodalRed2x 2443 — and
the one-parameter reading that closed it was Ableton Live's exposure, not the
plugins'.

`tools/plugin_scan.cpp` already finds, instantiates and releases a VST3 through
`juce::AudioPluginFormatManager`. That is the hard half of loading.

## What is left, and none of it is an open question

1. **Audio.** The hosted instrument renders into the section's buffer, and the
   hosted effects run in the layer's chain. Block size and sample rate come from
   `prepareToPlay`; the plugin's own bus layout has to be negotiated.
2. **MIDI.** The section's notes reach the hosted instrument, after the zone
   gate that ticket 15 built.
3. **The editor.** A hosted plugin's own window, opened from the panel — the
   HOSTED block draws PIANO, FX A, FX B and FX C for exactly this.
4. **State.** Ticket 14 ruled how a program carries it: **by name plus the
   plugin's own state blob**. A reference alone breaks when the plugin is
   missing, and there is no way to store a third-party sound by value except by
   asking the plugin for its blob.
5. **The real-time discipline.** Instantiating a plugin allocates and blocks;
   the swap has to reach the audio thread the way `loadSample` already does —
   `try_lock`, never `lock`.

## What decides the shape

Ticket 11 decides whether the hosted instrument's own effects are used or
bypassed, which changes how many instances a program holds. Ticket 12 decides
which owned plugin fills each effect block. Both are answerable now that the
parameters are known to be reachable.

## Resolved 2026-08-18 — the PIANO section is a hosted plugin, and it plays

`source/plugin/PluginHost.{h,cpp}` and `tests/plugin_host_test.cpp`.

### 1. Audio — added, never overwritten

The hosted plugin renders into scratch and is **added** into the caller's
buffer. Handing it the buffer directly would have it overwrite whatever the
section's own engine had already put there, which is what an instrument does to
a buffer, and nothing else in the plugin would have said so. The test holds it:
fill the buffer with 0.5, process with no MIDI, and what was there is still
there.

### 2. MIDI — through PIANO's own zone

The hosted instrument gets the same stream the Sample player does, filtered by
**PIANO's** zone instead of SYNTH's. That is the thing ticket 15 built the zones
for and could not show with one engine: a split now sends the low half of the
keyboard to one engine and the high half to the other, inside one instance.

### 3. The editor — not built

The HOSTED block's four caps still do nothing. Opening a plugin's own window
needs a window, and this processor has no owned component to hang one on when
the panel's editor is closed. Left for when there is a reason to open it.

### 4. State — by name and by value, as ticket 14 ruled

`PluginHost::state` writes the plugin's **path** and its **own blob** into a
`HOSTED` child of the program's tree, and the processor appends it. Either
alone is a program that loads to the wrong thing: a path with no blob loads the
plugin at its defaults, a blob with no path has nothing to give it to.

### 5. The real-time discipline — the shape `loadSample` already had

`load` builds the instance on the calling thread and swaps it in under a lock
the audio thread only ever **tries**. So a load in progress costs a block of the
hosted plugin's audio rather than the whole callback, and the lock is held for
the length of a pointer move rather than the length of a plugin load.

### Tested

`plugin_host_test` **picks a plugin off the machine** rather than naming one —
it walks the instruments ticket 10 measured and takes the first installed, and
says so and skips where none is. Naming one would make the test a statement
about this machine. It checks that the plugin loads and can be dropped, that it
publishes more than an on switch, that a held note makes sound, that the buffer
is added to rather than overwritten, and that the state round-trips into a
second host with the same plugin at the other end.

### One regression this caught, in the envelope

Freeing a voice at silence — ticket 16's change — used `!attacking` as its
guard, and a note-off arriving *before* the attack finished left `attacking` set
for ever: the release branch runs instead of the attack one, so nothing clears
it, and the voice hung at silence. `nsmp_player_test`'s "release frees the
voice" failed on the whole-suite run and named it exactly. The guard is
`releasing || !attacking` now.

## Superseded (2026-11-26)

The PIANO section no longer hosts a plugin. It plays the Nord Piano Library natively: a second
`nsmp::Player` on its own `.npno` (`NordVstProcessor::loadPiano`), gated by `piano.zone`, with the
sustain pedal (CC 64) on both sections. `PluginHost` and its test are removed. A saved state carries
the piano by name (`piano` property); the hosted plugin's child in older states is ignored.
