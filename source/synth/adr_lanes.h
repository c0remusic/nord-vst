#pragma once
// The ADR chain of adr.h on eight voices at once, one per lane (analog-port
// ticket 04, performance): each lane's level is, word for word, the level the
// scalar chain gives that voice (synth_filters_test testLanes holds it there).
//
// The records come from the scalar laws (AmpAdr / FilterAdr noteOn) and are
// copied into the voice's lane; a pass then runs adrStep's operations in the
// register: the product and the sum in double, each rounded to a 32-bit
// significand to nearest even with denormals flushed (round32), the
// thresholds, and the truncating store (storeF32). The products of two floats
// are exact in double, so each operation rounds once, as the scalar's does.

#include "synth/adr.h"
#include "synth/lanes.h"

#include <immintrin.h>

#include <cstdint>

namespace nordvst::synth {

namespace adr_lanes_detail {

// Below kFloatMin in magnitude (2^-126): +0.
inline __m256d flushTiny(__m256d x) {
    const __m256d mag = _mm256_andnot_pd(_mm256_set1_pd(-0.0), x);
    return _mm256_andnot_pd(_mm256_cmp_pd(mag, _mm256_set1_pd(adr_detail::kFloatMin), _CMP_LT_OQ), x);
}

// adr_detail::round32 on four doubles.
inline __m256d round32(__m256d x) {
    const __m256i bits = _mm256_castpd_si256(x);
    const __m256i expMask = _mm256_set1_epi64x(0x7FF0000000000000LL);
    const __m256i nonFinite = _mm256_cmpeq_epi64(_mm256_and_si256(bits, expMask), expMask);
    const __m256d zero = _mm256_cmp_pd(x, _mm256_setzero_pd(), _CMP_EQ_OQ);
    const __m256d keep = _mm256_or_pd(zero, _mm256_castsi256_pd(nonFinite));  // returned as they are
    constexpr int drop = adr_detail::kDropTo32;
    const __m256i low = _mm256_set1_epi64x((1LL << drop) - 1);
    const __m256i half = _mm256_set1_epi64x(1LL << (drop - 1));
    const __m256i rem = _mm256_and_si256(bits, low);
    __m256i kept = _mm256_andnot_si256(low, bits);
    const __m256i one = _mm256_set1_epi64x(1LL << drop);  // the last kept bit
    const __m256i odd = _mm256_cmpeq_epi64(_mm256_and_si256(kept, one), one);
    const __m256i up = _mm256_or_si256(_mm256_cmpgt_epi64(rem, half),
                                       _mm256_and_si256(_mm256_cmpeq_epi64(rem, half), odd));
    kept = _mm256_add_epi64(kept, _mm256_and_si256(up, one));
    return _mm256_blendv_pd(flushTiny(_mm256_castsi256_pd(kept)), x, keep);
}

// adr_detail::storeF32 on four doubles: truncated to a float's significand, below 2^-126 (and 0) +0.
inline __m128 storeF32(__m256d x) {
    const __m256i bits = _mm256_castpd_si256(x);
    const __m256d t = _mm256_castsi256_pd(_mm256_andnot_si256(_mm256_set1_epi64x((1LL << adr_detail::kDropToFloat) - 1), bits));
    return _mm256_cvtpd_ps(flushTiny(t));
}

}  // namespace adr_lanes_detail

struct AdrLanes {
    static constexpr int kWidth = FV::kWidth;
    static_assert(kWidth == 8, "pass runs the lanes as two halves of four doubles");

    alignas(32) float a[3][kWidth] = {};    // per record (attack, decay, release), per lane
    alignas(32) float b[3][kWidth] = {};
    alignas(32) float thr[3][kWidth] = {};
    alignas(32) float y[kWidth] = {};
    alignas(32) std::int32_t phase[kWidth] = {};   // 0 attack, 1 decay, 2 release

    // A voice starting on `lane`: its records, as the scalar law built them. `fromRest` false: the
    // attack starts from the lane's level (MONO's retrigger on its sounding voice).
    void start(int lane, const AdrRecord (&rec)[3], bool fromRest = true) {
        for (int r = 0; r < 3; ++r) {
            a[r][lane] = rec[r].a;
            b[r][lane] = rec[r].b;
            thr[r][lane] = rec[r].thr;
        }
        if (fromRest) y[lane] = 0.0f;
        phase[lane] = 0;
    }

