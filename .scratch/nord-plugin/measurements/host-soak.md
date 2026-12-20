# The plugin played for 30 minutes as a host does (2026-12-16)

For v1's criteria 6 (no dropout at 128 frames, 48 kHz), 7 (project recall) and 8 (30 minutes without a
crash). The tool is `nordvst_host_soak` (`tools/host_soak.cpp`, whose head says what it plays, what stops it
and how to replay); it is not a test and the gate does not run it. Ryzen 7 3700X, Windows 11, Release, the
whole content folder: 384 programs, 480 section presets, 816 samples, 82 pianos.

## Thirty minutes in real time

The tree at d6ee27f, `--seed 23 --minutes 30 --chapter 5 --pace --past-voices --skip bypass,recall`: one
engine from end to end, 33 minutes with the silences. **Other sessions were compiling, up to 51 compilers at
once, so read the times as an upper bound.** No crash, and every sample finite.

| µs, of the 2667 a block has | Median | 99th centile | Worst |
|---|---|---|---|
| The audio thread's own processor time | 722 | 1547 | 2363 |
| On the clock | 752 | 1714 | 6697 |

- No block used its whole time by itself. 91 of 739 677 (0.012 %) went past it on the clock.
- **15 blocks were dropped** (played silent because a load held the lock, `blocksDropped`), and **1 piano voice
  came late**. The run was on a full machine; whether a quiet one drops any is not measured. A shorter run of
  the same seed, up to 63 compilers, dropped none in 17 minutes.
- Up to 182 voices sounded at once.
- 38 voices of PIANO B did not end (below), so the run counts as failed.

Peaks, no gain changed:

| dBFS | Block | What played |
|---|---|---|
| +7.8 | 488925 | Roto EP Ondre J, 132 voices, the pedal or the releases alone |
| +7.7 | 108256 | Studio Grand 1 YaC7 Lrg in a layer, 75 voices |
| +7.4 | 238563 | Ultimate Ballad, 94 voices |

The load often lights every layer, where a program leaves some out, so these are louder than the programs alone.
Shorter runs on the tree before the two pianos went higher, +13.9 and +14.1 dBFS on Nox Split, with and without
automation.

## Thirty minutes as fast as it goes

`--seed 22 --minutes 30 --chapter 3 --skip bypass`, the same tree: PASS. Ten projects opened in a fresh instance
came back with the same parameters, sounds and Morphs, and played the same phrase to the bit. 464 of 464
parameters automated.

## Three more seeds, bypass included

The tree at 3c43d5f, `--minutes 30 --chapter 3 --past-voices`, nothing skipped, as fast as it goes. No crash,
every sample finite, no key left down, 468 of 468 parameters automated. All three count as failed, for the
piano voices that do not end (2 below) and for nothing else.

| Seed | Projects that came back, phrase to the bit | Voices not ended, at block | Highest peak |
|---|---|---|---|
| 101 | 10 of 10 | 1 of PIANO A, 604844 | +11.6 dBFS, block 5661, Samba Mk II, 46 SYNTH voices, no key down |
| 102 | 10 of 10 | 8 of PIANO B, 699436 | +7.4 dBFS, block 421663, Solo n Walk B3 |
| 103 | 10 of 10 | 1 of PIANO A and 9 of PIANO B, 459016 | +10.3 dBFS, block 394521, Frozen Time Whl |

- Seed 101 first stopped on a project whose phrase differed (block 422281). It was the tool's fault: SYNTH A and
  B had ARP on RANDOM, whose generators are seeded once and go on, as the firmware's do from boot, so one
  instance prepared twice differs from itself as much. The phrase now plays RANDOM as UP; the run above is the
  one after that change. Seeds 102 and 103 ran before it.
- Their worst own times, 5478 to 7144 µs, say nothing of a host: offline, a piano voice spins until the disk
  answers (`stream.hpp`), which counts as its own time; that those blocks did spin was not recorded, and seed
  101's was not played again. The same events in real time, seed 102's first chapter and 103's first two, which
  held the worst blocks of those two runs: 2309 and 2052 µs, no block past its time by itself, no late voice,
  2 blocks dropped under a load in 9 minutes.

## The same seeds once both defects are fixed

The tree at 838a80c (8035e5e's decay of a held piano note, PIANO 5.4 dB louder), neither `--skip` nor
`--past-voices`: **seed 4 in lockstep and seeds 101, 102 and 103 for 30 minutes as fast as they go, all PASS.** No
voice left, thirty projects of thirty back to the bit, 475 of 475 parameters automated. Seven parameters are new,
so the automation is not the one of the runs above, and a peak does not compare to the dB.

| Seed | Highest peak | Highest with a piano sounding |
|---|---|---|
| 4 | +6.7 dBFS, block 15056, Pearl Upright XL 6.0 | the same |
| 101 | +11.7 dBFS, block 5639, Samba Mk II, 47 SYNTH voices | +8.4 dBFS, block 125602, Hi-Fi Grand |
| 102 | +8.5 dBFS, block 78821, Logical Wurly, 30 SYNTH voices | +7.4 dBFS, block 431552, EP8 Nefertiti XL 6.2 |
| 103 | +10.3 dBFS, block 437472, Grand EP Whl, 78 PIANO and 42 SYNTH voices | the same |

57 to 66 blocks were dropped under a load in each of the three; as fast as it goes, more audio passes during a
load than in real time, so those counts say nothing of a host.

## Found

1. **A key let go under the host's bypass stayed down.** `--seed 4 --minutes 1 --chapter 1 --lockstep`, block
   17416. Fixed by aa3d5af; on 3c43d5f the same run passes that block, with the same key-up under the same bypass.
2. **Undamped piano keys never end.** The same command on 3c43d5f, block 67501: Pearl Upright XL 6.0, note 92,
   released, its damper at 0 dB and falling by 0 dB a second. On d6ee27f, struck at 100, let go and rendered for 120 s, 134
   keys of 9 of the 82 pianos still hold a voice, the loudest at -38.5 dB of its start. They fill the layer's 64
   voices: 38 of PIANO B's in the real-time run. Fixed by 8035e5e; the sweep of every key was not played again.

## What it does not see

- A key lost under KB HOLD, which keeps its keys by design, until the chapter's end.
- The notes ARP's RANDOM draws after a recall: they are not those of the instance that was saved.
- A wrong sound that is finite, ends, and comes back the same in both instances.
- Live itself: the calls are those of JUCE's VST3 wrapper, read in its source.
- Other block sizes and rates, and two instances at once.
