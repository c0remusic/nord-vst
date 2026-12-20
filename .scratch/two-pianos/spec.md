# Two pianos: PIANO A and B each play their own

Status: approved by the user on 2026-12-16 ("Oui, avant v1", then "Lancer le plan").

Today the plugin has one piano, one set of piano settings and one effect chain; only ON and LEVEL are a
layer's, and the first lit layer's LEVEL is the gain. The Stage 4 has two Piano layers, each with its own
piano, settings, zone and effects (manual v1.6, p. 23). Of the 314 factory programs with PIANO on, 72 light
both layers and 66 of those play two different pianos (counted with `tools/ns4_decode.py`).

## Decisions

1. **Ids.** Every PIANO setting and effect is a layer's: `piano.a.touch`, `piano.b.mod2.rate`. The old ids
   (`piano.touch`) are gone, and with them a host's automation of them, as SYNTH's were in analog-port
   ticket 19. `piano.a.on` and `piano.a.level` stay. New: `piano.focus`, `piano.fx.focus`, `piano.fx.group`
   (the firmware's `layerFocusPno`, `fxLayerFocusPno`, `effectsSectionModePno`). `fx.focus` stays PIANO,
   SYNTH.
2. **The sounds** are two properties of the state, `piano.a` and `piano.b`, the file's name each.
3. **An old project sounds the same** (state version 7). Its tree is rewritten before it is applied: both
   layers take the old settings, effects and Morphs; the piano goes to A, and to B too when B alone was lit;
   with A and B both lit, B goes off, because it made no sound. The focus goes to the layer that played.
4. **The rack has five layers**: PIANO A, PIANO B, SYNTH A, B, C. GROUP shares in its own section, GLOBAL in
   all five.
5. **64 voices a layer**, each with its own player, stream and streamer thread. The firmware keeps 114 voice
   records for the whole piano (VERIFIED in nd-matrix-1, `piano-dsp-path.md`); that this is its polyphony
   limit, shared by the two layers, is ASSUMED there, so it is not copied.
6. **PIANO's LEVEL Morphs** are imported (16 of the 314 programs have one on a lit layer).

## Tickets

1. `issues/01-rack-five-layers.md`
2. `issues/02-two-players-and-their-parameters.md`
3. `issues/03-import-both-layers.md`
4. `issues/04-a-and-b-keys.md`
5. `issues/05-measure.md`