    // `lane`'s release becomes the steal's record (its gate is off from here). Returns the passes the
    // level takes to its restart, at 0.
    int steal(int lane) {
        a[2][lane] = kStealRecord.a;
        b[2][lane] = kStealRecord.b;
        thr[2][lane] = kStealRecord.thr;
        y[lane] = std::min(y[lane], 1.0f);
        int passes = 0;
        AdrAction action = AdrAction::None;
        for (float left = y[lane]; action != AdrAction::Restart; ++passes) left = adrStep(left, kStealRecord, action);
        return passes;
    }

    // One pass of every lane (AmpAdr::pass): a lane whose gate is off moves to its release
    // record; the level of each lane comes back. Each lane's record words, a[phase][k], b and
    // thr, are picked in the register by blends on its phase.
    FV pass(const bool gate[kWidth]) {
        using namespace adr_lanes_detail;
        const __m256i zero = _mm256_setzero_si256();
        const __m256i gates = _mm256_cvtepu8_epi32(_mm_loadl_epi64(reinterpret_cast<const __m128i*>(gate)));
        __m256i ph = _mm256_load_si256(reinterpret_cast<const __m256i*>(phase));
        ph = _mm256_blendv_epi8(ph, _mm256_set1_epi32(2), _mm256_cmpeq_epi32(gates, zero));
        const MV attack{_mm256_castsi256_ps(_mm256_cmpeq_epi32(ph, zero))};
        const MV decay{_mm256_castsi256_ps(_mm256_cmpeq_epi32(ph, _mm256_set1_epi32(1)))};
        const auto pick = [&](const float (&r)[3][kWidth]) {
            return select(attack, FV::load(r[0]), select(decay, FV::load(r[1]), FV::load(r[2]))).v;
        };
        const __m256 ra = pick(a), rb = pick(b), rt = pick(thr), yv = _mm256_load_ps(y);
        const auto half = [](__m256 v, int h) { return h == 0 ? _mm256_castps256_ps128(v) : _mm256_extractf128_ps(v, 1); };
        __m128 level[2];
        int link = 0;
        for (int h = 0; h < 2; ++h) {
            const int o = 4 * h;
            const __m256d yd = _mm256_cvtps_pd(half(yv, h));
            const __m256d ad = _mm256_cvtps_pd(half(ra, h));
            const __m256d bd = _mm256_cvtps_pd(half(rb, h));
            const __m256d td = _mm256_cvtps_pd(half(rt, h));
            __m256d out = round32(_mm256_add_pd(round32(_mm256_mul_pd(yd, ad)), bd));
            const __m256d below = _mm256_cmp_pd(out, td, _CMP_LT_OQ);
            out = _mm256_blendv_pd(out, td, below);
            const __m256d restart = _mm256_and_pd(below, _mm256_cmp_pd(td, _mm256_setzero_pd(), _CMP_LT_OQ));
            out = _mm256_andnot_pd(restart, out);
            const __m256d over = _mm256_cmp_pd(out, _mm256_set1_pd(1.0), _CMP_GT_OQ);
            out = _mm256_blendv_pd(out, _mm256_set1_pd(1.0), over);
            link |= _mm256_movemask_pd(over) << o;
            level[h] = storeF32(out);
        }
        const __m256 l = _mm256_set_m128(level[1], level[0]);
        _mm256_store_ps(y, l);
        // an attack that reached 1 moves to its decay
        const __m256i bit = _mm256_setr_epi32(1, 2, 4, 8, 16, 32, 64, 128);
        const __m256i linked = _mm256_cmpeq_epi32(_mm256_and_si256(_mm256_set1_epi32(link), bit), bit);
        ph = _mm256_blendv_epi8(ph, _mm256_set1_epi32(1), _mm256_and_si256(linked, _mm256_castps_si256(attack.m)));
        _mm256_store_si256(reinterpret_cast<__m256i*>(phase), ph);
        return FV(l);
    }
};

}  // namespace nordvst::synth
