# 01: Stream the .npno pianos from disk

**What to build:** The PIANO section plays a .npno piano without holding its whole decoded audio in memory. Each stroke keeps only its head in RAM; the rest is read from the file on a background thread while the note plays, as large sampled pianos do. The sound is unchanged, word for word.

**Blocked by:** None (can start immediately)

**Status:** done (2026-12-02); the items under "Left for later" stay open

Why (user, 2026-12-02): `tools/memory_report.cpp` (commit 1260f70) measured the largest piano, Royal Grand 3D XL 6.1.npno: a 218 MB file decodes to 762 MB of 16-bit audio (1372 strokes), and the process holds about 811 MB with it loaded. `loadPiano` decodes everything at load; it keeps no raw copy of the file. About 49 MB beyond the audio is held and not yet traced.

Alternative considered and not chosen: keep the compressed .npno in memory (about the file's size) and decode on the fly per voice, which is probably what the hardware does from its flash. It costs CPU per voice and depends on the codec's decode cost. The user chose streaming from disk.

What the design has to settle (in the first commit, written in `docs/` or this file):
- The head length held per stroke (enough to cover the disk read latency at the worst polyphony), and the resulting RAM, measured.
- Where the decoded audio comes from while streaming: decode the .npno codec in blocks on the streaming thread (the codec is nd-matrix-1's, ported in `source/npno/npno.hpp`), or a decoded cache file on disk. Measure which keeps the audio thread safe.
- The audio thread never waits on the disk and never allocates: a lock-free hand-off of ready blocks per voice, and a defined behaviour when a block is late (counted and reported, never a click in the tests).
- Loops: the crossfaded loops (`npno_decode.py` reads them) must stream or stay resident.

## Design (settled 2026-12-02, before the build)

Measured first, on Royal Grand 3D XL 6.1.npno (1372 strokes, 2 channels), this machine:

- **Today's RAM:** `memory_report` holds +792 312 KB private with the piano decoded, for 762 062 376 bytes of PCM. The 49 MB beyond the audio is traced: 43 818 KB is what `decodeRecord` reserves and never gives back (`frames + kPage * 8` samples per channel, about 8176 spare per channel per stroke); the rest, about 4.4 MB, is the heap's own bookkeeping and the zone tables.
- **Strokes nobody plays:** 537 of the 1372 strokes are kind 1 (damper; `npno_decode.py` says "in no file seen", which is out of date: every stroke of kind 0 has one). No zone points at them, so the player never starts one, and today they hold 346 281 KB of decoded audio for nothing.
- **Codec cost:** decoding the 835 played strokes takes 2.18 s for 55 364 pages: 39 µs per page, which yields 1840 frames on average (about 53 ms of sound at 35 kHz; the shortest page in the file yields 1371 frames, 39 ms). One voice costs the streamer under 0.1 % of a core; 64 voices under 5 %.
- **Disk:** an unbuffered 4 KB random read of the file costs 114 µs median, 178 µs p99, 229 µs worst (400 reads). A page is 2044 bytes, so one read.
- **Pitch:** no note in this piano sits more than one semitone above its root, so a voice reads at most 1.059 × 35000 / host rate stroke frames per output frame: 0.84 at 44.1 kHz.

Choices:

1. **Where the audio comes from while streaming: the .npno itself, decoded page by page on the streaming thread.** No decoded cache file: it would be 3.5 times the bytes to read, something to write at load and to invalidate, for a decode that costs 39 µs a page. `decodeRecord` is split into a page decoder that both it and the streamer call, so the golden test still holds the one codec to the Python. The page carries the predictor history over, so a stroke streams from where its head ends with the history saved at load.
2. **Head: the first 4 pages of every played stroke (at least 5484 frames, 157 ms at 35 kHz; 4 pages × 1840 on average).** The budget it covers: 64 voices struck in the same block, each needing one page read and decoded before its head runs out, is 64 × (229 + 39) µs = 17 ms on this disk, plus the streamer's 1 ms idle poll. Four pages leave about nine times that. Measured RAM: about 24.6 MB for the 835 played strokes (to be confirmed by `memory_report` after).
3. **Loops stay resident.** A sustain stroke keeps `[loopStart - 1, loopEnd + 2)` in memory, the frames its Hermite reads touch once the position has reached the loop: 114 MB on this piano. Streaming the loop instead would need the decoder state at the loop's first page and the two frames either side of the seam, for every pass of the loop; resident is exact by construction. Streaming them is the next step if 114 MB is too much.
4. **Strokes no zone plays hold nothing** (the kind 1 strokes above).
5. **The hand-off is one single-producer single-consumer ring per voice**, 32 768 frames (0.94 s at 35 kHz; a page yields at most 8168), allocated when the piano loads: 64 voices × 32 768 × 2 channels × 2 bytes = 8 MB. The audio thread only reads atomics and the ring: when a voice starts it publishes the stroke and a new generation; the streamer publishes how far it has written, tagged with that generation; the audio thread publishes the oldest frame it still needs. No lock, no system call, no allocation on the audio side. The streamer sleeps 1 ms when it has nothing to do, so the audio thread never has to wake it.
6. **A late block:** when a voice needs a frame the streamer has not written yet, the voice ends there, at once, and a counter goes up. That is the defined behaviour: a voice never plays stale ring contents and never waits. It clicks, which is why the tests require the count to be zero in normal conditions and only count it under the stress run.
7. **The seam with the player:** `nsmp::Player` takes an optional `nsmp::StrokeStream` beside its instrument. With one, a voice reads its frames through it instead of the stroke's vectors, by the same Hermite arithmetic (one function both paths call); without one, nothing changes, which is what the Sample section and its tests get. The piano's instrument keeps each stroke's head in `audio.channels`, so zones, `strokeFor` and `stereo()` work unchanged.

## Results (2026-12-02)

`tests/npno_stream_test.cpp` (ctest `npno_stream`, about 30 s, real-time renders) and `tools/memory_report.cpp`, on Royal Grand 3D XL 6.1.npno:

- **Word for word:** a six-note chord held 8 s (head, streamed span, loop) and one key struck every 60 ms for 2 s with its key-off strokes, at 48 kHz: the streamed render equals the whole piano's float for float, no voice late. Known-bad first: with the streamer stalled the renders part at frame 6199, where the heads run out, and 6 voices are counted late.
- **RAM:** +142 800 KB private held streamed, against +791 088 KB decoded whole (5.5 times less). Heads 17.0 MB (fewer than the 24.6 MB estimated: a head stops at the stroke's end), loops about 114 MB, rings 8.4 MB. A sustain stroke keeps everything from the frame before its loop to its own end (2 MB past the loops), not only up to `loopEnd + 2`: a malformed loop shorter than the read step would otherwise read past what is kept (automated security review).
- **Audio thread:** no allocation (operator new counted during note-ons, note-offs and renders; known-bad: one vector inside that span is counted). No waiting: with the streamer's disk at 500 ms a page, the slowest block takes 2.0 ms; known-bad: a stream whose read takes a lock another thread holds for 100 ms is seen at 108 ms.
- **Late voices under stress,** 64 voices struck at once and held 3 s: 0 late with the disk as it is and with 250 µs added per page; 64 late with 2 ms added. The head length, measured the same way (throwaway, scratchpad): 1 page lets 5 of 64 voices go late at +250 µs, 2 pages none. Four pages is twice what passes.
- **A limit found:** at +1 ms a page every voice goes late whatever the head, because one streamer reading one page at a time gives each of 64 voices a page every 64 reads, and a page lasts about 52 ms: it needs under 0.8 ms a page. This SSD reads one in 0.23 ms at worst; a spinning disk would not keep 64 voices fed without reading several pages per request.
- **CPU on the audio thread:** 64 voices first cost 1.52 ms a 512-frame block streamed, against 0.69 ms from the whole piano (2.2 times): every Hermite tap looked up its region. Since a fast path reads the four taps straight from their region when they share one (head, ring or loop), with the general lookup only across a boundary: fastest block 0.60 ms streamed against 0.53 ms whole (1.13 times), against 2.1 to 2.4 ms before it, the two builds run alternately in one throwaway bench (scratchpad) on a loaded machine. Still word for word.
- **Offline renders:** a host bouncing faster than real time outruns the streamer, and every voice held past its head went late: `panel_audio` (200 blocks rendered as fast as possible, a key held under the pedal) failed on it. The processor now passes `isNonRealtime()` to the piano each block, and offline a voice waits for its frame, up to 2 s. Real time is unchanged. `npno_stream` renders the scenario offline at full speed and gets the whole piano's output word for word.
- **Idle poll:** the streamer's 1 ms sleep lasts up to a timer tick on Windows (15.6 ms at the default resolution); the head covers it.

- [x] A held chord and fast repeated notes on the largest piano render word-identical to today's fully decoded playback (`npno_golden` and a new render comparison), the check seen failing first on a known-bad input (e.g. a head one block too short with the streamer stalled)
- [x] Memory with the largest piano loaded measured by `memory_report` before and after; the 49 MB overhead traced
- [x] No allocation and no blocking call on the audio thread (a test that would catch one)
- [x] Late blocks counted under a stress run (max polyphony, slow disk simulated); zero in normal conditions
- [x] Every suite green; /code-review and /simplify on the diff, plus an architecture review (new thread, new seam between the PIANO voices and the file)

## Left for later (reviews of 2026-12-02)

- Several pages per read, for a disk slower than 0.8 ms a page at 64 voices.
- `lateVoices()` is counted but nothing in the plugin shows it.
- Measured and settled since: **the streamer runs at THREAD_PRIORITY_HIGHEST.** Throwaway A/B bench (scratchpad), the two builds alternated three times, a 64-voice burst held 3 s, one spinning thread per core at normal priority as a build does: at +500 µs a page 12, 34 and 64 voices late without the priority, 0, 0 and 0 with it; at +700 µs 64, 64 and 64 against 8, 7 and 6. (One run with it went erratic, 64 late at +0 and none at +500, on a noisy machine; the bench's render thread was not at a host's priority.)
- Two things in the test harness hid this, both fixed: the simulated disk delay waited with `yield`, which on a loaded machine hands a whole quantum to any ready thread, so "+250 µs" was milliseconds (it now spins); and the test rendered on a normal-priority thread, which a build preempts as no host lets it (the test now runs its renders at THREAD_PRIORITY_TIME_CRITICAL, as a host's audio thread). After both, `npno_stream` passed three runs in three with the machine at 88 to 100 % and a spinning thread per core.
- Offline, a voice whose frame never comes waits 2 s before it ends (each voice, under the processor's lock).
- The streamed instrument's strokes hold only their heads in `audio.channels`; the length comes from the stream. A `frames` field on `nsmp::Stroke` would say it in the data, but `nsmp.hpp` is shared with the SYNTH section.
