# 30 What the panel's oscillator types play

Type: research
Status: resolved
Blocked by: 29

## Question

Tickets 28 and 29 predict every routine word a panel edit writes, but only the default type's
routine (`0x12142D`, ticket 18) is ported. A bank or wave edit also sends the wave object's
records to the voice core. Replayed into the oracle with those records, what does a panel type's
routine play (bank 0 wave 0, `0x120B1D`, first), and which of its words come from the ARM?
That is the first step toward the map's wavetable / dual oscillator functions.

## Answer

Detail: `docs/research/wave2-firmware.md` 2.2.27 (2026-12-09, run + listing).

- A wave edit (bank 0, wave 0; panel carrier as ticket 28) makes the ARM send 136 core-1 words.
  Against the boot's last values only five change: the routine word `DM(0xC1B0A)` =
  `0x85120B1D`, and `DM(0xC20AA..0xC20AB)` and `DM(0xC20BA..0xC20BB)` set to 1 (the key-on
  start-level flags of ticket 14, which no CC reaches; a panel edit does).
- Replayed into the oracle (boot words, the edit's words before pass 0, key on at 2500), the
  voice plays another waveform than the default. The routine word alone plays a third one, so
  the flags matter and a golden needs the whole edit.
- `0x120B1D..0x120BF7` has the layout of the default routine (ticket 18): increments from the
  pitch word and the ratios, four phases per lane, two oscillators, the same gain and mix words.
  Only its core differs: `0x12495B` instead of the saw `0x12474C`. That core is a polynomial of
  the folded phase: `|FLOAT(p) * 2^-30|` plus an offset, then Horner steps on its square, with
  coefficients read from `DM(I0 + 4 .. 18)`. It has no correction at the wrap.
- The next entry, `0x120BF8`, is another type: a polynomial in the increment, no core call seen
  in the first 40 instructions.

Not done: the port (golden capture at `0x120BF7`, the core's coefficients, which flag does
what). Bank 1 (`0x123B22`), banks 3 / 4 (`0x1243A9`) and bank 0 wave 5 (`0x1216B0`) are not read.
