# 80 The dual oscillator in the oracle

Type: research
Status: resolved (2026-12-13, research; wave2-firmware.md 2.2.77)
Blocked by: none

The oracle itself exists: `tools/wave2/w2_oracle.py` boots the voice core in nd-matrix-1's
`sharc-org`, and the ARM's words replayed as message lines play a note (tickets 03 to 05, 74).
What inventory 24's step 3 still lacks is per function: an input the oracle does not yet model,
or a word nobody has read. This is one of the five tickets cut from that step on the user's
choice "Oracle SHARC Wave 2" (2026-12-12): 78 stream door, 79 key word, 80 dual oscillator,
81 wavetable, 82 sample vibrato.

## Question

`OscDualMode` (`0xAD`) is posted as messages 6, 7 and `0x25` in banks 3 and 4 (wave2-firmware.md
2.2.25, `w2_routine.py --panel` case `dual`). Which voice-core words do they set, which routine
reads them, and what does the dual mode do to a voice's output? The oracle already plays the
oscillator banks; this is a sweep plan and a first golden.

## Done when

- The words of messages 6, 7, `0x25` per dual mode value, from the ARM (run).
- The routine that reads them (listing + trace), and oracle output for each dual mode on one
  wave, kept as a golden candidate.
- A port ticket, or the reason none is possible yet.

## Answer

- [x] **Words (run).** Messages 6 and 7 carry the mode (CC 39, 0..3) in banks 0..2 only; banks
  3 and 4 post 0 and `0x40000` whatever the mode, and a dual edit there changes no word. Message
  `0x25` is the filter's, not the dual mode's. In banks 0..2 the edit writes each channel's
  record: ratios of oscillators 1 and 2 (mode 1 +-2 cents, mode 2 +-4 and +-1.33, mode 3 +-6 and
  +-2), mix (cos / sin of pi / 8 across the lanes) and output gain (0.25, or sqrt 2 / 8 with four
  copies). Mode 0 is the boot's record.
- [x] **Routine and golden (run).** No new routine: the ported channel routines read these
  record words. `w2_osc` holds five dual cases on the saw, 1254 of 1254; the boot's record in
  their place fails two of them (spoil).
- [x] **Port.** The DSP side is ported already. What is left is the ARM's mode-to-record table;
  it has no consumer until a Wave 2 oscillator plays in the plugin's voice, so no port ticket is
  cut now.
