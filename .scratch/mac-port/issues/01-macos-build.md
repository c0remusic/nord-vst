# 01 — Build the plugin on macOS (arm64 and x86_64), AU for Logic

Status: ready-for-human
Asked: 2026-12-20, during the v1 freeze. Stays on its branch (`claude/mac-port-3d6983`) until the
user says otherwise.

## What was done on Windows (no Mac available)

- **SIMD.** The ports use far more than SSE: ~90 `_mm_*` uses but ~700 AVX2 / FMA uses
  (`_mm256_*`, gathers, `blendv`, `fmadd`) in 14 headers. sse2neon stops at SSE4.2, so it cannot
  carry the voices. Route taken: **SIMDe** (simd-everywhere, MIT, header-only) with
  `SIMDE_ENABLE_NATIVE_ALIASES`, behind one header, `source/simd.h`:
  x86-64 includes `<immintrin.h>` as before; arm64 includes SIMDe under the same names; anything
  else is an `#error`. Every `#include <immintrin.h>` / `<emmintrin.h>` / `<xmmintrin.h>` /
  `<pmmintrin.h>` in `source/` and `tests/` now reads `#include "simd.h"`: on Windows the same
  code compiles (immintrin is a superset of the others). The intrinsic code itself is unchanged.
  A hand-written portable lane type was rejected: rewriting ~4900 lines of bit-exact SIMD is the
  largest and riskiest route.
- **Denormals.** The plugin runs FTZ|DAZ (`juce::ScopedNoDenormals`), the tests set `0x8040`,
  and `GroupPool` copies the caller's MXCSR to its workers. SIMDe emulates MXCSR's rounding but,
  as far as known, not its flush bits, so `simd.h` maps `_mm_getcsr` / `_mm_setcsr`
  to FPCR.FZ (bit 24, the bit JUCE sets on arm64). `golden::flushDenormals` lost its x86-only
  guard so it flushes on arm64 too; `fx_reverb_lanes_test` sets `0x8040` the same way instead of
  the two `_MM_SET_*_MODE` macros (same MXCSR word on Windows).
