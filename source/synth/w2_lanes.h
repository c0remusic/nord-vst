#pragma once
// The Wave 2 oscillator's arithmetic (w2_osc.h; the control block's too, w2_control.h) on four samples at once: a routine's inner loops run
// k = 0..3 on the four phases of a pass, each k the same steps, so a register holds a pass of one
// oscillator lane. Each lane's words are the scalar form's (ctest w2_osc_lanes): a double holds the
// processor's 40-bit register, rounded after every operation (adr_lanes_detail::round32).

#include "synth/adr_lanes.h"

#include "simd.h"

#include <bit>
#include <cstdint>

namespace nordvst::synth::w2::lanes {

using adr_lanes_detail::round32;
using adr_lanes_detail::roundKept;

inline __m256d set1(double x) { return _mm256_set1_pd(x); }
inline __m256d word(std::uint32_t w) { return set1(double(std::bit_cast<float>(w))); }   // a float32 constant
inline __m256d mul(__m256d a, __m256d b) { return round32(_mm256_mul_pd(a, b)); }
inline __m256d add(__m256d a, __m256d b) { return round32(_mm256_add_pd(a, b)); }
inline __m256d sub(__m256d a, __m256d b) { return round32(_mm256_sub_pd(a, b)); }
inline __m256d mul(__m256d a, double b) { return mul(a, set1(b)); }
inline __m256d add(__m256d a, double b) { return add(a, set1(b)); }
inline __m256d abs(__m256d x) { return _mm256_andnot_pd(set1(-0.0), x); }
inline __m256d copysign(__m256d x, __m256d s) { return _mm256_or_pd(abs(x), _mm256_and_pd(set1(-0.0), s)); }
// std::min and std::clamp, which return their first argument on a NaN.
inline __m256d min(__m256d a, __m256d b) { return _mm256_min_pd(b, a); }
inline __m256d clamp(__m256d x, double low, double high) { return _mm256_min_pd(set1(high), _mm256_max_pd(set1(low), x)); }

// FLOAT R BY -31.
inline __m256d toFloat31(__m128i w) { return _mm256_mul_pd(_mm256_cvtepi32_pd(w), set1(0x1p-31)); }

// FIX F BY n, `scale` = 2^n: round to nearest even, all ones out of range (and on a NaN).
inline __m128i fix(__m256d x, double scale) {
    const __m256d y = _mm256_mul_pd(x, set1(scale));
    // the ties at the ends round to even: -2^31 - 0.5 to -2^31, in range, 2^31 - 0.5 to 2^31, out
    const __m256d out = _mm256_or_pd(_mm256_cmp_pd(y, set1(-2147483648.5), _CMP_NGE_UQ),
                                     _mm256_cmp_pd(y, set1(2147483647.5), _CMP_NLT_UQ));
    // each lane's 64-bit mask to 32 bits
    const __m128 ones = _mm_shuffle_ps(_mm_castpd_ps(_mm256_castpd256_pd128(out)), _mm_castpd_ps(_mm256_extractf128_pd(out, 1)),
                                       _MM_SHUFFLE(2, 0, 2, 0));
    return _mm_or_si128(_mm256_cvtpd_epi32(y), _mm_castps_si128(ones));
}
inline __m128i fix31(__m256d x) { return fix(x, 0x1p31); }
// FIX F BY 30 of a value within +-1.
inline __m128i fix30(__m256d x) { return _mm256_cvtpd_epi32(_mm256_mul_pd(x, set1(0x1p30))); }

// The low word of FIX F BY 30 of any value.
inline __m128i lowFix30(__m256d x) {
    constexpr int nearest = _MM_FROUND_TO_NEAREST_INT | _MM_FROUND_NO_EXC;
    const __m256d v = _mm256_round_pd(_mm256_mul_pd(x, set1(0x1p30)), nearest);
    const __m256d turns = _mm256_round_pd(_mm256_mul_pd(v, set1(0x1p-32)), nearest);
    return _mm256_cvtpd_epi32(_mm256_sub_pd(v, _mm256_mul_pd(turns, set1(0x1p32))));   // exact
}

// The high word of p * m, unsigned (UUF).
inline __m128i highWord(__m128i p, std::uint32_t m) {
    const __m256i r = _mm256_mul_epu32(_mm256_cvtepu32_epi64(p), _mm256_set1_epi64x(std::int64_t(m)));
    return _mm256_castsi256_si128(_mm256_permutevar8x32_epi32(r, _mm256_setr_epi32(1, 3, 5, 7, 1, 3, 5, 7)));
}
inline __m128i plus(__m128i p, std::uint32_t w) { return _mm_add_epi32(p, _mm_set1_epi32(int(w))); }

// A store reloaded, x a register's word (round32's: 0, a NaN, or 2^-126 and up): truncated to a
// float's significand, a zero's sign kept, a NaN the processor's all-ones word.
inline __m256d stored(__m256d x) {
    const __m256d t = _mm256_and_pd(x, _mm256_castsi256_pd(_mm256_set1_epi64x(~((1LL << adr_detail::kDropToFloat) - 1))));
    return _mm256_or_pd(t, _mm256_cmp_pd(x, x, _CMP_UNORD_Q));
}
inline void store(float* out, __m256d x) { _mm_storeu_ps(out, _mm256_cvtpd_ps(stored(x))); }

// The four phases of a pass: p + inc .. p + 4 inc.
inline __m128i phases(std::uint32_t p, std::uint32_t inc) {
    return _mm_add_epi32(_mm_set1_epi32(int(p)), _mm_mullo_epi32(_mm_set1_epi32(int(inc)), _mm_setr_epi32(1, 2, 3, 4)));
}

// 0x12495B: x = |q / 2^30| - 1, the polynomial. x is exact, 0 or 2^-30 to 1 in magnitude, so no step
// comes near 2^-126.
inline __m256d sineCore(__m128i q) {
    const __m256d x = _mm256_add_pd(abs(_mm256_mul_pd(_mm256_cvtepi32_pd(q), set1(0x1p-30))), set1(-1.0));   // DM(0xC2268)
    const __m256d x2 = roundKept(_mm256_mul_pd(x, x));
    const auto step = [&](__m256d t, std::uint32_t c) {
        return roundKept(_mm256_add_pd(roundKept(_mm256_mul_pd(t, x2)), word(c)));
    };
    __m256d t = step(word(0xBB8DEBE6u), 0x3DA2ACAAu);   // DM(0xC2276), DM(0xC2274)
    t = step(t, 0xBF25591Eu);                           // DM(0xC2272)
    t = step(t, 0x3FC90FACu);                           // DM(0xC2270)
    return roundKept(_mm256_mul_pd(t, x));
}

// The saw of the phases, -1 .. 1: p xor 2^31.
inline __m256d saw(__m128i p) { return toFloat31(plus(p, 0x80000000u)); }
// 1 - min(1, |x|): 1 at x = 0, 0 from one step away.
inline __m256d fromWrap(__m256d x) { return sub(set1(1.0), min(set1(1.0), abs(x))); }
// That on the phases' distance to the wrap in steps, `half` = 0.5 / inc.
inline __m256d nearWrap(__m128i p, double half) { return fromWrap(mul(toFloat31(p), half)); }

// sign(s) e^2, the rounding of a corner.
inline __m256d corner(__m256d e, __m256d s) { return copysign(mul(e, e), s); }

// 0x12474C's saw: u - sign(u) (1 - x)^2.
inline __m256d smoothSaw(__m128i p, double half) {
    const __m256d u = saw(p), e = nearWrap(p, half);
    return sub(u, corner(e, u));
}
// 0x12176B's and 0x121884's: sign(u) (1 - x)^2 - u. Its CLIP keeps a NaN.
inline __m256d risingSaw(__m128i p, double half) {
    const __m256d u = saw(p), e = sub(set1(1.0), min(abs(mul(toFloat31(p), half)), set1(1.0)));
    return sub(corner(e, u), u);
}
// 0x124901: u^2 - c (1 - x)^3.
inline __m256d parabola(__m128i p, double half, double c) {
    const __m256d u = saw(p), a = nearWrap(p, half);
    return sub(mul(u, u), mul(mul(mul(a, a), a), c));
}
// 0x122515's, 0x123277's, 0x123535's, 0x1238A2's and 0x1219B4's soft pulse:
// sign(d) (1 - (1 - min(1, |d k|))^2), d = |FLOAT q| - a.
inline __m256d softPulse(__m128i q, double a, double k) {
    const __m256d d = add(abs(toFloat31(q)), -a), e = fromWrap(mul(d, k)), sign = copysign(set1(1.0), d);
    return sub(sign, corner(e, sign));
}

}  // namespace nordvst::synth::w2::lanes
