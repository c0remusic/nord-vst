# 74 The sample filter, ported

Type: task
Status: resolved
Blocked by: 73

## Question

Ticket 73 found the sample filter's words, the key-on cutoff, the routine at the end of the
sample voice routine `0x1243A9` and a way to feed it. Port it, held to goldens from the firmware.

## Answer

`w2::SampleFilter` and the four word laws in `source/synth/w2_sample_filter.h`, held by
`tests/w2_sample_filter_test.cpp` (ctest `w2_sample_filter`). Detail:
`docs/research/wave2-firmware.md` 2.2.70.

- **Goldens.**
  - `smpflt-words.json` (`tools/wave2/w2_smpflt_words.py`, the booted ARM): 61 MIDI events
    over the five ids, each event's four words or none.
  - `smpflt.json` (`tools/wave2/w2_smpflt.py`, the oracle in bank 4): 18 cases over type,
    Freq, KbdTrk, VelAmt, note and velocity, with noise, loud noise and a step fed to voice 0. Per
    case, voice 0's eight samples at the filter's entry and exit every pass from 296 to 499, the
    voice block after the key on's pass and the next, the two tables and the clip word.
  - `bank4-core1-words.txt`: the ARM's bank-4 words, which the oracle cases replay (the filter
    runs in bank 4 only).
- **Port.**
  - Word laws: type `enable ? min(type, 1) : -1`; Freq `(v - 64) << 24`; KbdTrk `-k / 3`
    rounded down for 0..3; 4 and 5 write nothing and leave the value (2 then 5 writes nothing),
    and an edit that leaves the value unchanged writes no word; VelAmt `v << 24`.
  - Key on: zeroes the states and computes the cutoff. Two facts the goldens taught, beyond
    ticket 73's model: velocity 127 is `0x7FFFFFFF`, not `0x7F000000` (`0x120315`), and the
    additions saturate (Freq 127 with VelAmt 127 and velocity 127 gives `+0.5`, not `-0.5`).
  - Per pass: c1 and c2 interpolated from the two tables by the cutoff, then the channel
    filter's stage twice per sample and lane (`filter_detail::stage`, shared with `w2::Filter`).
    Type 0 writes stage 1's output, type 1 stage 2's, -1 leaves the sample.
- **Measured.** 18 of 18 cases equal word for word: 28656 sample words, the block words, 259
  table words and the clip word. Negative controls, each failing at least one case: the lanes
  swapped, the states kept at the key on, the note an octave up, the type taken without Enable.
  Seen red on the port: without the velocity-127 rule the case
  `freq=0,velamt=127,vel=127,kbd=3,note=0` fails (16 block words, 1590 samples); with wrapping
  additions, `freq=127,velamt=127,vel=127` fails (16, 1588).
- **Oracle note.** sharc-org prints a pass's trace lines after its `pass N:` line; the routine
  does not run for voice 0 on the key on's pass (as the channel filter), and the filter runs
  before the key on with the boot's type -1 (the samples pass unchanged, the states run).

## Not done

- The plugin: done in ticket 75 (host parameters on the SAMPLES voice).
- The rest of the sample voice routine: the interpolator and gain before the filter
  (`0x1243A9..0x1245E3`), the gain and lane mix after it (`0x12471B..0x12474B`).
- An edit of Freq, KbdTrk or VelAmt during a held note: the cutoff is computed at the key on
  only (listing); no run checks it.
- How the Enable edit reaches message `0x51` (ticket 73).
