# 15 Port the envelope amounts (CC 62, CC 45)

Type: task
Status: resolved
Blocked by: 14

## Question

Ticket 14 found CC 62 (`DM(0xC1CF9)`, with the invert of CC 57) and CC 45 (`DM(0xC1CF8)`) and
read them as envelope amounts without running them against the voice core. What do they do to
the second and third envelopes' output, and can it be ported word for word?

## Answer

**Ported, word for word** (2026-12-04, run). Detail: `docs/research/wave2-firmware.md` 2.2.11.

- CC 62 is the second envelope's amount, CC 45 the third's. Each envelope's output
  (`DM(0xC17A2)`, `DM(0xC17B2)`) is `gain * level register + offset`; gain is the smoothed amount
  clipped to +-1, offset `gain * depth` by the gain's sign (second envelope 0 / -1, fixed; third
  `DM(0xC1B1E)` / `DM(0xC1B20)`, written by CC 44 and CC 46).
- The second envelope's amount is gated to 0 until the pass after its first key on. Zeros keep
  their sign through the stage, and a -0 gain takes the positive depth: the inverted cases store
  -0 before the key on.
- The ARM's CC tables are embedded as read (CC 45's float bits follow no formula).
- `w2_env.py` records the output and adds 12 cases to `env-2.json`, 15 to `env-3.json`; the
  earlier cases recaptured identical. `w2::EnvAmount` in `source/synth/w2_env.h`; ctest `w2_env`
  173 of 173, with four spoils and a gate negative control seen failing.

Not read: what the two outputs modulate, the full CC maps of the third envelope's depths (CC 44,
CC 46), the amount modulation and scale words (`DM(0xC2A2C)`, `DM(0xC2A2E)`, 0 and 1 in every
capture), and the third envelope's passes 0..1.
