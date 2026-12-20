#pragma once
// The filter's DRIVE (analog-port ticket 20): the per-voice block after the filter stage on ORG
// core 2 (pc 0x127CE7, 16 copies), ported from the firmware in its order of operations, in the
// core's 40-bit registers (sharc40.h). Per sample and lane:
//
//   y = st(bus + fmul(lerp(T, FIX31_sat(fmul(x, fmul(w42, fmul(f16, V))))), fmul(fmul(f18, A), w44)))
//
// - x: the filter stage's output; f16, f18: the gains the stage writes (filter.h FilterCoefs
//   gainIn, gainOut: 1.0 but on the ladder);
// - V = DM(0xC10B6): the amp envelope's level times the velocity gain (VERIFIED, ticket 20's run 3:
//   the amp's attack word moves it, the filter's does not, velocity setting 3 scales it). So the
//   amp is before the shaper, and DRIVE bites with the envelope and the velocity. V's own word is
//   ASSUMED: the voices form it as the float product of their amp level and velocity gain, where
//   the firmware's writer (pc 0x127599) takes two 40-bit products of its own words, stored; the
//   block is held to the oracle from a given V. Its scale is the firmware's: 1.0 at the attack's top
//   on a velocity word of 1.0 (VERIFIED by run, tools/ns4_samples_drive_oracle.py);
// - A = DM(0xC10BC): 0 before the key, 1.0 from note-on (VERIFIED run); a key-zone crossfade gain
//   by the listing (INFERRED), never run at another value: kDriveA, 1;
// - V and A are broadcast loads: lane y reads lane x's (VERIFIED, 768 of 768 y words);
// - w42 (gain_in), w44 (gain_out), the curve flag w46: the ARM's record for the type and DRIVE
//   (driveRecord), read live on every pass (VERIFIED, read watch); the curve T is latched at the
//   voice's note-on (slot init, writer 0x120C58: VERIFIED run), the identity {-1, 0, 1} for flag 0,
//   else the 1025-point curve 0xB02E8, or the ladder's 0xC06DF when the stage is the ladder;
// - FIX31_sat: FIX F BY 31 to nearest even, saturating; the index its bits 22..31 (FEXT 22:10,
//   sign-extended), the fraction its low 22 bits (FDEP 9:22, FLOAT BY -31);
// - st: the store keeps the register's top 32 bits; the bus is the voice's own slot (cleared each
//   pass), so a voice's word is st(z), z the product (shape below).
//
// Held to the firmware's oracle word for word, 1536 of 1536 words (tests/synth_drive_test.cpp,
// tests/golden/synth_drive_oracle.h from tools/ndm1_synth_drive_oracle.py). Not exercised: w42 !=
// w43 (the ARM always sends equal pairs). Nothing removes the asymmetric curve's DC before the
// core's output (VERIFIED in ORG core 2, ticket 20's run 5; ASSUMED past it).

#include "synth/drive_tables.h"
#include "synth/filter.h"
#include "synth/lanes.h"
#include "synth/sharc40.h"

#include <immintrin.h>

#include <algorithm>
#include <cstdint>
#include <iterator>

