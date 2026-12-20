# 14: Arpeggiator

**What to build:** The arpeggiator plays from the panel with the firmware gate, rate and presets.

**Blocked by:** 03 A playable ANALOG voice, end to end

**Status:** done (2026-12-02)

- [ ] The arp timing matches its firmware goldens
- [ ] Every stage ported here is word-identical to nd-matrix-1's per-stage goldens or Python bit-exact models, and the check is seen failing on a known-bad input first
- [ ] `panel_audio_test`: a note sounds, and each new control moves the sound; the check fails with the new unit skipped
- [ ] Latency measured by impulse response, unchanged or re-aligned across the layers
- [ ] Panel gate green (layout_check, painter_check flat and --table, emit_layout --check) and every suite green
- [ ] The worst-case bench (the 46-voice pool at 2F, 48 kHz) stays under the budget fixed by ticket 03, or the overrun goes to the user
- [ ] Before the commit, /code-review and /simplify run on the diff, and when it spans several blocks (voice, filter, decimator, rack, panel) an architecture review too (the codebase-design skill: depth, seams, locality)

Plan: `.scratch/synth-analog/map.md` and its tickets 05, 06, 07, 08 and 09. Source rule: a direct port of nd-matrix-1's firmware routine, held to its goldens; an engine-only part only where ticket 05 takes it.


## Prefactor (from ticket 12's review, 2026-12-01; not done there)

- The key state of `AnalogSection` (`keyDown_`, `keyVelocity_`, `outranked`, `fallback`) into a
  small type of its own, shared with the arpeggiator (press order, KB HOLD).
- The arp's steps merged into the processor's MIDI event loop as timed events.
- MONO / LEGATO as a voice-policy module mirroring nd-matrix-1's `voice_alloc.rs`.
- Who owns a SAMPLES voice's stroke: `Slot::zone` / `Slot::stroke` against
  `AnalogVoices::play[lane].stroke`.

## Decisions (user, 2026-12-02, on the phase 1 research)

Phase 1 ran nd-matrix-1's code-only unicorn tools on `content/firmware/ns4_bank0_CODE.bin`: the 128 rates, the player's events on both grids and the 28 presets all match (scratchpad `t14/`). The user kept every recommendation:

1. Timing: port the firmware clock and player at their 1,500 Hz call cadence (double phase in 24 kHz units), then place the instants at host samples (under 0.7 ms jitter, word-identical to the replay events).
2. RANGE: first locate and port the firmware walk around 0xC01E81DC; fall back on nd-matrix-1's fitted `SPAN_KNOTS` only with the user's agreement.
3. Note order: pitch order (the captures; press order never separated).
4. Tempo: free run only in the first commits; MST CLK on the host tempo later, as its own step with the user's agreement.
5. KB HOLD: nd-matrix-1's latch until the next first key-down (engine-only, ASSUMED). KB SYNC left off; the free clock is never reset at key-on.
6. Steps go through the normal `play()` path: MONO and LEGATO apply, LO/HI does not filter steps (engine-only).
7. SAMPLES: a step's note-off fires its key-off stroke (inferred from the shared key-off word).
8. Velocity: each pool note keeps its source key's velocity (engine-only); accent waits for the pattern editor.
9. Poly mode in; RANDOM, ZIG ZAG and Gate mode deferred; step pan goes with ticket 17. The Wave 2's arpeggiator and gate sequencer are ticket 18: keep the seams open for them.

## Built (2026-12-02)

Commits, in order:
- 40a7c82, 95c832b, 7705da0 and 3fa30b1: the prefactors. KeyState; the voice path
  (trigger, untrigger); the render hook; the SAMPLES stroke ownership, answered with no
  change.
- 7fe377b: `arp.h` and the oracle.
- e7536d1: a test kept off main's stack.
- then the panel and the docs.

The details are in `docs/synth-spec.md`, section "Arpeggiator, ticket 14".

- RANGE (decision 2): the firmware law was found next to 0xC01E81DC, in the Glue at 0xC011BC50.
  Octaves = v >> 5; partial notes = (v >> 3) & 3 up to 95, 0 above. It feeds the walk
  0xC01DC280, ported for UP, DOWN and UP/DOWN. nd-matrix-1's SPAN_KNOTS are not used. The
  law matches every capture their brackets hold.
- Found in the listing, beyond the phase 1 research:
  - the pattern objects run on the boot grid 0xC02BC1A0, set by the rate update from the
    flag [obj+0xC];
  - the step the walk plays is the absolute arp note index of the free clock, so the first
    note after a key-down depends on the clock;
  - POLY plays a single voice under MONO or LEGATO.
- The walk is the same routine as the separate session's `arp_walk.h` (branch
  claude/epic-easley-3ba9e7). That branch was not pulled in. When it merges, its RANDOM and
  ZIG ZAG go in at `arp_detail::walkIndex`. Its UP / DOWN / UP/DOWN and this port should
  then be made one: both are held to firmware runs.
- ASSUMED, engine:
  - free run from prepare();
  - a rate change placed at the previous tick;
  - RUN or the last key up releases the step at once;
  - RUN switched drops the keys held across the switch;
  - KB HOLD acts on the arpeggiator only;
  - a block dropped by the load lock pauses the arp.
