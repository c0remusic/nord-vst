#pragma once
// The x86 intrinsics the ports are written in (SSE to AVX2 and FMA), on every target the plugin
// builds for. On x86-64 they are the compiler's own. On arm64 (Apple silicon) SIMDe gives the same
// names their x86 meaning, word for word: its NEON forms where one exists, its scalar ones where
// not, and x86's results for the cases ARM answers otherwise (a float out of int range converts to
// 0x80000000, min / max return the second operand on a NaN) as long as no SIMDE_FAST_* is defined.
// sse2neon would not do: it stops at SSE4.2, and the voices are AVX2 (synth/lanes.h).

#if defined(_M_X64) || defined(__x86_64__)
#include <immintrin.h>
#elif defined(__aarch64__)
#define SIMDE_ENABLE_NATIVE_ALIASES
#include <simde/x86/avx2.h>
#include <simde/x86/fma.h>

#include <cstdint>

// SIMDe 0.8.2 aliases the other _MM_FROUND_* names but not this one (synth/lanes.h truncv).
#ifndef _MM_FROUND_NO_EXC
#define _MM_FROUND_NO_EXC SIMDE_MM_FROUND_NO_EXC
#endif

// MXCSR on FPCR. The plugin and the tests use two bits of the x86 control word, FTZ and DAZ, and
// always together (0x8040: juce::ScopedNoDenormals, the tests, the GroupPool workers copying the
// caller's). AArch64 has one bit for both, FPCR.FZ, which JUCE's ScopedNoDenormals sets on arm64:
// either x86 bit set sets it, and the word read back holds both or neither. Rounding is never
// changed here, so it is not mapped.
namespace nordvst::simd_detail {
inline constexpr std::uint64_t kFz = std::uint64_t(1) << 24;   // FPCR.FZ
inline constexpr unsigned kFlush = 0x8040u;                    // MXCSR FTZ | DAZ
inline std::uint64_t fpcr() {
    std::uint64_t r;
    __asm__ volatile("mrs %0, fpcr" : "=r"(r));
    return r;
}
inline void setFpcr(std::uint64_t r) { __asm__ volatile("msr fpcr, %0" : : "r"(r)); }
inline unsigned getcsr() { return (fpcr() & kFz) != 0 ? kFlush : 0u; }
inline void setcsr(unsigned csr) {
    const std::uint64_t r = fpcr();
    setFpcr((csr & kFlush) != 0 ? r | kFz : r & ~kFz);
}
}  // namespace nordvst::simd_detail

#undef _mm_getcsr
#undef _mm_setcsr
#define _mm_getcsr() nordvst::simd_detail::getcsr()
#define _mm_setcsr(csr) nordvst::simd_detail::setcsr(csr)
#else
#error "nord-vst builds for x86-64 and arm64 only"
#endif
