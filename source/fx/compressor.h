#pragma once
// COMP: the gain computer of the Nord Stage 4 layer compressor, written as
// direct C++ from the firmware routine 0x120630.
//
// Ported from nd-matrix-1 crates/nord-core/src/fx/fw_compressor.rs, with the
// context fills of fw_params.rs and the kCmpAmt laws of fw_map.rs (PolyForm
// Noncommercial 1.0.0), keeping the same operations in the same order on plain
// floats. nd-matrix-1 VERIFIED the routine word for word against the SHARC
// oracle (2 100 random scenarios) and holds its port to a 6-block golden
// vector at 1e-6 (measured there 2.1e-7); golden/comp_golden.h is that vector.
//
// One call per block of four stereo frames. Per element (left, right): the
// block peak, linked across the two; a release-smoothed level; its log2 by the
// `e + frac` estimate, scaled; the excess over a threshold, smoothed by an
// attack / release pair; the reduction, scaled and linked; two float bit
// patterns interpolated by that fraction (a piecewise 2^-x); the four frames
// multiplied by makeup times that gain. The layout of the 26 context words is
// the firmware's (VERIFIED), the left threshold word being the right makeup
// word; the roles of the words are EMPIRICAL.

#include "fx/comp_words.h"
#include "fx/sharc.h"

#include <cmath>
#include <cstdint>
#include <iterator>

