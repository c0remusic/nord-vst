#pragma once
// The x86 intrinsics on every target. On x86 they are the compiler's own (AVX2 + FMA, see
// CMakeLists.txt); on arm64 (Apple Silicon) SIMDe translates them to NEON, its portable paths
// built without contraction (-ffp-contract=off) so each operation rounds as the x86 one does.
//
// Three places where SIMDe's translation is not the x86 instruction, and the goldens would see it:
//  - _mm_fmsub_sd / _mm256_fmadd_pd fall back to a multiply then an add (two roundings) when the
//    target has no x86 FMA. sharc40.h's twoProduct needs the fused form: redefined below on the
//    arm64 fused multiply-add, one rounding, as vfmadd / vfmsub.
//  - _mm_getcsr / _mm_setcsr only carry the rounding mode. The DSP runs with FTZ / DAZ (0x8040) and
//    group_pool.h hands the caller's mode to its workers: redefined below on FPCR, whose FZ bit
//    flushes inputs and results alike — FTZ and DAZ together, the only way they are ever set here.
//  - _MM_SET_DENORMALS_ZERO_MODE has no SIMDe alias: on FPCR.FZ as well.

// A function kept a call, so that its caller's register path inlines around it.
#if defined(_MSC_VER)
#define NORDVST_NOINLINE __declspec(noinline)
#else
#define NORDVST_NOINLINE __attribute__((noinline))
#endif

#if defined(__x86_64__) || defined(_M_X64) || defined(__i386__) || defined(_M_IX86)

#include <immintrin.h>

#elif defined(__aarch64__) || defined(_M_ARM64)

#define SIMDE_ENABLE_NATIVE_ALIASES
#include <simde/x86/avx2.h>
#include <simde/x86/fma.h>

#include <arm_neon.h>
#include <cstdint>

namespace nordvst::simd {

inline std::uint64_t readFpcr() {
    std::uint64_t v;
    __asm__ __volatile__("mrs %0, fpcr" : "=r"(v));
    return v;
}
inline void writeFpcr(std::uint64_t v) { __asm__ __volatile__("msr fpcr, %0" : : "r"(v)); }

inline constexpr std::uint64_t kFz = 1ull << 24;
inline constexpr unsigned kFtzDaz = 0x8040u;   // MXCSR FTZ (bit 15) | DAZ (bit 6)

// MXCSR rounding (bits 13-14: nearest, down, up, zero) <-> FPCR RMode (bits 22-23: nearest, up,
// down, zero).
inline unsigned getcsr() {
    const std::uint64_t f = readFpcr();
    static constexpr unsigned kRc[4] = {0u << 13, 2u << 13, 1u << 13, 3u << 13};
    return 0x1F80u | kRc[(f >> 22) & 3u] | ((f & kFz) != 0 ? kFtzDaz : 0u);
}
inline void setcsr(unsigned csr) {
    static constexpr std::uint64_t kRMode[4] = {0, 2, 1, 3};
    std::uint64_t f = readFpcr() & ~(kFz | (3ull << 22));
    f |= kRMode[(csr >> 13) & 3u] << 22;
    if ((csr & kFtzDaz) != 0) f |= kFz;
    writeFpcr(f);
}

inline simde__m128d fmsub_sd(simde__m128d a, simde__m128d b, simde__m128d c) {
    alignas(16) double x[2], y[2], z[2];
    simde_mm_store_pd(x, a);
    simde_mm_store_pd(y, b);
    simde_mm_store_pd(z, c);
    x[0] = __builtin_fma(x[0], y[0], -z[0]);
    return simde_mm_load_pd(x);
}
inline simde__m256d fmadd_pd(simde__m256d a, simde__m256d b, simde__m256d c) {
    alignas(32) double x[4], y[4], z[4];
    simde_mm256_store_pd(x, a);
    simde_mm256_store_pd(y, b);
    simde_mm256_store_pd(z, c);
    for (int i = 0; i < 4; ++i) x[i] = __builtin_fma(x[i], y[i], z[i]);
    return simde_mm256_load_pd(x);
}

// x86's float -> int32 conversions: a value whose rounding is outside int32, and NaN, convert to
// the "integer indefinite" word 0x80000000 (drive.h's FIX relies on it past the bottom). SIMDe
// converts with a C cast there, undefined, and arm64 code gives a saturated or wrapped word.
inline simde__m256i cvtps_epi32(simde__m256 a, bool truncate) {
    alignas(32) float x[8];
    alignas(32) std::int32_t r[8];
    simde_mm256_store_ps(x, a);
    for (int h = 0; h < 2; ++h) {
        const float32x4_t v = vld1q_f32(x + 4 * h);
        const float32x4_t t = truncate ? vrndq_f32(v) : vrndiq_f32(v);   // toward zero, or the FPCR's mode
        const uint32x4_t in = vandq_u32(vcgeq_f32(t, vdupq_n_f32(-0x1p31f)), vcltq_f32(t, vdupq_n_f32(0x1p31f)));
        vst1q_s32(r + 4 * h, vbslq_s32(in, vcvtq_s32_f32(t), vdupq_n_s32(INT32_MIN)));
    }
    return simde_mm256_load_si256(reinterpret_cast<const simde__m256i*>(r));
}
inline simde__m128i cvtpd_epi32(simde__m256d a) {
    alignas(32) double x[4];
    alignas(16) std::int32_t r[4];
    simde_mm256_store_pd(x, a);
    for (int h = 0; h < 2; ++h) {
        const float64x2_t t = vrndiq_f64(vld1q_f64(x + 2 * h));
        const uint64x2_t in = vandq_u64(vcgeq_f64(t, vdupq_n_f64(-0x1p31)), vcltq_f64(t, vdupq_n_f64(0x1p31)));
        const int64x2_t w = vbslq_s64(in, vcvtq_s64_f64(t), vdupq_n_s64(INT32_MIN));
        vst1_s32(r + 2 * h, vmovn_s64(w));
    }
    return simde_mm_load_si128(reinterpret_cast<const simde__m128i*>(r));
}

}  // namespace nordvst::simd