- **Open:**
  - the firmware's key-up path;
  - the meaning of the grid flag;
  - whether KB HOLD should hold plain notes with RUN off (the user's call);
  - a note-off in a block dropped by the load lock is lost, which predates the arp.

## RANDOM and ZIG ZAG (2026-12-02, after the Wave 2 research merge)

The Wave 2 research branch (claude/epic-easley-3ba9e7) is merged. The Stage 4 has both: the
Glue registers Edt_Syn_kArpDir (id 0x110, 0..3) and Edt_Syn_kArpZigZag (id 0x111, 0..1) at
0xC01AA06C..; its case 0xC011C0A8 writes UP, DOWN, UP/DOWN, RANDOM to the walk as 0, 1, 2, 4
and its case 0xC011C530 writes ZIG ZAG as the value != 0 (both run); the walk 0xC01DC280 has a
RANDOM branch (jump table 0xC01DC2A8, code 4 at 0xC01DC314) and a ZIG ZAG branch ([+0x2C] == 1,
0xC01DC3F0). Decision 9's deferral of RANDOM and ZIG ZAG is closed; GATE stays out.

- One walk: `arp_walk.h` kept (every branch of 0xC01DC280, held to the Wave 2 run), `arpStep`
  calls it; `arp_detail::walkIndex` and arp.h's own walk are deleted. The Stage 4 oracle now
  runs RANDOM and ZIG ZAG through the note-on: 10,290 steps, 0 off. Both goldens seen failing
  on a mutated LFSR polynomial and ZIG ZAG map (Stage 4 2,169 steps, Wave 2 20,309).
- Panel: `synth.arp.dir` gains RANDOM, `synth.arp.zigzag` is a new host parameter.
- ASSUMED: RANDOM's two generators belong to the arpeggiator, seeded once when it is built (the
  firmware's are globals seeded at boot, shared by the layers).
- Host automation recorded on the three-entry direction list lands elsewhere on the four-entry
  one (normalized positions); saved states keep their index.

## The open questions, answered from the firmware (2026-12-02, code-only, scratchpad `t14b/`)

- **Grid flag (VERIFIED, read):** the rate update reads [obj+0xC] at 0xC011A53C..0xC011A55C: 0
  picks the straight grid 0xC02BBF98, any other value the boot grid 0xC02BC1A0. Its only writer
  is the pattern constructor (1, at 0xC00FD7B8 / 0xC00FD814); nd-matrix-1's
  arp-gate-flag-trace saw no write after boot. Meaning: the gate length with PATTERN off (on
  record at 0, off record at 0x55555 of each 0x80000 step): 2/3 on the boot grid. The engine
  matches; its straight grid is unreachable.
- **Key-up (VERIFIED, unicorn run of the arp engine, vtable 0xC02FC520):** key-on (0xC01DCD04)
  and key-off (0xC01DCBA0) update the key pool before testing RUN, so the pool tracks every key
  with RUN off. With RUN on, a key-up, the last one included, removes the key and releases
  nothing: the sounding step ends at its own off record. RUN off (0xC01E8518) releases at once.
  A key held while RUN is switched on stays in the pool and is arpeggiated. Engine changes: the
  last key up does not stop the step; keys held across a RUN switch stay.
- **KB HOLD (structure VERIFIED, release semantics open):** KB HOLD is its own filter
  (vtable 0xC02BBC04, built at 0xC0123340), wired upstream of both the arp engine and the voices
  (0xC01233BC..0xC01234A4). With hold on, a key-up is swallowed with RUN off or on. So it holds
  plain notes with RUN off; the engine's "arpeggiator only" is wrong. What a hold release frees
  needs the booted zone and store state (no SRAM image here): "latch until the next first
  key-down" stays ASSUMED, plausible from the code (0xC00C6C40.., 0xC00C6F2C).
- Seen, not ported: a key-on with an empty pool can play a step at once (0xC01DCE20..0xC01DCE3C).

## Key path ported (2026-12-02, the user's three approved points)

- The engine follows the key-up and RUN answers: the pool tracks every key, RUN on or off
  (`Arpeggiator::keyDown` / `keyUp`, which pass a key on to the voices with RUN off); with RUN on
  a key-up releases nothing, the last one included; RUN switched releases the sounding step,
  then sends the voices all-notes-off (the engine's word 0: its own word 0, 0xC01E8104, is its
  all-notes-off, INFERRED), and the pool stays.
- KB HOLD is `KbHold` (`key_state.h`), upstream of the arpeggiator and the voices, as wired in
  the firmware: with hold on, key-ups are swallowed, RUN on or off. ASSUMED, kept: what it frees
  (the held keys at the next first key-down, and at hold off those not down; 0xC00C6C40..,
  0xC00C6F2C). The harness frees nothing at either point (no booted zone and store state), so the
  oracle does not run a release.
- Oracle: `tools/ndm1_arp_oracle.py` runs the filter, the engine (its constructor 0xC01E8644) and a
  recording sink on unicorn: four scenarios of key-on, key-off, RUN, KB HOLD and steps
  (`kKeyPaths`). `synth_arp_test` holds the pool and what reaches the voices after each action,
  word for word; the three old behaviours each show on it. `panel_audio_test`: KB HOLD holds a
  plain note with RUN off; the step sounds on after the last key up until its off record. Both
  seen failing on the old engine first.
- The ASSUMED entries "RUN or the last key up releases the step at once", "RUN switched drops the
  keys held" and "KB HOLD acts on the arpeggiator only" are retired; RUN off's release at once is
  now VERIFIED.
