#pragma once
// The ANALOG section's 2:1 decimator (synth-analog ticket 09), eight F frames to a register.
//
// It is RateMatch::Down at a ratio of exactly 2 on the section's mono sum, the same words. At
// ratio 2 every F frame reads its kernel at fraction 0, so one row serves them all, and frame k
// sums its 2 hd taps over the stage samples 2k + 1 - hd .. 2k + hd, in Down's order. Here eight
// consecutive frames run at once, one a lane: each lane adds its products in that order, each a
// multiply then an add (no FMA: CMakeLists.txt), so each lane's word is Down's.
//
// Where Down skips a tap before the first stage sample, this reads a zero: the product is +-0,
// and an accumulator that starts at +0 is never -0, so adding it changes no word. The same holds
// for a silent input, so silence needs no skip.
//
// The stage samples are kept split by parity, so the eight lanes of one tap read eight
// consecutive words.

#include "fx/rate_match.h"
#include "synth/lanes.h"

#include <array>
#include <cassert>
#include <cstdint>
#include <cstdlib>
#include <cstring>

namespace nordvst::synth {

class Decimator {
public:
    // Calls of 4 stage samples it holds between two takes: a chunk of the section's.
    static constexpr int kChunkCalls = 256;

    // The kernel row and an empty history; not on the audio thread.
    void reset(const fx::RateMatch::Tables& t) {
        // a hard check, Release too: another ratio would read the wrong row and taps silently
        if (t.ratio != 2.0 || 2 * t.hd > kMaxTaps) std::abort();
        hd_ = t.hd;
        // Down's row at fraction 0, a[i] + (b[i] - a[i]) x 0, is a[i] but for a -0 tap, which
        // reads +0 there: either product is +-0, which the accumulator absorbs
        for (int i = 0; i < 2 * hd_; ++i) k_[std::size_t(i)] = t.down[std::size_t(i)];
        clear();
    }

    // An empty history, the kernel kept: as after reset(). Allocates nothing.
    void clear() {
        even_ = {};
        odd_ = {};
        base_ = lowestPair(0);   // the samples before the first are zeros
        nIn_ = nY_ = 0;
    }

    // One call's 4 stage samples in.
    void push(const float x[4]) {
        const std::int64_t p = std::int64_t(nIn_ / 2);
        if (p + 2 - base_ > kPairs) {   // full: drop the pairs no pending frame reads
            const std::int64_t lo = lowestPair(nY_);
            const std::size_t keep = std::size_t(p - lo);
            std::memmove(even_.data(), even_.data() + (lo - base_), keep * sizeof(float));
            std::memmove(odd_.data(), odd_.data() + (lo - base_), keep * sizeof(float));
            base_ = lo;
            assert(p + 2 - base_ <= kPairs);
        }
        const std::size_t at = std::size_t(p - base_);
        even_[at] = x[0];
        odd_[at] = x[1];
        even_[at + 1] = x[2];
        odd_[at + 1] = x[3];
        nIn_ += 4;
    }

    // F frames by which the decimator delays its input: the kernel's half width in stage samples.
    double latencyF() const { return double(hd_) / 2.0; }

    // The stage samples still to push before the next `frames` F frames are complete: frame k
    // is complete once 2k + hd < inputs (RateMatch::Down::complete at ratio 2).
    int inputsFor(int frames) const {
        if (frames <= 0) return 0;
        const std::uint64_t need = 2 * (nY_ + std::uint64_t(frames) - 1) + std::uint64_t(hd_) + 1;
        return need > nIn_ ? int(need - nIn_) : 0;
    }

    // The F frames complete and not yet taken.
    int ready() const {
        if (nIn_ <= std::uint64_t(hd_)) return 0;
        return int((nIn_ - std::uint64_t(hd_) - 1) / 2 + 1 - nY_);
    }

    // The next `n` F frames (1 .. 8, complete) into out[0 .. n); out holds 8 words, the lanes
    // past n read samples not yet pushed and mean nothing.
    void take(float out[8], int n) {
        assert(n >= 1 && n <= 8 && inputsFor(n) == 0);
        const float* e = even_.data() + (std::int64_t(nY_) - base_);
        const float* o = odd_.data() + (std::int64_t(nY_) - base_);
        __m256 acc = _mm256_setzero_ps();
        for (int i = 0; i < 2 * hd_; ++i) {
            const int d = 1 + i - hd_;   // frame k + j reads sample 2 (k + j) + d
            const float* x = ((d & 1) != 0 ? o : e) + (d >> 1);
            acc = _mm256_add_ps(acc, _mm256_mul_ps(_mm256_set1_ps(k_[std::size_t(i)]), _mm256_loadu_ps(x)));
        }
        _mm256_storeu_ps(out, acc);
        nY_ += std::uint64_t(n);
    }

private:
    static constexpr int kMaxTaps = 128;
    // pairs held: a chunk's 2 per call, and the hd / 2 + 2 or so its first frame reads before it;
    // reads run up to 8 + hd / 2 past them
    static constexpr int kPairs = 2 * kChunkCalls + 64;

    // the lowest pair frame k reads: sample 2k + 1 - hd
    std::int64_t lowestPair(std::uint64_t k) const { return (std::int64_t(2 * k) + 1 - hd_) >> 1; }

    int hd_ = 1;
    std::array<float, kMaxTaps> k_{};
    std::array<float, kPairs + 64> even_{}, odd_{};   // sample 2p and 2p + 1 at p - base_
    std::int64_t base_ = 0;
    std::uint64_t nIn_ = 0, nY_ = 0;
};

}  // namespace nordvst::synth
