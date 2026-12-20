# 02 Targeted emulation: voice set-up writes from the booted snapshot

Type: task
Status: resolved

## Question

Time-boxed to one session. Starting from the `w2_boot.py --snapshot` memory (end of `main`), call
the Wave 2's program-apply and voice-allocation routines directly, building by hand only the
objects they dereference, and capture the DSP host port writes (the `w2_msgs.py` harness) of one
note on. Done when either a capture exists (routine chain, objects built, the writes: addresses,
module routine pointers, parameter words), or the list of objects that could not be built stands
as the reason it failed. The routines to start from: the module catalog `0xC01344C0`, the voice
note-on `0xC0131CD4`, the synth Glue dispatcher `0xC00B8298`, the message switch `0xC0009FD0`.

## Answer

**No capture: the targeted route failed, and the chain of missing objects is the reason**
(2026-12-02, run). Tool: `tools/wave2/w2_call.py` (calls on the `w2_boot.py --snapshot` memory,
logs the DSP port writes; the port registers read from the snapshot are `0x62004018` and
`0x6200401C`, EMIFA CS2; stops on a jump outside the code areas).

- The voice note-on `0xC0131CD4` and the Glue dispatcher `0xC00B8298` need the synth layer
  objects, which do not exist in the snapshot (`0xC03C3AEC` / `0xC03C3964` all zero).
- Those are built by the synth application constructor `0xC00A7BB4` (it also builds the v7 schema
  and stores the per-layer arp objects). Called on a fresh 0xA4-byte object, it calls through a
  null pointer at `0xC0004D20`: the per-slot object table `[0xC03B9148]` (via `[0xC03B9620 -
  0x4D8]`) is empty.
- `[0xC03B9148]` is filled in the application start of `main` (`0xC0163F84`, inside the branch
  `0xC01620F4..` that runs only when `[0xC043D470 + 0xF]` is non-zero), which also needs the
  system object `[0xC03FF718]`; that object is stored only by the system init state machine
  `0xC014CCF0` (`0xC014EBF8`) after its SPI flash reads complete.

So every route to a voice goes through the system init finishing, i.e. through ticket 03 (SPI
flash answers and the interrupts that complete them). Building the objects by hand would mean
re-creating the application start (`0xC01620F4..0xC0165xxx`) object by object: no shorter than
running it. Nothing was captured; no hand-built object was kept.
