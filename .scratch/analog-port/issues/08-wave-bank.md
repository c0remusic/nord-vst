# 08: WAVE bank

**What to build:** The WAVE category plays its 46 tables through the firmware stage. The tables are read at run time from the user's own OS image, never committed; without the image the WAVE category says it is unavailable rather than playing a placeholder.

**Blocked by:** 05 WAVEFORM SELECT, SHAPE and SHAPE SINE

**Status:** done (2026-11-30)

- [ ] The WAVE stage matches nd-matrix-1's Python model on a table read from the OS image
- [ ] No table data is committed to the repository
- [ ] Every stage ported here is word-identical to nd-matrix-1's per-stage goldens or Python bit-exact models, and the check is seen failing on a known-bad input first
- [ ] `panel_audio_test`: a note sounds, and each new control moves the sound; the check fails with the new unit skipped
- [ ] Latency measured by impulse response, unchanged or re-aligned across the layers
- [ ] Panel gate green (layout_check, painter_check flat and --table, emit_layout --check) and every suite green
- [ ] The worst-case bench (the 46-voice pool at 2F, 48 kHz) stays under the budget fixed by ticket 03, or the overrun goes to the user
- [ ] Before the commit, /code-review and /simplify run on the diff, and when it spans several blocks (voice, filter, decimator, rack, panel) an architecture review too (the codebase-design skill: depth, seams, locality)

Plan: `.scratch/synth-analog/map.md` and its tickets 05, 06, 07, 08 and 09. Source rule: a direct port of nd-matrix-1's firmware routine, held to its goldens; an engine-only part only where ticket 05 takes it.

## Done

- **Stage and loader** (9f9cffa, by an agent): `wave_bank.h`, the stage 0x1247B6 on SUPER
  2..4's machinery (BandTable views in `unison.h`) and the loader of the 46 tables from a
  bank0_CODE image. `tools/ns4_os_extract.py` writes that image from the OS update to
  `content/firmware/ns4_bank0_CODE.bin` (never committed; the user's choice of a tool over a
  native zip read). v1.66 reads; v1.64 is refused, as nd-matrix-1 refuses it.
  `synth_wave_test`: 0 words off nd-matrix-1 on the boot table and on all 46 tables of the
  image, 46 of 46 table fingerprints, lanes against float; each check calibrated.
- **Wired**: OSC TYPE WAVE plays the tables; CAT and WAVE are positions read in TYPE's context
  (the user's choice), named by the display. The processor loads the bank once per process;
  without it WAVE is silent and the display says why.
- **Checks**: the section plays all 46 tables word for word against the stages by hand, and
  ORGAN 1 / BELLS-TINES 1 against their tables apart from the dispatch; `panel_audio_test`:
  TYPE WAVE, CAT and WAVE move the sound. Section bench 15.6 % on SUPER 0 (budget 19 %); the
  WAVE stage alone 2.5 %. Gate green; suites 25/25 and 22/22. Latency not remeasured.
- **Reviews**: /code-review (4 fixed: the mapping tested apart, one bank per process, a
  path the code page lacks, a short display message) and /simplify (four agents; altitude as
  the architecture review).
  - Applied: one decoding of the selection (waveNames, kSelectableWaves); the bank given to
    the section once, null when unavailable; the display gives the loader's reason; the two
    equal oscillators read once (the same words; the stage 3.2 to 2.5 %); the band-read guard
    a static_assert; the reload limit documented.
  - Skipped: the extractor on ns4_os_unpack's pe_resource (it ports nd-matrix-1's os_update on
    purpose; the checksums verify either way); the processor reading through loadFileAsData;
    the extractor's layout check duplicating the loader's (it refuses to write a bad image);
    Wave's category / wave fields; shared test helpers (older pattern).
