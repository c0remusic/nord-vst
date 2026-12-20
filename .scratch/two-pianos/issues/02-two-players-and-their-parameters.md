# 02: Two players and their parameters

Status: ready-for-agent, built (2026-12-16), the full gate pending
Blocked by: 01

**What to build:** spec decisions 1 to 3 and 5. Each PIANO layer has its player, its stream, its settings,
its zone, its effects and its ladder (the two ladders shared one chain's peak). `loadPiano(file, layer)`,
as `loadSample`, the focused layer by default; `openLater` can name the layer. The panel's PIANO parts move
the focused layer's parameters, as SYNTH's do.

- [x] Two pianos loaded, both layers lit: each key plays both, each through its own settings, zone and effects
- [x] A state from before opens as spec decision 3 says, for each of the four cases of ON; seen red first
- [x] Both pianos, their settings and their Morphs come back from a project and from a `.nordprog`
- [x] GROUP shares between PIANO A and B only, GLOBAL between the five layers
- [x] Each ladder shows its own chain's peak
