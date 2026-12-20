# 28: A raw sample's own settings (its `sty` section)

Status: built for v1, KEEP EDITS with it

The user's report (2026-12-16): changing a sample neither loads nor resets any setting.

On the Stage 4 (manual p. 28; OS v1.66, the writer at 0xC01106AC, run on 12 files that differ in `sty` and on
17 patched copies of one, every parameter equal to this), a sample chosen on the panel:

1. puts the layer's sound block (the 37 `Edt_Syn_k...` parameters of domain 0x12) to its defaults, Morphs to none;
2. turns FILTER off; LFO amount, oscillator envelope amount, coarse and fine tune to 0; BRIGHT off and dynamics to
   NATURAL, from NO DYN or FAST ATK too; AMP ENV ATTACK 0, DECAY 127, RELEASE the largest of `sty[79..81]`;
   VIBRATO AMOUNT 25; VIBRATO RATE `(sty[7] - 1) * 127 / 126` rounded down, or 74 when `sty[7]` is 0;
   AMP ENV VELOCITY `sty[3]` (0 above 3) when `sty[90]` is 0, else: `sty[3]` 0 gives 0 if `sty[4]` is 6 and 1
   otherwise, 1 gives 2, 2 and 3 give 3;
3. turns FILTER's and the LFO's GROUP off. The other layers keep their values: nothing is shared (run).

Left alone: octave, KB ZONE, voice mode, glide, vibrato mode and delay, OSC UNISON, the pedals, the arpeggiator and
its GROUP, level, the effects. The sample the layer plays, chosen again, sets nothing (run).

## Built

`nsmp::parseSty` reads the values, `panel::sampleSettings` (SoundInit.h) makes the block, and
`NordVstProcessor::openLater` writes it: the one way in of the SAMPLE dial, the lists and the browser. A program, a
project and a SYNTH preset do not pass there with a raw sample, and keep their own values. Test: `stage_preset`.

**3.x files, INFERRED.** The Stage 4's loader refuses them: it asks for a `map` of version 21, theirs is 12 or 14.
Their `sty` has 24 bytes. Over the 46 sounds our library holds in both formats, byte 3 equals the 4.x RELEASE on 21
(shuffled pairs: 10 at most in 300 draws) and byte 4 in thirds of 127 equals its VELOCITY on 29 (24 at most), so
both are used. No byte follows the vibrato's rate: 74, the default.

**Undo.** Each parameter reaches the host on its own, as for SOUND INIT and a preset: JUCE gives no way to join the
edits of several parameters in one action.

## KEEP EDITS

The sample changes, the layer keeps its edits: WAVEFORM held while the SAMPLE dial turns, on the Stage 4. Here Shift +
click on a sample's row, in the MENU display's list and in the browser, and Shift + the SAMPLE dial (the user, 2026-12-16);
the layer still comes on, in SAMPLES. Shift + a category, or CAT's dial, is as without it. For two seconds after
such a load the SYNTH display shows SAMPLE LIBRARY with KEEP EDITS in the place of its dials' names: the words are the
Stage 4's, their place the plugin's own.
