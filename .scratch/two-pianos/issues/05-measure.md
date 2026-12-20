# 05: What two pianos cost

Status: ready-for-agent, built (2026-12-16)
Blocked by: 03

**What to measure**, against one piano, on the two largest pianos of the library: private memory held, time
to open a program that names both, render time of a 128-frame block at 48 kHz with both layers playing and
the pedal held, and late voices under that load.

- [x] The four numbers, the machine and the build written here, and the open-time one compared with decoding
      the two pianos at once

## Measured (2026-12-16)

Ryzen 7 3700X, Windows 11, Release, the tree at 4825dde, with a one-off program that is not committed.
PIANO A is Astoria Grand XL (208.5 MB), PIANO B Royal Grand 3D XL (208.0 MB), and the recent piano kept
beside them White Grand XL (203.7 MB). The files were in the system's cache, so a first open from the disk
takes longer. **Other sessions were building on the machine during the run, so read every time as an upper
bound:** it was meant to run again on a quiet machine, and there was none.

| | None | A | A and B | And the recent one |
|---|---|---|---|---|
| Private memory, MB | 17.8 | 170 | 312 | 453 |

A piano costs 140 to 155 MB. All of it comes back when the processor goes (13.4 MB left).

| Open, warm cache | ms, median of 5 (range) |
|---|---|
| A program with A | 622 (596 .. 669) |
| A program with A and B | 1116 (1094 .. 1163) |
| The two pianos decoded one after the other, as a program's are | 1243 (1176 .. 1510) |
| The two pianos decoded at once | 876 (813 .. 951) |

Decoding at once would save about 30 %, no more, because one decode already uses every core. Not done: the
decode is off the message thread, so the wait blocks nothing.

Render of a 128-frame block at 48 kHz, 64 voices a layer, pedal held; three runs of each case:

| µs, of the 2667 a block has | Mean | 99th percentile | Late voices |
|---|---|---|---|
| A | 386 .. 448 | 618 .. 659 | 0 |
| A and B | 637 .. 764 | 952 .. 1009 | 0 |
| A, its six effects on | 667 .. 733 | 1018 .. 1076 | 0 |
| A and B, theirs on | 1055 .. 1115 | 1400 .. 1474 | 0 |

The second piano adds about 0.35 ms to a block. Both layers full, every effect on, take 55 % of it at the
99th percentile. In 6 of the 12 runs the worst block went past its 2667 µs, up to 13 ms, with one piano as with
two. **That is the machine, not the plugin:** a second run (the tree at 12ad307, 5 to 12 compilers running)
also counted the processor time the audio thread itself used. Its longest block took 1.75 ms of its own, with
both layers full and every effect on, and no block in 12 runs used 2667 µs; the 2 that went past it on the clock
were held up by other programs. That heavier load put the 99th percentiles of the table at 0.85, 1.23, 1.27 and
1.68 ms, 63 % of a block at most.

Peaks in dBFS, LEVEL 1.0, `kHeadroom` untouched:

| | A | B | Both |
|---|---|---|---|
| Four notes at velocity 76 | -18.2 | -19.9 | -16.7 |
| Ten notes at 127, pedal | -3.8 | -5.9 | -0.8 |
| Four notes at 76, GLOBAL REVERB | -10.2 | -12.0 | -8.7 |
| Ten notes at 127, pedal, GLOBAL REVERB | +4.2 | +2.0 | +7.1 |

Two dry pianos stay under full scale. With GLOBAL REVERB one piano alone already goes over it, and the second
adds 3 dB. No gain was changed.

Threads: one streamer per piano held, so two, and a third for the recent one, which no voice plays. Voices:
64 a layer is `nsmp::kMaxVoices`, this plugin's own number (spec, decision 5).