namespace nordvst::synth {

// The record the ARM's commit 0xC01BD680 sends (strip words 42..47): the curve flag, gain_in,
// gain_out (drive_tables.h, VERIFIED: the listing, the CODE image and a run of the commit).
struct DriveRecord {
    bool curve = false;
    float in = 0.5f, out = 2.0f;
};

// The record for `drive` 0..3 on `type`; FILTER ON off is the firmware's type 6 (the null stage),
// whose record is the other types' DRIVE 0 at any DRIVE (VERIFIED by run on the ARM: kFltEnable 0
// gives the strip type 6, and the commit reads that record, in ANALOG and in SAMPLES; synth-spec.md).
inline DriveRecord driveRecord(FilterType type, int drive, bool on) {
    namespace t = drive_tables;
    const int d = on ? std::clamp(drive, 0, 3) : 0;
    const std::uint32_t* r = (on && type == FilterType::Ladder ? t::kLadderRecords : t::kNormalRecords) + 3 * d;
    return {r[0] != 0, fx::sharc::f(r[1]), fx::sharc::f(r[2])};
}

// The curve a voice reads, latched at its note-on, in drive_detail::kCurves' order.
enum class DriveCurve : std::uint8_t { line, curve, ladder };
inline DriveCurve driveCurve(FilterType type, int drive, bool on) {
    if (!driveRecord(type, drive, on).curve) return DriveCurve::line;
    return type == FilterType::Ladder ? DriveCurve::ladder : DriveCurve::curve;
}

// A: 1.0 from the note-on (the header).
inline constexpr float kDriveA = 1.0f;

namespace drive_detail {

inline constexpr int kPoints = 1025, kCenter = 512;

// Each curve's point t and step d = fsub(t[j + 1], t[j]) in the 40-bit registers, the step held
// times 2^-22 (so the fraction is read as its whole 22-bit word: fr d is the same product), a pair
// at td[j] (one load reads both), the three curves side by side in DriveCurve's order. The identity
// {-1, 0, 1} read at FEXT 31 is here the line i / 512 read at FEXT 22 as the curves are: both give
// y = q / 2^31 exactly, every operation exact (tests/synth_drive_test holds the identity cases to
// the oracle).
struct Curves {
    alignas(16) double td[3 * kPoints][2];
};
inline Curves makeCurves() {
    namespace dt = drive_tables;
    static_assert(dt::kLine[0] == 0xBF800000u && dt::kLine[1] == 0u && dt::kLine[2] == 0x3F800000u,
                  "the identity curve is {-1, 0, 1}");
    static_assert(std::size(dt::kCurve) == kPoints && std::size(dt::kLadderCurve) == kPoints,
                  "the curves are the generated tables' length");
    Curves c{};
    for (int j = 0; j < kPoints; ++j) {
        c.td[j][0] = double(j - kCenter) / kCenter;
        c.td[kPoints + j][0] = fx::sharc::value(dt::kCurve[j]);
        c.td[2 * kPoints + j][0] = fx::sharc::value(dt::kLadderCurve[j]);
    }
    for (int k = 0; k < 3; ++k)
        for (int j = k * kPoints; j + 1 < (k + 1) * kPoints; ++j)
            c.td[j][1] = sharc40::add(c.td[j + 1][0], -c.td[j][0]) * 0x1p-22;   // the fraction's scale, exact
    return c;
}
inline const Curves kCurves = makeCurves();

}  // namespace drive_detail

// The block's two gains of a call, four lanes: in = fmul(w42, fmul(f16, V)), out =
// fmul(fmul(f18, A), w44), as the block forms them before its loop. `in31` is in x 2^31, exact:
// fmul(x, in) x 2^31, the FIX's operand, is then one rounding of x in31 (a power of two commutes
// with the rounding; below the normals both read FIX 0).
struct DriveGains {
    __m256d in31, out;
};
inline DriveGains driveGains(__m256d f16, __m256d v, __m256d a, __m256d w42, __m256d f18, __m256d w44) {
    using namespace sharc40;
    return {_mm256_mul_pd(mul(w42, mul(f16, v)), _mm256_set1_pd(0x1p31)), mul(mul(f18, a), w44)};
}

// The offset in drive_detail::kCurves of a curve's centre point, a lane's `curve` for shape().
inline std::int32_t driveCurveBase(DriveCurve curve) {
    return int(curve) * drive_detail::kPoints + drive_detail::kCenter;
}

namespace drive_detail {

// The shaper's steps on four lanes. drive() runs a step on all its registers before the next.
//
// The steps round without flushing below the float normals (sharc40's Kept forms), the same words
// as the flushing ones here: FIX reads any value under 2^-126 as 0; the curves' points and steps
// are 0 or at least 2^-60 in magnitude (the steps as held, 2^-82) and never -0 (synth_drive_test
// holds the tables to it), so fr d, t0 + fr d and its product by out (at least 0.16) are 0 or far
// above the normals, a zero +0.

// The table's point, step and fraction at FIX31_sat(u), u = p 2^31: the index bits 22..31, the
// fraction the low 22 bits. FIX: converted at the default rounding, nearest even, after a clamp
// at the top (a value past it rounds there either way); past the bottom the conversion's own
// out-of-range word, 0x80000000, is the saturated one, and NaN's too (min passes its second
// operand on NaN: u, which converts to 0x80000000, as the clamp at both ends gave). Four pair
// loads, not two gathers: faster on the bench's Zen 2.
struct Lookup {
    __m256d t0, d, fr;
};
NORDVST_FORCEINLINE __m128i fixWord(__m256d u) { return _mm256_cvtpd_epi32(_mm256_min_pd(_mm256_set1_pd(0x1p31 - 1.0), u)); }
NORDVST_FORCEINLINE Lookup lookup(__m256d u, __m128i base) {
    const __m128i q = fixWord(u);
    alignas(16) std::int32_t at[4];
    _mm_store_si128(reinterpret_cast<__m128i*>(at), _mm_add_epi32(_mm_srai_epi32(q, 22), base));
    const __m256d a = _mm256_set_m128d(_mm_load_pd(kCurves.td[at[2]]), _mm_load_pd(kCurves.td[at[0]]));   // t0 d of lanes 0, 2
    const __m256d b = _mm256_set_m128d(_mm_load_pd(kCurves.td[at[3]]), _mm_load_pd(kCurves.td[at[1]]));   // and of 1, 3
    return {_mm256_unpacklo_pd(a, b), _mm256_unpackhi_pd(a, b),
            _mm256_cvtepi32_pd(_mm_and_si128(q, _mm_set1_epi32(0x3FFFFF)))};   // fr as its word
}

// Lanes 0..3 (h 0) or 4..7 (h 1) of x, as registers.
NORDVST_FORCEINLINE __m256d half(FV x, int h) {
    return _mm256_cvtps_pd(h == 0 ? _mm256_castps256_ps128(x.v) : _mm256_extractf128_ps(x.v, 1));
}

}  // namespace drive_detail

// The shaper on four lanes, each lane's curve at its base (driveCurveBase): fmul(lerp(T,
// FIX31_sat(fmul(x, in))), out), the register before the bus. x is finite (the filter zeroes a
// non-finite input).
inline __m256d driveShape(__m128 x, const DriveGains& g, __m128i base) {
    using namespace sharc40;
    const drive_detail::Lookup l = drive_detail::lookup(mulKept(_mm256_cvtps_pd(x), g.in31), base);
    return mulKept(addKept(l.t0, mulKept(l.fr, l.d)), g.out);
}

// The block on N samples of C channels of eight lanes (AnalogVoices), a voice a lane, its own bus:
// x[c][i] becomes st(z), driveShape's steps, every channel's in one pass (more independent chains
// to overlap). `gains` and `base` are the lanes 0..3 and 4..7.
template <int N, int C = 1>
void drive(FV* const (&x)[C], const DriveGains (&gains)[2], const __m128i (&base)[2]) {
    using namespace sharc40;
    constexpr int H = 2 * N * C;   // the registers: channel c's sample i, lanes 0..3 at 2(cN + i), 4..7 next
    __m256d v[H];
    for (int h = 0; h < H; ++h) v[h] = mulKept(drive_detail::half(x[h / (2 * N)][h / 2 % N], h % 2), gains[h % 2].in31);
    const __m128i line = _mm_set1_epi32(driveCurveBase(DriveCurve::line));
    if (_mm_movemask_epi8(_mm_and_si128(_mm_cmpeq_epi32(base[0], line), _mm_cmpeq_epi32(base[1], line))) == 0xFFFF) {
        // every lane on the identity: t0 + fr d is q 2^-31 exactly (the line's point (q >> 22) 2^-9
        // and step 2^-9 x the fraction, 32 bits at most), so the table is not read
        for (int h = 0; h < H; ++h)
            v[h] = _mm256_mul_pd(_mm256_cvtepi32_pd(drive_detail::fixWord(v[h])), _mm256_set1_pd(0x1p-31));
    } else {
        drive_detail::Lookup l[H];
        for (int h = 0; h < H; ++h) l[h] = drive_detail::lookup(v[h], base[h % 2]);
        for (int h = 0; h < H; ++h) v[h] = mulKept(l[h].fr, l[h].d);
        for (int h = 0; h < H; ++h) v[h] = addKept(l[h].t0, v[h]);
    }
    for (int h = 0; h < H; ++h) v[h] = mulKept(v[h], gains[h % 2].out);
    for (int j = 0; j < N * C; ++j) x[j / N][j % N] = FV(_mm256_set_m128(store(v[2 * j + 1]), store(v[2 * j])));
}

// The gains of eight lanes (drive's), w42, A, f18 and w44 the same on every lane.
inline void driveGains(DriveGains (&out)[2], FV f16, FV v, float a, float w42, float f18, float w44) {
    using drive_detail::half;
    for (int h = 0; h < 2; ++h)
        out[h] = driveGains(half(f16, h), half(v, h), _mm256_set1_pd(a), _mm256_set1_pd(w42), _mm256_set1_pd(f18),
                            _mm256_set1_pd(w44));
}

// One voice's word (a voice by hand in the tests): the block on x, its own bus.
inline float driveSample(float x, float f16, float v, float a, const DriveRecord& rec, float f18, DriveCurve curve) {
    const DriveGains g = driveGains(_mm256_set1_pd(f16), _mm256_set1_pd(v), _mm256_set1_pd(a), _mm256_set1_pd(rec.in),
                                    _mm256_set1_pd(f18), _mm256_set1_pd(rec.out));
    return _mm_cvtss_f32(sharc40::store(driveShape(_mm_set1_ps(x), g, _mm_set1_epi32(driveCurveBase(curve)))));
}

}  // namespace nordvst::synth
