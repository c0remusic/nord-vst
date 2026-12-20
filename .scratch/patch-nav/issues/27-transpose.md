# 27: TRANSPOSE

Status: built (2026-12-16), the full gate pending
Blocked by: none

Found on 2026-12-16 by the audit of the rack's lamps: TRANSP lit its lamp and moved nothing. The user chose
mock-up A, a TRANSPOSE page drawn as MASTER CLOCK's.

**What to build:** TRANSP turns the transposition on and opens the page; its arrows, a drag on the number or
the PROGRAM dial set -6 to +6; EXIT closes the page and leaves it on; pressed again, off (manual p. 40).
`common.transposeEnable` and `common.transposeValue` imported, both saved with the program.

**Read off the firmware** (ARM run, `tools/ndm1_transpose_oracle.py`):

- KB ZONE tests the key played; the layers then get the moved key. nd-matrix-1's `zone-key-ranges.md` says
  the opposite: the sum it found (0xC0107918) is a correction of incoming MIDI, 0 as the instrument ships and
  the opposite of the transposition under "Transpose MIDI at: Out".
- A value changed under a held note changes nothing of it, and the key-up ends the note it started.
- Two keys on one note: the second starts nothing; the first of the two to come up ends the note.
- The arpeggiator walks the moved keys, each as it was at its key-down. PIANO is handed the moved key, so its
  string resonance rings for that one.

- [x] The key-downs and key-ups of the run, and the arpeggiator's keys after each
- [x] SYNTH, OCTAVE, the arpeggiator, KB HOLD, PIANO with STRING RES: 60 at +3 plays as 63, to the sample
- [x] The split on the key played; the page, the dial, the key and its hold; the import; a saved state

Two points of the review, run on the ARM on 2026-12-16 with KB HOLD and RUN (`kKeySteps`), are the
instrument's own and stay: with RUN switched on and off under a held key, a second key TRANSPOSE brings to its
note stays mute, and plays pressed again once both are up; and of two keys on a note KB HOLD holds, the first
to come up counts it as up, so that the next first key-down, or the hold put off, frees it under the other.
The same run showed one that was not: a key KB HOLD holds, pressed again with another down, plays again; it
was mute here.

ASSUMED: a note moved out of 0..127 is not played, and 0 reads "None", as in the System menu. A state from
before version 10 may hold TRANSP on, where nothing read it: it opens off.
