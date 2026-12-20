# 18: The Nord Wave 2's arpeggiator modes and stereo gate sequencer

**What to build:** The arpeggiator gains the Wave 2's RANDOM and ZIG ZAG walks and its stereo gate sequencer (length, divider, accent, duration and pan per step, trigger mask and shape, stereo), ported from the Wave 2's own ARM routines, beside the Stage 4's arpeggiator of ticket 14.

**Blocked by:** 14 Arpeggiator, 17 A stereo SYNTH section

**Status:** resolved (research, 2026-12-02; see Answer)

Why (user, 2026-12-02): while ticket 14 was being scoped, the user asked to bring in the Nord Wave 2's functions too. The plugin is already an assumed hybrid (Electro panel workflow, Stage 4 effects); the Wave 2 is the engine the Stage 4's synth derives from.

What is known:

- The arpeggiator runs on the ARM, not the DSP. Ticket 14's research ran nd-matrix-1's code-only unicorn tools (`ns4_arp_gate.py`, `ns4_arp_player.py`, `ns4_arp_presets.py`) on the Stage 4 image and matched every rate, pattern and gate. The same method should run the Wave 2's ARM routines: same CPU and container format (Wave 2 OS v1.24 in Downloads, unpacked in the scratchpad's `wave2_out`). Not yet tried.
- The Wave 2 ARM strings carry `kGateSeqLength`, `kGateSeqDivider`, `kGatePtnAcc`, `kGatePtnDur`, `kGatePtnPan`, `kGateTrigMask`, `kGateTrigShape`, `kGateTrigDuration` (and `...R`), `kGateStereo`, and directions Up, Down, Up/Down, Random (W2 0x1dd048..0x1dd7e0, table W2 0xff348).
- "Absent from the strings" proved unreliable: the Stage 4 has Inv Saw and S/H LFO waves the string diff called Wave-2-only (ticket 13's research). Every Wave-2-only claim is checked in the code before it is built.

Open (the separate Wave 2 firmware exploration session answers these first):

- Where the Wave 2's arp walk, RANDOM, ZIG ZAG and gate sequencer routines are, and whether the unicorn method runs them.
- How the gate sequencer reaches the sound (note events, or an amplitude gate like the Stage 4's Gate mode).
- Which panel controls it needs that the Stage 4 panel has not (pattern edit, length): host parameters or panel additions, the user's call.

- [ ] Every routine ported word for word against unicorn runs on the Wave 2 image, each check seen failing first
- [ ] The Stage 4 arpeggiator of ticket 14 unchanged when the Wave 2 modes are off
- [ ] Stereo step pan through ticket 17's stereo section
- [ ] Panel gate and every suite green; /code-review, /simplify and an architecture review before the commit

## Update (2026-12-02): RANDOM and ZIG ZAG are the Stage 4's

The research branch is merged (`docs/research/wave2-firmware.md`). RANDOM and ZIG ZAG are not
Wave-2-only: the Stage 4's Glue writes them (Edt_Syn_kArpDir id 0x110, case 0xC011C0A8 mapping
RANDOM to walk code 4; Edt_Syn_kArpZigZag id 0x111, case 0xC011C530) and its walk 0xC01DC280 has
both branches. They were wired under ticket 14, from the Stage 4 image. What stays here: the
Wave 2 player's missing 0x10000 hit window (the one code difference found), and the gate
sequencer, which the research reads as the Stage 4's pattern under new names (its v0-only
trigger fields are a converter's input). Whether anything Wave-2-only is left to build is the
user's call.

## Answer

Resolved by research on 2026-12-02 (`docs/research/wave2-firmware.md` section 1): the Wave 2's
arpeggiator and gate pattern engine is the Stage 4's. Compiler, record player, rate update, rate
table and the 28 presets agree on every input run in unicorn; the only code difference is the
player's missing `0x10000` hit window. RANDOM and ZIG ZAG are Stage 4 functions too: the note walk
is the same routine in both images (Stage 4 `0xC01DC280`, Wave 2 `0xC012936C`) and is ported in
`source/synth/arp_walk.h`, held by `tests/arp_walk_test.cpp`. The trigger gate sequencer
(`kGateTrig*`, `kGateStereo`) is obsolete in OS v1.24. Nothing Wave-2-only is left to build here:
ticket 14 uses `arpWalk` for its directions and ZIG ZAG. `kGateSeqDivider` and `kArpTarget` go to
the fog of `.scratch/wave2-port/map.md`.
