#pragma once
// CHOR: the Mod 2 chorus of the Nord Stage 4, kFx2Type 4 (soft, routine
// 0x122E24) and 5 (the variation, 0x122F77), written as direct C++ with the
// laws of nd-matrix-1's stage.
//
// Ported from nd-matrix-1 crates/nord-core/src/fx/fw_chorus4.rs,
// fw_chorus5.rs and fw_mod2.rs (PolyForm Noncommercial 1.0.0), the same way as
// the other Mod 2 routines: their operations in their order, on plain floats,
// held to nd-matrix-1's golden vectors (tests/golden/ch4_golden.h, ch5_golden.h)
// at its own tolerances.
//
// Both write each channel to its half of a ring (0x200 words, guard pairs as
// ENS's) once per frame. Soft reads two interpolated taps per lane, mixes them
// (c[-1], c[0]) with feedback (c[4]) and adds the dry signal times c[2]. The
// variation reads one, and sends it and the dry signal through four first-order
// sections, as VIBE does (sharc::section), adding the dry signal times c[-5].
//
// The laws (nd-matrix-1's closed forms, VERIFIED at the captured values,
// EMPIRICAL between): delays in DSP frames rescaled by fs / F and held to 250
// frames of the ring, the phase increment by F / fs. The image row and type
// words are the synth unit's, piano kind (ASSUMED there for every layer).

#include "fx/mod2_tables.h"
#include "fx/sharc.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>

