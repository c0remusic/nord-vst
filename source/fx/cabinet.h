#pragma once
// AMP cabinet: the firmware routine 0x122A1D as its measured impulse response.
//
// Ported from nd-matrix-1 crates/nord-core/src/fx/fw_cabinet.rs (PolyForm
// Noncommercial 1.0.0). There the routine (a FIR and a bank of biquads) is
// exactly linear, time invariant and channel independent on the SHARC oracle,
// so its whole behaviour is the impulse response; the first 400 samples
// (99.9999 % of the energy) are its taps (amp_tables.h). The response was
// measured on the organ unit; the same cabinet on the piano and synth units
// is ASSUMED there. No latency.
//
// The sums are the Rust port's, word for word: the history is a 400-slot ring
// whose newest slot moves down by one per frame, and each output is a + b,
// `a` the sequential sum of the taps below the ring's split and `b` of the
// taps above it, both starting from -0.0 as Rust's float sum does. The ring
// phase therefore decides the bits; fw_cabinet.rs's lockstep and block forms
// are this order too (its tests compare them to this one, bit for bit).

#include "fx/amp_tables.h"
#include "fx/sharc.h"

#include <algorithm>
#include <cstdint>
#include <immintrin.h>
#include <iterator>

namespace nordvst::fx {

class Cabinet {
public:
    static constexpr int kTaps = 400;
    static_assert(std::size(amp_tables::kTapsTwin) == kTaps);

    // The cabinet of amp type `kind` (kAmpTypeNew 1..6; pairs share one),
    // with a silent history and the ring at slot 0.
    void reset(int kind) {
        reset(kind <= 2 ? amp_tables::kTapsTwin : kind <= 4 ? amp_tables::kTapsJc : amp_tables::kTapsSmall);
    }

    // The same with kTaps tap words of the caller's.
    void reset(const std::uint32_t* taps) {
        for (int i = 0; i < kTaps; ++i) taps_[i] = sharc::f(taps[i]);
        std::fill(std::begin(hist_), std::end(hist_), 0.0f);
        pos_ = 0;
        at_ = 0;
    }

    // `count` stereo frames in place: [l0, r0, l1, r1, ...]. Each output is
    // a + b, the sums over the ring's two slices in nd-matrix-1's order: with
    // the ring's slot pos (one lower each frame) and split = kTaps - pos, `a`
    // sums x[n - j] t[j] for j from 0 below split, `b` from split to the end,
    // each in that order. Four frames run side by side in the lanes of one
    // register, left and right each in its own, every lane its own sums in
    // that same order: the same words, without the wait of a sum on itself.
    void process(float* frames, int count) {
        for (int n = 0; n < count; n += kLanes) {
            const int c = std::min(kLanes, count - n);
            alignas(32) std::int32_t split[2 * kLanes];
            for (int f = 0; f < kLanes; ++f) {
                if (f < c) {
                    pos_ = pos_ == 0 ? kTaps - 1 : pos_ - 1;
                    put(frames + 2 * (n + f));
                }
                const int pos = f < c ? pos_ : 0;   // a lane past the frames: any split, discarded
                split[2 * f] = split[2 * f + 1] = kTaps - pos;
            }
            // frame n's slot in the second copy, the 399 before it and the 3 after it contiguous
            const float* now = hist_ + 2 * ((at_ - c) % kRing + kRing);
            const __m256i splits = _mm256_load_si256(reinterpret_cast<const __m256i*>(split));
            __m256 a = _mm256_set1_ps(-0.0f), b = a;
            for (int j = 0; j < kTaps; ++j) {
                const __m256 term = _mm256_mul_ps(_mm256_loadu_ps(now - 2 * j), _mm256_set1_ps(taps_[j]));
                const __m256 below = _mm256_castsi256_ps(_mm256_cmpgt_epi32(splits, _mm256_set1_epi32(j)));
                a = _mm256_blendv_ps(a, _mm256_add_ps(a, term), below);
                b = _mm256_blendv_ps(_mm256_add_ps(b, term), b, below);
            }
            alignas(32) float out[2 * kLanes];
            _mm256_store_ps(out, _mm256_add_ps(a, b));
            std::copy_n(out, 2 * c, frames + 2 * n);
        }
    }

private:
    static constexpr int kLanes = 4;
    // The history: frame t at slot t % kRing, in two copies kRing apart, and
    // its first kLanes - 1 slots a third time, so frame n's taps and the
    // frames after it in a call are one contiguous run.
    static constexpr int kRing = 512;
    static_assert(kRing >= kTaps + kLanes);

    void put(const float* frame) {
        const int slot = int(at_++ % kRing);
        const int copies = slot < kLanes - 1 ? 3 : 2;
        for (int copy = 0; copy < copies; ++copy) std::copy_n(frame, 2, hist_ + 2 * (slot + copy * kRing));
    }

    float taps_[kTaps] = {};
    float hist_[2 * (2 * kRing + kLanes - 1)] = {};
    int pos_ = 0;
    unsigned at_ = 0;   // frames written
};

} // namespace nordvst::fx