namespace nordvst::fx {

namespace compressor {

// Context offsets from c[0] (fw_compressor.rs ctx). Pairs are left, right.
inline constexpr int kAttack = -0x20;         // pair: coefficient while the excess rises
inline constexpr int kRelease = -0x1E;        // pair: level release, and the excess's fall
inline constexpr int kMakeupTarget = -0x1C;   // pair: makeup target, threshold target
inline constexpr int kMakeup = -0x1A;         // pair: smoothed makeup (written back)
inline constexpr int kThreshold = -0x19;      // pair: its left word is kMakeup + 1
inline constexpr int kSlope = -0x17;          // pair: reduction per log2 unit over the threshold
inline constexpr int kReductionScale = -0x15;
inline constexpr int kTable1 = -0x14;         // float bit pattern at reduction fraction 1
inline constexpr int kM3 = -0x13, kM4 = -0x12;   // offsets of frames 2 and 3 (4, 6)
inline constexpr int kLevel = -0x11;          // pair: smoothed level (written back)
inline constexpr int kExcess = -0x0F;         // pair: smoothed excess (written back)
inline constexpr int kMantScale = -0x0D;      // -31: log2 = e + frac
inline constexpr int kFixScale = -0x0C;       // 31: a Q31 reduction fraction
inline constexpr int kLogGain = -0x0B;
inline constexpr int kTable0 = -0x0A;         // float bit pattern at reduction fraction 0
inline constexpr int kSmooth = -0x09;         // coefficient of the makeup smoother
inline constexpr int kFirst = -0x20, kWords = int(std::size(comp_words::kNeutral));

// `Rn = Rx * Ry (SSF)`: signed fractional product, the upper 32 bits of 2 a b.
inline std::uint32_t ssf(std::uint32_t a, std::uint32_t b) {
    const std::int64_t p = std::int64_t(std::int32_t(a)) * std::int32_t(b);
    return std::uint32_t(std::int64_t(std::uint64_t(p) << 1) >> 32);
}

// log2 estimate of the level: (e + 1) + MANT * 2^scale, MANT read as a signed
// integer; LOGB of zero is -inf as a word, MANT of zero 0.
inline float log2Estimate(float level, int mantScale) {
    const std::uint32_t bits = sharc::w(level);
    std::int32_t exp1 = std::int32_t(0xFF800000u) + 1, mant = 0;
    if (((bits >> 23) & 0xFF) != 0) {
        exp1 = std::int32_t((bits >> 23) & 0xFF) - 127 + 1;
        mant = std::int32_t(0x80000000u | (bits << 8));
    }
    return float(double(exp1) + double(mant) * std::ldexp(1.0, mantScale));
}

// fw_map.rs: the kCmpAmt laws, v in 0..127. Makeup 1 + 5.72 (v / 127)^2;
// threshold -36 v / 127 in log2 units. VERIFIED words, EMPIRICAL roles.
inline float makeup(float v) {
    const float u = v / 127.0f;
    return 1.0f + 5.72f * u * u;
}
inline float threshold(float v) { return -36.0f * v / 127.0f; }

// kCmpAmt on a context (fw_params.rs set_compressor_amount): the makeup and
// threshold targets; with `settle` the smoothed makeup pair and the right
// threshold word start there too, otherwise the routine glides the makeup pair
// to the targets. The right threshold word c[-0x18] is written by a settle
// only: the ARM's captured kCmpAmt writes are the two targets (fw_map.rs,
// series -27 and -28), and what writes c[-0x18] on the hardware is not known.
inline void setAmount(std::uint32_t* c, int amount, bool settle) {
    const float m = makeup(float(amount)), t = threshold(float(amount));
    c[kMakeupTarget] = sharc::w(m);
    c[kMakeupTarget + 1] = sharc::w(t);
    if (settle) {
        c[kMakeup] = sharc::w(m);
        c[kMakeup + 1] = sharc::w(t);
        c[kThreshold + 1] = sharc::w(t);
    }
}

// The context of kCmpAmt `amount` (0..127), settled, with the firmware's own
// gain-law words (fw_params.rs compressor_for_amount_row). `c` is c[0] of a
// context of sharc::kContextWords words.
inline void build(std::uint32_t* c, int amount) {
    for (int k = 0; k < kWords; ++k) c[kFirst + k] = comp_words::kNeutral[k];
    for (int k = 0; k < 2; ++k) {
        c[kAttack + k] = comp_words::kAttack[k];
        c[kRelease + k] = comp_words::kRelease[k];
        c[kSlope + k] = comp_words::kRowSlope[k];
    }
    c[kReductionScale] = comp_words::kRowReductionScale;
    c[kTable1] = comp_words::kRowTable1;
    c[kLogGain] = comp_words::kRowLogGain;
    c[kSmooth] = comp_words::kRowSmooth;
    setAmount(c, amount, true);
}

} // namespace compressor

// One call on four stereo frames, in place: [l0, r0, l1, r1, l2, r2, l3, r3].
// `c` is c[0] of the context. Frames 2 and 3 sit at M3 and M4, which must be
// even and inside the block (otherwise 4 and 6 are used). Returns the gain of the reduction
// alone, before the makeup: 1 while the level stays under the threshold.
inline float compress(std::uint32_t* c, float* block) {
    using namespace compressor;
    const auto v = [c](int offset) { return sharc::value(c[offset]); };
    const auto ok = [](std::int32_t m) { return m >= 0 && m <= 6 && m % 2 == 0; };
    const std::int32_t m3 = std::int32_t(c[kM3]), m4 = std::int32_t(c[kM4]);
    const int offs[4] = {0, 2, ok(m3) ? int(m3) : 4, ok(m4) ? int(m4) : 6};
    float frames[4][2];
    for (int k = 0; k < 4; ++k) {
        frames[k][0] = block[offs[k]];
        frames[k][1] = block[offs[k] + 1];
    }
    float peak[2];
    for (int ch = 0; ch < 2; ++ch) {
        peak[ch] = 0.0f;
        for (const auto& fr : frames) peak[ch] = std::fmax(peak[ch], std::fabs(sharc::value(sharc::w(fr[ch]))));
    }
    const float linked = std::fmax(peak[0], peak[1]);
    float level[2], makeupNow[2];
    const float k = v(kSmooth);
    for (int ch = 0; ch < 2; ++ch) {
        const float lvl = v(kLevel + ch), rel = v(kRelease + ch);
        const float keep = lvl - lvl * rel;
        level[ch] = std::fmax(linked, linked * rel + keep);
        makeupNow[ch] = sharc::smooth(v(kMakeup + ch), v(kMakeupTarget + ch), k);
    }
    for (int ch = 0; ch < 2; ++ch) {
        c[kLevel + ch] = sharc::w(level[ch]);
        c[kMakeup + ch] = sharc::w(makeupNow[ch]);
    }
    // the threshold is read after the makeup store: its left word is the right makeup word
    const int ms = std::int32_t(c[kMantScale]);
    const float lg = v(kLogGain);
    float excess[2], red[2];
    for (int ch = 0; ch < 2; ++ch) {
        const float thr = v(kThreshold + ch), exIn = v(kExcess + ch);
        const float scaled = log2Estimate(level[ch], ms) * lg;
        const float over = std::fmax(scaled, thr) - thr;
        const float coef = over > exIn ? v(kAttack + ch) : v(kRelease + ch);
        excess[ch] = over * coef + (exIn - exIn * coef);
        red[ch] = excess[ch] * v(kSlope + ch);
    }
    const float linkedRed = std::fmax(red[0], red[1]) * v(kReductionScale);
    const std::uint32_t frac = sharc::fixBy(linkedRed, std::int32_t(c[kFixScale]));
    for (int ch = 0; ch < 2; ++ch) c[kExcess + ch] = sharc::w(excess[ch]);
    const std::uint32_t t0 = c[kTable0], t1 = c[kTable1];
    const std::uint32_t gword = t0 - ssf(t0, frac) + ssf(t1, frac);
    // both elements use the left makeup word (loaded through I1, broadcast)
    const float reduction = sharc::value(gword);
    const float gain = v(kMakeup) * reduction;
    for (int f = 0; f < 4; ++f)
        for (int ch = 0; ch < 2; ++ch) block[offs[f] + ch] = frames[f][ch] * gain;
    return reduction;
}

} // namespace nordvst::fx