#undef _mm256_cvtps_epi32
#undef _mm256_cvttps_epi32
#undef _mm256_cvtpd_epi32
#define _mm256_cvtps_epi32(a) ::nordvst::simd::cvtps_epi32(a, false)
#define _mm256_cvttps_epi32(a) ::nordvst::simd::cvtps_epi32(a, true)
#define _mm256_cvtpd_epi32(a) ::nordvst::simd::cvtpd_epi32(a)

#undef _mm_getcsr
#undef _mm_setcsr
#define _mm_getcsr() ::nordvst::simd::getcsr()
#define _mm_setcsr(a) ::nordvst::simd::setcsr(a)

#undef _MM_SET_FLUSH_ZERO_MODE
#undef _MM_SET_DENORMALS_ZERO_MODE
#undef _MM_FLUSH_ZERO_ON
#undef _MM_DENORMALS_ZERO_ON
#define _MM_FLUSH_ZERO_ON 0x8000u
#define _MM_DENORMALS_ZERO_ON 0x0040u
// FPCR has one bit for both: either one switched on sets it.
#define _MM_SET_FLUSH_ZERO_MODE(mode) ::nordvst::simd::setcsr(::nordvst::simd::getcsr() | ((mode) ? ::nordvst::simd::kFtzDaz : 0u))
#define _MM_SET_DENORMALS_ZERO_MODE(mode) ::nordvst::simd::setcsr(::nordvst::simd::getcsr() | ((mode) ? ::nordvst::simd::kFtzDaz : 0u))

#ifndef _MM_FROUND_NO_EXC
#define _MM_FROUND_NO_EXC SIMDE_MM_FROUND_NO_EXC
#endif
#ifndef _MM_FROUND_TO_ZERO
#define _MM_FROUND_TO_ZERO SIMDE_MM_FROUND_TO_ZERO
#endif

#undef _mm_fmsub_sd
#undef _mm256_fmadd_pd
#define _mm_fmsub_sd(a, b, c) ::nordvst::simd::fmsub_sd(a, b, c)
#define _mm256_fmadd_pd(a, b, c) ::nordvst::simd::fmadd_pd(a, b, c)

#else
#error "nord-vst: x86-64 (AVX2 + FMA) or arm64 only"
#endif
