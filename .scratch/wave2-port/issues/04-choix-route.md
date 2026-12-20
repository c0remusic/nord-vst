# 04 Which route gives the oracle its voice writes?

Type: grilling
Status: resolved
Blocked by: 01, 02, 03

## Question

With the results of tickets 01 (a program to load), 02 (targeted emulation) and 03 (full boot):
which route produces the voice set-up and note writes the DSP oracle is fed with, at what cost per
function, and is it exact enough for goldens under the map's fidelity bar? If no route is, the
map's destination is redrawn here (some functions ruled out) rather than approximated.

## Answer

Decided with the user, 2026-12-03.

- **Route: the full boot, and only the full boot.** Only the application start places the module
  routine pointers in the channel records. The message switch alone gives exact parameter writes
  but no module set-up, and choosing modules by hand is a hand-built voice: exploration, never a
  golden. The full boot gets one more time-boxed session (ticket 06): the board serial link
  `0xC004BA60` with a blank CFI NOR flash that answers "QRY", then the null object at
  `0xC000C6E4`. That session ends with non-zero synth tables or a written assessment.
- **Guessed board values are accepted** (EMIFA status bits, the PRU1 byte, the GPIO echo, and
  the ones still to come). They choose the boot path; the voice writes still come from firmware
  code. Conditions: each guess is documented with what it unblocked. A guess that changes the
  detected board model (board id `0x14`, keyboard variant) is flagged and checked against the
  firmware's strings.
- **Fallback if ticket 06 fails: the DSP-side functions wait.** Envelopes, sample filter,
  wavetable / dual oscillator and sample vibrato stay on the map with no route until a new
  source appears. They are not ruled out (that would throw away work the boot may still unlock),
  and the bar is not relaxed (no hand-built voice goldens).
- **The emulated flash starts blank**, just enough to pass the init. Filling it with a sample,
  which the sample filter and sample vibrato need, stays in the fog with the sample-format
  question.
- Cost per function is not known until a note plays (ticket 05). After that it is one sweep of
  the function's messages per golden.