- **Float semantics.** `CMakeLists.txt`: Apple clang gets `-ffp-contract=off` (its default is
  `on`, which would fuse `twoSum` / `round32` in `sharc40.h`); the x86_64 slice gets
  `-Xarch_x86_64 -mavx2 -mfma` so a universal build does not pass AVX flags to arm64. clang-cl
  gets `/clang:-ffp-contract=off` (it reads `/fp:precise` as contraction on). No fast-math anywhere
  (JUCE's recommended flags add only `-O3`). x87 plays no part: x86-64 and arm64 evaluate float
  and double in their own width (`FLT_EVAL_METHOD` 0).
- **Deployment target** 11.0 (first Apple-silicon macOS; libc++ `atomic::wait` needs it).
- **SIMDe** is fetched by FetchContent on Apple only, pinned to `v0.8.2`; Windows downloads nothing new.
- **AU** added to `FORMATS` on Apple.
- **Paths.** Settings: `userApplicationDataDirectory` is `~/Library` on a Mac, so the file moves
  to `~/Library/Application Support/Nord VST/settings.xml` (`#if JUCE_MAC`). Documents:
  `userDocumentsDirectory` already gives `~/Documents/Nord VST`. Content: found by walking up from
  the binary, else `NORDVST_CONTENT_DIR` (the build tree) — works if the repo is on that Mac.
  `toWideCharPointer()` into `std::filesystem::path`: left as is; libc++ converts a `wchar_t`
  (UTF-32) path to UTF-8. Program names: `programName_` checks already treat `/abs` as a root.
- **Other Windows-only code.** `__declspec(noinline)` in `synth/sub_osc.h` now has a clang
  spelling. `tests/patch_scan_test.cpp`'s `_wfsopen(..., _SH_DENYRW)` block is `#ifdef _WIN32`
  (POSIX has no share-deny lock): those three checks do not run on a Mac.
  Already guarded and fine: `SetThreadPriority` in `npno/stream.hpp`, `synth/group_pool.h`,
  `tests/bench.h`, `tests/npno_stream_test.cpp` (no priority boost on a Mac).

## SIMDe read and run on Windows (2026-12-20, with the user's yes)

SIMDe v0.8.2 cloned outside the repo (65 MB with its tests; 9.2 MB of headers) and read:

- No top-level CMakeLists: FetchContent only populates the folder.
- Off x86, `simde_mm_setcsr` sets the rounding mode alone and `_MM_SET_FLUSH_ZERO_MODE` does
  nothing, so `simd.h`'s FPCR.FZ mapping is needed. Its `_mm_getcsr` / `_mm_setcsr` aliases are
  macros, which `simd.h`'s `#undef` replaces.
- **It aliases every `_MM_FROUND_*` name but `_MM_FROUND_NO_EXC`**: `synth/lanes.h` (`truncv`)
  would not have compiled on arm64. `simd.h` now defines it.

Then every test built under MSVC with SIMDe forced (`SIMDE_NO_NATIVE`, through a temporary branch of
`simd.h` not committed): **73 of 73 pass**, the goldens word for word (the five that read `content/`
run against the main checkout's copy). That covers SIMDe's portable forms, under MXCSR FTZ|DAZ as on
x86; not its NEON forms. The check was seen failing: `_mm256_cvtpd_epi32` swapped for the
truncating conversion fails `synth_drive` (2 checks). Unfusing `_mm_fmsub_sd` / `_mm256_fmadd_pd`
did not: `round32` reads the exact product's error only on a tie, which no test reaches.
Build-only artefacts of forcing SIMDe on MSVC (not on a Mac): MSVC's own `__m128` types and
`_MM_*` constants already declared, and `windows.h`'s `near` / `far` / `small` macros.

## Not checked (no Mac, no clang on this machine)

- Any macOS build, either slice. No clang or clang-cl is installed here, so not even a clang
  compile of the Windows tree was run: clang-only errors (two-phase lookup, missing includes MSVC
  tolerates) may remain.
- SIMDe's NEON forms (only its portable ones were run, below).
- `-Xarch_x86_64` without an explicit `-arch` (single-arch Intel build).
- AU validation (`auval -v aumu Nvs1 Nrdv`), multi-out buses in Logic, signing, notarisation.
- Any run on ARM, so bit-exactness on arm64 is unproven. Known risks:
  - **libm.** ~40 `std::exp2` / `pow` / `exp` / `sin` / `tanh` / ... calls in 14 DSP headers.
    Apple's libm and MSVC's CRT may differ by an ulp; a golden built on one may miss on the other.
  - **Flush timing.** x86 FTZ detects tininess after rounding, ARM FZ before: a result that rounds
    up to FLT_MIN may flush on one and not the other.
  - **NaN choice** when both operands are NaN differs; goldens are not expected to hold NaN.

## For a session on a real Mac

1. `cmake -S . -B build-tests -G Xcode -DNORDVST_BUILD_PLUGIN=OFF -DCMAKE_OSX_ARCHITECTURES=arm64`,
   build Release, `ctest -C Release --output-on-failure`. Every golden must hold to the word.
   A miss: first suspect libm (above), then SIMDe's NEON form of the intrinsic involved.
2. Same with `-DCMAKE_OSX_ARCHITECTURES=x86_64` (native intrinsics, under Rosetta on Apple silicon:
   macOS 15+ Rosetta runs AVX2).
3. The plugin: `-DCMAKE_OSX_ARCHITECTURES="arm64;x86_64"`, then `auval`, then Logic.
4. (Done on Windows: SIMDe's portable forms hold the goldens, above.)
5. Thread priority on a Mac (pthread QoS or audio workgroups) for `GroupPool` and the piano
   streamer: not ported; measure first.
6. Speed: SIMDe runs each 256-bit op as two NEON ones, plus x86 fix-ups (conversions, min / max
   NaNs) since no `SIMDE_FAST_*` is set. Measure processBlock on the Mac before trusting headroom.
   Compile time: `simde/x86/avx2.h` is large and ~15 DSP headers include `simd.h`; a precompiled
   header for the arm64 slice if it hurts.
7. FetchContent by tag (SIMDe, like JUCE) may hit the network on reconfigure; pin a commit hash or
   set `FETCHCONTENT_UPDATES_DISCONNECTED` if it gets in the way.
