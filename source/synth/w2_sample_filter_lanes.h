#pragma once
// The Wave 2's sample filter of eight SAMPLES voices at once, one per lane, at the Wave 2's rate
// (wave2-port ticket 91): each call takes 4 frames at F, two Wave 2 passes. w2::Interpolator doubles
// each pass's 2 frames to 4 at 2F and w2::SampleFilter runs on them (w2_sample_filter.h, both held
// to the oracle); a lane's words are, word for word, those two's (w2_sample_filter_test, and
// samples_section_test through the voice).
//
// The plugin's own, the user's choice of 2026-12-16, with no firmware source:
// - back to F by keeping the second of each pair of 2F frames, where the Wave 2's voice stays at
//   2F. It adds no filter: within 0.06 dB of the interpolator and the filter at 2F up to 16 kHz,
//   where they pass more than -60 dB (w2_sample_filter_test, FREQ 48 to 127);
// - a lane whose note has ENABLE off gives its reads unchanged, where the Wave 2 still interpolates.
// ASSUMED: the filter steps on the note's first call; the Wave 2 runs nothing on the key on's pass.

#include "synth/adr_lanes.h"
#include "synth/w2_sample_filter.h"

#include <immintrin.h>

namespace nordvst::synth {

class SampleFilterLanes {
public:
    static constexpr int kWidth = FV::kWidth;

    // A note starting on `lane`, its type and cutoff from the key on's law.
    void start(int lane, const w2::SampleFilterWords& words, int key, int velocity) {
        w2::SampleFilter f;
        f.noteOn(words, key, velocity);
        on_[lane] = f.enabled() ? -1.0 : 0.0;
        second_[lane] = words.type > 0 ? -1.0 : 0.0;
        c1_[lane] = f.c1();
        c2_[lane] = f.c2();
        for (auto& channel : state_)
            for (auto& s : channel) s[lane] = 0.0;
        mask_ = (mask_ & ~(1u << lane)) | unsigned(f.enabled()) << lane;
    }

    // One call of one channel (0 the left, 1 the right) in place, x[frame][lane], for the lanes of
    // `live` whose note has the filter on. A channel runs on every call of a note or on none of them.
    void run(int channel, float x[4][kWidth], unsigned live) {
        for (int h = 0; h < kWidth; h += 4)
            if ((live & mask_) >> h & 0xFu) half(state_[channel], x, h);
    }

private:
    // A store that keeps the sign of a 0 (Oscillator::store), of one flushed too (filter_detail::store).
    static __m256d store(__m256d x, bool flushedSign) {
        constexpr long long kLow = (1LL << adr_detail::kDropToFloat) - 1;
        const __m256d sign = _mm256_and_pd(x, _mm256_set1_pd(-0.0));
        const __m256d t = _mm256_andnot_pd(_mm256_castsi256_pd(_mm256_set1_epi64x(kLow)), x);
        const __m256d keeps = flushedSign ? sign : _mm256_and_pd(sign, _mm256_cmp_pd(x, _mm256_setzero_pd(), _CMP_EQ_OQ));
        return _mm256_or_pd(adr_lanes_detail::flushTiny(t), keeps);
    }

    // filter_detail::stage on four lanes.
    static __m256d stage(__m256d* s, __m256d u, __m256d c1, __m256d c2) {
        using adr_lanes_detail::round32;
        const __m256d s1 = s[0], s3 = s[2], point5 = _mm256_set1_pd(0.5), one = _mm256_set1_pd(1.0);
        const __m256d v = _mm256_mul_pd(round32(_mm256_add_pd(u, s[1])), point5);
        const __m256d t = round32(_mm256_add_pd(s3, round32(_mm256_mul_pd(s1, c1))));
        const __m256d d = round32(_mm256_sub_pd(round32(_mm256_sub_pd(v, t)), round32(_mm256_mul_pd(s1, c2))));
        const __m256d e = round32(_mm256_add_pd(round32(_mm256_mul_pd(d, c1)), s1));
        s[0] = store(_mm256_max_pd(_mm256_min_pd(e, one), _mm256_set1_pd(-1.0)), true);
        s[1] = store(u, true);
        s[2] = store(t, true);
        return _mm256_mul_pd(round32(_mm256_add_pd(t, s3)), point5);
    }

    void half(double (&state)[12][kWidth], float x[4][kWidth], int h) {
        using adr_lanes_detail::round32;
        const auto word = [](std::uint32_t w) { return _mm256_set1_pd(double(std::bit_cast<float>(w))); };
        const auto& q = w2::Oscillator::HalfBand::kBiquad;
        const __m256d b0 = word(q[0]), b1 = word(q[1]), b2 = word(q[2]), a1 = word(q[3]), a2 = word(q[4]);
        const __m256d c1 = _mm256_load_pd(c1_ + h), c2 = _mm256_load_pd(c2_ + h);
        const __m256d on = _mm256_load_pd(on_ + h), second = _mm256_load_pd(second_ + h);
        __m256d s[12];   // the interpolator's three sections' s1, s2, then the filter's two stages' s1..s3
        for (int i = 0; i < 12; ++i) s[i] = _mm256_load_pd(state[i] + h);
        for (int i = 0; i < 4; ++i) {
            const __m128 read = _mm_load_ps(x[i] + h);
            const __m256d in = _mm256_cvtps_pd(_mm_max_ps(_mm_min_ps(read, _mm_set1_ps(3.0f)), _mm_set1_ps(-3.0f)));
            __m256d y1{}, y2{};
            for (int k = 0; k < 2; ++k) {
                __m256d u = in;
                for (int n = 0; n < 6; n += 2) {
                    const __m256d y = round32(_mm256_add_pd(round32(_mm256_mul_pd(b0, u)), s[n]));
                    const __m256d t = round32(_mm256_add_pd(round32(_mm256_mul_pd(b1, u)), s[n + 1]));
                    s[n] = round32(_mm256_sub_pd(t, _mm256_mul_pd(a1, y)));   // a1 is 0
                    s[n + 1] = round32(_mm256_sub_pd(round32(_mm256_mul_pd(b2, u)), round32(_mm256_mul_pd(a2, y))));
                    u = store(y, false);
                }
                y1 = stage(s + 6, u, c1, c2);
                y2 = stage(s + 9, y1, c1, c2);
            }
            if (i % 2 == 1)   // the pass's end stores the sections' states
                for (int n = 0; n < 6; ++n) s[n] = store(s[n], false);
            const __m128 y = _mm256_cvtpd_ps(store(_mm256_blendv_pd(y1, y2, second), true));
            _mm_store_ps(x[i] + h, _mm_blendv_ps(read, y, _mm256_cvtpd_ps(on)));
        }
        for (int i = 0; i < 12; ++i) _mm256_store_pd(state[i] + h, s[i]);
    }

    alignas(32) double state_[2][12][kWidth] = {};   // [channel][word][lane]
    alignas(32) double c1_[kWidth] = {}, c2_[kWidth] = {};
    alignas(32) double on_[kWidth] = {}, second_[kWidth] = {};   // -1: ENABLE on; TYPE 1, stage 2's output
    unsigned mask_ = 0;                              // the same, lane k as bit k
};

}  // namespace nordvst::synth
