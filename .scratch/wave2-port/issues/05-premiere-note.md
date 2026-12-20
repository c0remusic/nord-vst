# 05 The oracle plays one Wave 2 note

Type: task
Status: resolved
Blocked by: 04, 06

## Question

Replay the writes the route of ticket 04 produces into the Wave 2 voice core in `sharc-org`
(`tools/wave2/w2_oracle.py`: mailbox `0xC0201`, idle pc `0x1254C7`), capture the output buffers
(`0xC0000` / `0xB7000`, 0x100 words, picked by `DM(0xC3A69)`), and show one note: a waveform that
starts at the note on and changes with one swept parameter (for example the amp envelope sustain).
Records the replay script, the capture, and which DSP routines ran (coverage). This is the gate
before any golden plan.

## Answer

**Done: the voice core plays a note from the booted ARM's own writes** (2026-12-04, run). Detail
and recipe: `docs/research/wave2-firmware.md`, section 2.2.3.

- Replay: the 11,538 DSP words (11,512 before the pairing fix of ticket 08; results unchanged) the boot writes to the voice core (port `0x6200401C`, core 1),
  captured with `w2_boot.py --watch 0x62004018` and turned into a `sharc-org` message script by
  `tools/wave2/w2_ports.py`. Alone they leave the voice silent.
- Note on: MIDI `90 3C 64` on UART2 (`tools/wave2/w2_midi.py`, `w2_boot.py --midi`) makes the ARM
  write one key word, `DM(0xC222C)` = `0x0B007000`. Replayed after the boot words, the voice
  writes a falling saw (4 stereo frames per pass, words 80..87 of `0xC0000`) from pass 33, with an
  attack to 0.25 over ~250 passes; the ARM's note-off word (`0x08007000`) silences it in ~20
  passes.
- Swept parameter: the key. Notes 48, 60, 72 (key words written by the ARM) give periods 662.5,
  331.0, 165.9 samples, exactly an octave apart. The absolute pitch is not checked (331 samples
  at 48 kHz is 145 Hz, not C4).
- Not reached: a panel parameter (the amp envelope sustain the question suggested). The CCs sent
  (`B0 4A`, `B0 49`) produced no DSP write; the route by which a parameter edit reaches the DSP in
  this emulation is still open. The velocity bits of the key word, swept by hand, change nothing
  at the default program.
- Coverage: in steady state the voice runs `0x12142D` (x16, calling `0x12474C` twice) and
  `0x124D66` (x16) per pass, note or not; the note adds `0x120300` during the install passes.
