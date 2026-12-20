#pragma once
// The synth core's 40-bit float arithmetic, on doubles that hold its values exactly (a 32-bit
// significand): each operation rounds its exact result to 32 bits, to nearest even, the
// denormals flushed. adr.h's round32 rounds a double already rounded; an LFO product (24 x 32
// bits) does not fit a double, so here the operation's exact result (twoSum, twoProduct) is
// rounded once. A store keeps the register's top 32 bits: its float word, truncated.
//
// The scalar forms are the LFO's (lfo.h, ticket 13); the four-lane forms (ticket 20, the DRIVE
// block on every voice) give each lane the scalar's words.

#include "synth/adr.h"
#include "synth/adr_lanes.h"

#include <immintrin.h>

#include <bit>
#include <cmath>
#include <cstdint>

// The four-lane forms are chains of short steps the DRIVE block runs on every voice: inlined always.
#if defined(_MSC_VER)
#define NORDVST_FORCEINLINE __forceinline
#else
#define NORDVST_FORCEINLINE inline __attribute__((always_inline))
#endif

namespace nordvst::synth::sharc40 {

// hi + lo (|lo| at most half an ulp of hi, as twoSum / twoProduct leave it) to 32 bits. Adding
// c = 1.5 x 2^(e + 21), e hi's binary exponent, rounds hi to the 32-bit grid of its binade,
// 2^(e - 31), to nearest even (the sum stays in c's binade, whose ulp that is); a tie, hi exactly
// half way, goes the way lo leans. (Ticket 20 replaced the frexp / ldexp form of ticket 13 by this
// one, the same words: synth_lfo_test holds them; the four-lane form below is the same steps.)
inline double round32(double hi, double lo) {
    const std::uint64_t expo = std::bit_cast<std::uint64_t>(hi) & 0x7FF0000000000000ull;
    const double c = std::bit_cast<double>((expo + (21ull << 52)) | (1ull << 51));
    double r = (hi + c) - c;
    const double half = std::bit_cast<double>(expo - (32ull << 52));   // 2^(e - 32); tiny hi: flushed below
    const double rest = hi - r;
    if (rest == half && lo > 0.0) r += 2.0 * half;
    if (rest == -half && lo < 0.0) r -= 2.0 * half;
    return std::fabs(r) < adr_detail::kFloatMin ? 0.0 : r;
}
inline double add(double a, double b) {
    const double s = a + b, v = s - a;
    return round32(s, (a - (s - v)) + (b - v));
}
inline double mul(double a, double b) {
    const double p = a * b;
    // a b - p exactly: the instruction, where std::fma may be a library call
    return round32(p, _mm_cvtsd_f64(_mm_fmsub_sd(_mm_set_sd(a), _mm_set_sd(b), _mm_set_sd(p))));
}
// `FLOAT w BY -31`: the signed word as -1 .. 1, exact.
inline double fromWord(std::uint32_t w) { return double(std::int32_t(w)) * 0x1p-31; }

// A register stored: its float word, the significand truncated to 24 bits, a zero as +0
// (adr_detail::storeF32).
inline float store(double x) { return adr_detail::storeF32(x); }

// ---- four lanes, each the scalar's words

namespace detail {
// c = 1.5 x 2^(e + 21), e x's binary exponent (0 for a zero): adding it puts a value of x's binade
// on the 32-bit grid of that binade, 2^(e - 31), the sum staying in c's binade, whose ulp that is.
NORDVST_FORCEINLINE __m256d grid(__m256d x) {
    const __m256d e2 = _mm256_and_pd(x, _mm256_castsi256_pd(_mm256_set1_epi64x(0x7FF0000000000000ll)));   // 2^e
    return _mm256_mul_pd(e2, _mm256_set1_pd(0x1.8p21));
}
}  // namespace detail

// round32, the denormals kept (the caller's results never fall below the float normals but to an
// exact +0): hi + lo rounded to odd at 53 bits first, where lo is not 0 and hi's last bit is even
// hi stepping one unit toward lo (its bits up when they share a sign, down when not); then to 32
// bits to nearest even, through c (detail::grid). Rounding to odd at 53 >= 32 + 2 bits first makes
// the two roundings the one rounding of hi + lo, ties included.
NORDVST_FORCEINLINE __m256d round32Kept(__m256d hi, __m256d lo) {
    const __m256i bits = _mm256_castpd_si256(hi);
    const __m256i one = _mm256_set1_epi64x(1);
    const __m256i even = _mm256_cmpeq_epi64(_mm256_and_si256(bits, one), _mm256_setzero_si256());
    const __m256i inexact = _mm256_castpd_si256(_mm256_cmp_pd(lo, _mm256_setzero_pd(), _CMP_NEQ_OQ));
    const __m256i toward = _mm256_or_si256(
        _mm256_cmpgt_epi64(_mm256_setzero_si256(), _mm256_xor_si256(bits, _mm256_castpd_si256(lo))), one);   // +1 or -1
    const __m256d odd = _mm256_castsi256_pd(_mm256_add_epi64(bits, _mm256_and_si256(_mm256_and_si256(even, inexact), toward)));
    const __m256d c = detail::grid(odd);
    return _mm256_sub_pd(_mm256_add_pd(odd, c), c);
}
// a + b (twoSum) and a b, each rounded once, the denormals kept as round32Kept. The product
// rounds through an fma: fma(a, b, c) - c, c from a b rounded to a double (a power of two that
// rounding reaches is the 32-bit rounding's too), puts the exact product on the 32-bit grid to
// nearest even; the subtraction is exact.
NORDVST_FORCEINLINE __m256d addKept(__m256d a, __m256d b) {
    const __m256d s = _mm256_add_pd(a, b), v = _mm256_sub_pd(s, a);
    return round32Kept(s, _mm256_add_pd(_mm256_sub_pd(a, _mm256_sub_pd(s, v)), _mm256_sub_pd(b, v)));
}
NORDVST_FORCEINLINE __m256d mulKept(__m256d a, __m256d b) {
    const __m256d c = detail::grid(_mm256_mul_pd(a, b));
    return _mm256_sub_pd(_mm256_fmadd_pd(a, b, c), c);
}

// round32, add and mul on each lane, the scalar's words: the forms above, below the float normals
// +0, as the scalar's.
NORDVST_FORCEINLINE __m256d round32(__m256d hi, __m256d lo) { return adr_lanes_detail::flushTiny(round32Kept(hi, lo)); }
NORDVST_FORCEINLINE __m256d add(__m256d a, __m256d b) { return adr_lanes_detail::flushTiny(addKept(a, b)); }
NORDVST_FORCEINLINE __m256d mul(__m256d a, __m256d b) { return adr_lanes_detail::flushTiny(mulKept(a, b)); }
// store on each lane, x from round32 (a zero is +0 there, nothing below the normals): so
// adr_lanes_detail::storeF32 without its flush, which the block's every sample would pay.
NORDVST_FORCEINLINE __m128 store(__m256d x) {
    return _mm256_cvtpd_ps(_mm256_castsi256_pd(_mm256_andnot_si256(
        _mm256_set1_epi64x((1ll << adr_detail::kDropToFloat) - 1), _mm256_castpd_si256(x))));
}

}  // namespace nordvst::synth::sharc40
