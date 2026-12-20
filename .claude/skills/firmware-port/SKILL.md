---
name: firmware-port
description: The recipe for porting a Nord Stage 4 firmware routine or table into C++ here. Use when porting, extending or correcting any effect, piano, sample or synth behaviour from the firmware or nd-matrix-1.
user-invocable: false
---

# Firmware port

Every sound behaviour here is a firmware routine passed into C++, in the order
of its operations, held to vectors from the firmware itself (CLAUDE.md,
Portée). A DSP that ports no routine needs the user's explicit agreement.

## Steps

1. **Find the routine.** Start in nd-matrix-1 (`C:\tools\src\nd-matrix-1-fx`,
   read-only): its `docs/research/` notes, its engine, its ARM and SHARC
   harnesses. Note each address and file offset you rely on. Run its Python
   with `PYTHONDONTWRITEBYTECODE=1` and `-I -B`.
2. **Get vectors from the firmware, not from the port.** Dump stage outputs or
   oracle cases with a `tools/ndm1_*_dump.rs` or `tools/ndm1_*_oracle.py`
   beside the existing ones; import them with a `tools/*_import.py` into a
   test `.inc`. Sweep several sounds or settings, never one.
3. **Port in operation order**, in the module that owns the behaviour. The
   header comment carries provenance (addresses, offsets, nd-matrix-1
   documents, capture date) and tags each claim VERIFIED, EMPIRICAL or
   ASSUMED. Small transcribed tables are committed; firmware images and
   decoded content never are.
4. **Test.** Bit-exact where the firmware is, with the measured count
   reported. Include known-bad inputs the test must reject: the plausible
   wrong reading (wrong offset, wrong table, rule without its exception).
   Observe the test red on one of them before trusting its green.
5. **Record what stays open** in `docs/references.md`: every ASSUMED, every
   unported case, every exception kept by hand.
6. **Wire it** to the panel parameter and the Stage import when the behaviour
   has one, with a test on the import field's bit.
7. **Land.** `/code-review`, `/simplify`, the `port-auditor` agent, commit,
   then the `gate` skill. Master moves only on green.
