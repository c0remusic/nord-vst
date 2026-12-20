#pragma once
// ENS: the Mod 2 ensemble of the Nord Stage 4 (kFx2Type 8 and its variation
// 9), written as direct C++ from the firmware routine 0x123A7B.
//
// Ported from nd-matrix-1 crates/nord-core/src/fx/fw_ens.rs (PolyForm
// Noncommercial 1.0.0), the same way as the other Mod 2 routines: its
// operations in its order, on plain floats, held to nd-matrix-1's golden
// vectors at 1e-4 (tests/golden/ens_golden.h).
//
// Once per call the routine advances a phase pair (the row puts the right 60
// degrees on), reads an LFO value for each and a third, c[-4] on from the left
// (300 degrees in the row), from a 1024-point table, smooths its depths and its
// gain, and turns them into three delays per lane. Per block of two frames it
// writes each channel to its own ring, two frames to a pair of words, and sums
// three taps per lane, each interpolated between two frames. The output is the
// taps alone, times the gain: the ensemble is all wet.
//
// Facts of the firmware kept as they are: every LFO value is interpolated with
// the right phase's fraction (the row's phases share it, so only the golden
// vectors see this), and in the variation (c[16] = 0) both lanes of a tap take
// the left lane's delay.

#include "fx/sharc.h"

#include <cstdint>

namespace nordvst::fx {

// The two rings (L6 = 0x200 words each, the second 0x202 words on) and the
// guard pair after each: what the routine addresses from c[-32] on.
inline constexpr std::uint32_t kEnsRingWords = 0x200;
inline constexpr std::uint32_t kEnsSecondRing = 0x202;
inline constexpr std::uint32_t kEnsMemoryWords = kEnsSecondRing + kEnsRingWords + 2;

namespace ens_detail {

// A delay word pair: the whole frames, and the interpolation weights.
inline void delay(std::uint32_t* c, int at, int weights, float v, float one) {
    using namespace sharc;
    const auto whole = std::int32_t(v);
    const float e = float(whole) - v;
    c[at] = std::uint32_t(whole);
    c[weights] = w(e);
    c[weights + 1] = w(one - e);
}

} // namespace ens_detail

// One call on `count` stereo frames, [l0, r0, l1, r1, ...], in place; `c`
// points at c[0] of the context. `phase` is where c[-5] points (the live
// install points it at c[-8]); `table` is the 1025-word LFO table. The ring
// words are addresses in the context (c[-32] the start, c[-30] the write
// position); `ring` holds the word at `ringAddress`. `count` must be even.
inline void ens(std::uint32_t* c, const std::uint32_t* phase, const std::uint32_t* table,
                std::uint32_t* ring, std::uint32_t ringAddress, float* frames, int count) {
    using namespace sharc;
    using ens_detail::delay;
    c[17] = std::uint32_t(count / 2);   // the block count word the ARM writes

    // ---- once per call ----
    c[-8] += c[-6];
    c[-7] += c[-6];
    const std::uint32_t p0 = phase[0], p1 = phase[1], q0 = p0 + c[-4];
    const float frac = phaseMagnitude((p1 & 0x3FFFFFu) << 9);
    const float one = f(c[14]), rest = one - frac, c15 = f(c[15]);
    auto lfo = [&](std::uint32_t p) { return f(table[p >> 22]) * rest + f(table[(p >> 22) + 1]) * frac; };
    auto smooth = [c15](std::uint32_t from, std::uint32_t to) { return f(from) * c15 + (f(to) - f(to) * c15); };
    const bool stereo = c[16] != 0;

    // Three taps: depth smoothed towards its target, a centre, an LFO; their
    // words sit at c[o .. o + 5], o = -26 + 6 t.
    constexpr int kDepth[3] = {-2, -1, 0}, kCentre[3] = {6, 7, 10};
    const float lfos[3] = {lfo(p0), lfo(p1), lfo(q0)};
    const float s1 = smooth(c[1], c[5]);   // smoothed with the third's, used by none
    for (int t = 0; t < 3; ++t) {
        const float s = smooth(c[kDepth[t]], c[kDepth[t] + 4]);
        c[kDepth[t]] = w(s);
        const float a = f(c[kCentre[t]]) * s + -2.0f, b = lfos[t] * s;
        const int o = -26 + 6 * t;
        delay(c, o, o + 2, a + b, one);
        delay(c, o + 1, o + 4, stereo ? a - b : a + b, one);
    }
    c[1] = w(s1);
    // the gain, c[12 + k] smoothed towards c[-3]
    float gain[2];
    for (int k = 0; k < 2; ++k) {
        gain[k] = smooth(c[12 + k], c[-3]);
        c[12 + k] = w(gain[k]);
    }

    // ---- once per block of two frames ----
    const std::uint32_t base = c[-32];
    const Ring word{base, kEnsRingWords, ring, ringAddress};
    HalfTap taps[3];
    for (int t = 0; t < 3; ++t) {
        const std::uint32_t* d = c - 26 + 6 * t;
        taps[t] = {d[0], d[1], f(d[2]), f(d[3]), f(d[4]), f(d[5])};
    }
    std::uint32_t write = c[-30];
    for (int n = 0; n < count; n += 2) {
        float* frame = frames + 2 * n;
        word[write + kEnsSecondRing] = w(frame[0]);
        word[write + kEnsSecondRing + 1] = w(frame[2]);
        word[write] = w(frame[1]);
        word[write + 1] = w(frame[3]);
        write = word.next(write, 2);
        word.guardPairs(kEnsSecondRing);
        float sum[2][2];   // [frame][lane]
        for (int t = 0; t < 3; ++t) {
            float y[2][2];
            taps[t].read(word, write, kEnsSecondRing, y);
            for (int i = 0; i < 2; ++i)
                for (int k = 0; k < 2; ++k) sum[i][k] = t ? sum[i][k] + y[i][k] : y[i][k];
        }
        for (int i = 0; i < 2; ++i)
            for (int k = 0; k < 2; ++k) frame[2 * i + k] = sum[i][k] * gain[k];
    }
    c[-30] = c[-29] = write;
}

} // namespace nordvst::fx