namespace nordvst::fx {

inline constexpr std::uint32_t kChorusRingWords = 0x200;
inline constexpr std::uint32_t kChorusSecondRing = 0x202;

namespace chorus_detail {

using sharc::f;
using sharc::w;

// A delay of `frames` DSP frames at the host rate, within the ring.
inline float delay(float frames, double hostFrames) {
    return float(std::min(double(frames) * hostFrames, 250.0));
}

// Whole frames (as the negative step the routine uses) and interpolation
// weights (frac, one - frac) of a delay.
inline void split(std::uint32_t* c, int step, int weights, float d, float one) {
    const auto whole = std::int32_t(d);
    const float frac = d - float(whole);
    c[step] = std::uint32_t(-whole);
    c[weights] = w(frac);
    c[weights + 1] = w(one - frac);
}

inline sharc::HalfTap tap(const std::uint32_t* c, int step, int weights) {
    return {c[step], c[step + 1], f(c[weights]), f(c[weights + 1]), f(c[weights + 2]), f(c[weights + 3])};
}

constexpr float kMixSlope = 0.011133859f;
constexpr float kMixMax = std::bit_cast<float>(0x3F34FDF4u);

} // namespace chorus_detail

// The image row and the type words (fw_mod2.rs base_words), at the host rate.
inline void chorusBase(std::uint32_t* c, bool variation, double phaseScale) {
    using namespace chorus_detail;
    const double ds = 1.0 / phaseScale;
    c[-0x16] = mod2_tables::kContextAddress - 0x18;   // the phase pointer, at c[-24]
    if (!variation) {
        c[-9] = c[-7] = mod2_tables::kRingAddress;
        c[-0x1F] = w(delay(35.0f, ds));
        c[-0x19] = w(delay(62.0f, ds));
        c[0xC] = 0x3FC90069;   // sine polynomial
        c[0xD] = 0xBF245655;
        c[0xE] = 0x3D92AA8A;
        c[0xF] = w(1.0f);
        c[0x10] = w(-1.0f);
        c[0x11] = w(0.5f);
        c[0xA] = 1;
        c[0x14] = w(sharc::kSmoothing);
        return;
    }
    c[-0xF] = c[-0xD] = mod2_tables::kRingAddress;
    c[-9] = c[-8] = w(1.0f);
    c[3] = w(1.0f);
    c[4] = w(-1.0f);
    c[5] = w(0.5f);
    c[6] = w(sharc::kSmoothing);
    constexpr std::uint32_t kPiano[][2] = {{7, 0x3F7A8EEC},  {8, 0x3DB09D72},  {9, 0x3F751DD9},  {10, 0xBF53D8A3},
                                           {15, 0x3F69EC52}, {16, 0x3F53D8A3}, {19, 0x3CAE2280}, {20, 0xBF751DD9}};
    for (const auto& [o, word] : kPiano) c[o] = word;
}

// kFx2Rate and kFx2Amt (fw_mod2.rs set_params), 0 .. 127.
inline void chorusLaws(std::uint32_t* c, bool variation, int rate, int amount, double phaseScale) {
    using namespace chorus_detail;
    const double ds = 1.0 / phaseScale;
    const float vf = float(amount), rf = float(rate);
    auto scaled = [phaseScale](double word) { return std::uint32_t(std::round(word * phaseScale)); };
    if (!variation) {
        c[-0x20] = scaled(double(12800 + 4096 * rate));
        const float ramp = std::clamp((vf - 63.5f) / 63.5f, 0.0f, 1.0f);
        c[-0x1E] = w(delay(117.0f + 39.0f * ramp, ds));
        c[-0x1D] = w(delay(171.0f + 9.0f * ramp, ds));
        c[-3] = w(std::min(vf * kMixSlope, kMixMax));
        c[-2] = w(std::clamp((vf - kMixMax / kMixSlope) * kMixSlope, 0.0f, kMixMax));
        c[1] = w(1.0f - 0.0023070865f * vf);
        return;
    }
    const double r = rate;
    c[-0x1D] = scaled(98956.9138 - 0.0183641058 * r + 92.0303501 * r * r);
    const float hi = std::bit_cast<float>(0x3F7FF2E5u), lo = std::bit_cast<float>(0x3F7F3B64u);
    c[-0x1E] = w(hi + (lo - hi) * rf / 127.0f);
    c[-0x1C] = w(delay(113.0f - 0.8503937f * vf + 0.04724409f * rf + 0.003348007f * vf * rf, ds));
    c[-0x1B] = w(delay(24.0f + 1.7007874f * vf - 0.09448819f * rf - 0.0066960135f * vf * rf, ds));
}

// A program load: every smoother starts at its target (fw_mod2.rs settle).
inline void chorusSettle(std::uint32_t* c, bool variation) {
    constexpr int kSoft[][2] = {{-0x1B, -0x1E}, {-0x1A, -0x1D}, {-1, -3}, {0, -2}, {2, 1}, {3, 1}};
    constexpr int kVariation[][2] = {{-0x1A, -0x1C}, {-0x19, -0x1B}, {-5, -6}, {-4, -6}};
    if (variation)
        for (const auto& [to, from] : kVariation) c[to] = c[from];
    else
        for (const auto& [to, from] : kSoft) c[to] = c[from];
}

// One call of the soft routine on `count` stereo frames, in place; `c` points
// at c[0], `phase` where c[-22] points (c[-24] in the live install). The ring
// starts at c[-9], its write position is c[-7]; `ring` holds the word at
// `ringAddress`. `count` must be even.
inline void chorusSoft(std::uint32_t* c, const std::uint32_t* phase, std::uint32_t* ring,
                       std::uint32_t ringAddress, float* frames, int count) {
    using namespace sharc;
    using namespace chorus_detail;
    c[9] = std::uint32_t(count / 2);   // the block count word the ARM writes

    // ---- once per call ----
    const float k = f(c[0x14]);
    c[-24] = c[-23] = c[-24] + c[-32];
    const float x[2] = {phaseMagnitude(phase[0] + c[18]), phaseMagnitude(phase[1] + c[19])};
    for (int j = 0; j < 2; ++j) {
        c[-1 + j] = w(smooth(f(c[-1 + j]), f(c[-3 + j]), k));    // the tap mixes
        c[2 + j] = w(smooth(f(c[2 + j]), f(c[1]), k));           // the dry gain
        c[-27 + j] = w(smooth(f(c[-27 + j]), f(c[-30 + j]), k)); // the depths
    }
    const float one = f(c[15]);
    float m[2];   // the modulation per lane: the phase, or its sine (c[11])
    for (int j = 0; j < 2; ++j) {
        if (c[11] == 0) {
            m[j] = x[j];
            continue;
        }
        const float t = (x[j] + x[j]) + f(c[16]);
        m[j] = (oddPoly(t, f(c[12]), f(c[13]), f(c[14])) + one) * f(c[17]);
    }
    // tap 1 at m0 and 1 - m0; tap 2 the same, or at m1 and 1 - m1 (c[10])
    const float first[2] = {m[0], one - m[0]};
    const float m2 = c[10] == 0 ? m[0] : m[1];
    const float second[2] = {m2, one - m2};
    for (int j = 0; j < 2; ++j) {
        split(c, -21 + j, -19 + 2 * j, first[j] * f(c[-27]) + f(c[-31]), one);
        split(c, -15 + j, -13 + 2 * j, second[j] * f(c[-26]) + f(c[-25]), one);
    }

    // ---- once per block of two frames ----
    const Ring word{c[-9], kChorusRingWords, ring, ringAddress};
    const HalfTap taps[2] = {tap(c, -21, -19), tap(c, -15, -13)};
    const float mix[2] = {f(c[-1]), f(c[0])}, dry = f(c[2]), feedback = f(c[4]);
    float fed[2][2] = {{f(c[5]), f(c[6])}, {f(c[7]), f(c[8])}};
    std::uint32_t at = c[-7];
    for (int n = 0; n < count; n += 2) {
        float* frame = frames + 2 * n;
        for (int i = 0; i < 2; ++i)
            at = writeHalves(word, at, kChorusSecondRing, frame[2 * i] + fed[i][0], frame[2 * i + 1] + fed[i][1]);
        word.guardPairs(kChorusSecondRing);
        float y[2][2][2];
        for (int t = 0; t < 2; ++t) taps[t].read(word, at, kChorusSecondRing, y[t]);
        for (int i = 0; i < 2; ++i)
            for (int j = 0; j < 2; ++j) {
                const float wet = y[1][i][j] * mix[1] + y[0][i][j] * mix[0];
                fed[i][j] = wet * feedback;
                frame[2 * i + j] = wet + frame[2 * i + j] * dry;
            }
    }
    c[-7] = c[-6] = at;
    for (int i = 0; i < 2; ++i)
        for (int j = 0; j < 2; ++j) c[5 + 2 * i + j] = w(fed[i][j]);
}

// One call of the variation on `count` stereo frames, in place; `phase` where
// c[-22] points (c[-24]). The ring starts at c[-15], its write position is
// c[-13]. `count` must be even.
inline void chorusVariation(std::uint32_t* c, const std::uint32_t* phase, std::uint32_t* ring,
                            std::uint32_t ringAddress, float* frames, int count) {
    using namespace sharc;
    using namespace chorus_detail;
    c[2] = std::uint32_t(count / 2);   // the block count word the ARM writes

    // ---- once per call ----
    const float k = f(c[6]);
    c[-24] = c[-23] = c[-24] + c[-29];
    const float x[2] = {phaseMagnitude(phase[0]), phaseMagnitude(phase[1])};
    const float g8 = f(c[-8]);
    c[-8] = w(smooth(g8, f(c[-9]), k));
    c[-7] = w(smooth(f(c[-7]), g8, k));
    const float centre = f(c[-6]);
    for (int j = 0; j < 2; ++j) {
        c[-5 + j] = w(smooth(f(c[-5 + j]), centre, k));
        c[-26 + j] = w(smooth(f(c[-26 + j]), f(c[-28 + j]), k));
    }
    const float one = f(c[3]), glide = f(c[-30]);
    for (int j = 0; j < 2; ++j) {
        const float s = x[j] + (f(c[-32 + j]) - x[j]) * glide;   // the phase, smoothed
        c[-32 + j] = w(s);
        split(c, -21 + j, -19 + 2 * j, s * f(c[-25]) + f(c[-26]), one);
    }

    // ---- once per block of two frames ----
    const Ring word{c[-15], kChorusRingWords, ring, ringAddress};
    const HalfTap tap1 = tap(c, -21, -19);
    const float level = f(c[-8]), side[2] = {f(c[3]), f(c[4])}, dry = f(c[-5]);
    const float in = f(c[7]), poleA = f(c[9]), inB = f(c[8]), poleB = f(c[10]);
    const float dryIn = f(c[19]), poleC = f(c[20]), dryInD = f(c[15]), poleD = f(c[16]);
    float sa[2] = {f(c[11]), f(c[12])}, sb[2] = {f(c[13]), f(c[14])};
    float sc[2] = {f(c[21]), f(c[22])}, sd[2] = {f(c[17]), f(c[18])};
    std::uint32_t at = c[-13];
    for (int n = 0; n < count; n += 2) {
        float* frame = frames + 2 * n;
        for (int i = 0; i < 2; ++i) at = writeHalves(word, at, kChorusSecondRing, frame[2 * i], frame[2 * i + 1]);
        word.guardPairs(kChorusSecondRing);
        float y[2][2];
        tap1.read(word, at, kChorusSecondRing, y);
        for (int j = 0; j < 2; ++j)
            for (int i = 0; i < 2; ++i) {
                const float x0 = frame[2 * i + j];
                const float v = section<true>(sb[j], inB, section<false>(sa[j], in, (y[i][j] * level) * side[j], poleA), poleB);
                const float zc = section<true>(sc[j], dryIn, x0, poleC);
                const float zd = section<false>(sd[j], dryInD, x0, poleD);
                frame[2 * i + j] = (v + (zd + zc)) + x0 * dry;
            }
    }
    c[-13] = c[-12] = at;
    for (int j = 0; j < 2; ++j) {
        c[11 + j] = w(sa[j]);
        c[13 + j] = w(sb[j]);
        c[21 + j] = w(sc[j]);
        c[17 + j] = w(sd[j]);
    }
}

} // namespace nordvst::fx