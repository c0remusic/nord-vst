#pragma once
// SPIN: the Mod 2 rotary-style modulation of the Nord Stage 4 (kFx2Type 10 and
// its variation 11), written as direct C++ from the firmware routine 0x123557.
//
// Ported from nd-matrix-1 crates/nord-core/src/fx/fw_spin.rs (PolyForm
// Noncommercial 1.0.0), the same way as the other Mod 2 routines: its
// operations in its order, on plain floats, held to nd-matrix-1's golden
// vectors at 1e-4 (tests/golden/spin_golden.h).
//
// Once per call the routine ramps a rotor speed c[-12] by c[-15] within
// c[-17] .. c[-16], advances the rotor phase by it, and shapes the phase per
// lane (an offset c[-14 + k], a triangle, an odd polynomial, smoothed) into a
// position u: three gains and two delays per lane follow from it. Per block of
// two frames it writes each channel to its half of a short ring (0xC8 words),
// reads three interpolated taps from it, feeds a stereo ring (0x26C words)
// whose echo comes back crossed between the lanes, and splits the sum through
// two one-pole sections before the output gain.
//
// The firmware's scratch words (DM 0xC2861 .. 0xC286C) are written before they
// are read within one call, so they are locals here.

#include "fx/sharc.h"

#include <algorithm>
#include <bit>
#include <cstdint>

namespace nordvst::fx {

// The short ring (L6), the start of its second half, and the stereo ring (L7).
inline constexpr std::uint32_t kSpinRingWords = 0xC8;
inline constexpr std::uint32_t kSpinSecondRing = 0xCA;
inline constexpr std::uint32_t kSpinEchoWords = 0x26C;
// What the routine addresses from each ring's start: the short ring's halves
// and their guard pairs; the stereo ring and the two pairs an echo reads past it.
inline constexpr std::uint32_t kSpinMemoryWords = kSpinSecondRing + kSpinRingWords + 2;
inline constexpr std::uint32_t kSpinEchoMemoryWords = kSpinEchoWords + 4;

// One call on `count` stereo frames, [l0, r0, l1, r1, ...], in place; `c`
// points at c[0] of the context. `phase` is where c[-8] points (the live
// install points it at c[-10]). The ring words are addresses in the context
// (c[-28] / c[-29] the short ring's start and write position, c[29] / c[27]
// the stereo ring's); `ring` holds the word at `ringAddress`. `count` must be
// even.
inline void spin(std::uint32_t* c, const std::uint32_t* phase, std::uint32_t* ring,
                 std::uint32_t ringAddress, float* frames, int count) {
    using namespace sharc;
    constexpr float kNear = std::bit_cast<float>(0x3e960419u);
    c[33] = std::uint32_t(count / 2);   // the block count word the ARM writes

    // ---- once per call: the rotor ----
    const auto speed = std::min(std::int32_t(c[-16]), std::max(std::int32_t(c[-17]), std::int32_t(c[-15] + c[-12])));
    c[-12] = c[-11] = std::uint32_t(speed);
    c[-10] = c[-9] = c[-10] + std::uint32_t(speed);
    const std::uint32_t turn[2] = {phase[0] + c[-14], phase[1] + c[-13]};   // read before the smoothing below
    for (int k = 0; k < 2; ++k) {
        c[-23 + k] = w(smooth(f(c[-23 + k]), f(c[-25 + k])));
        c[-19 + k] = w(smooth(f(c[-19 + k]), f(c[-21 + k])));
    }
    const float c26 = f(c[26]), c32 = f(c[32]), levelFloor = f(c[-18]), top = f(c[-19]);
    const float c23 = f(c[23]), c24 = f(c[24]), c25 = f(c[25]);
    const float c5 = f(c[-5]), c4 = f(c[-4]), c3 = f(c[-3]), c2 = f(c[-2]);
    float nearGain[2], echo[2], level[2];   // per lane, from the position u
    std::int32_t first[2], second[2];       // the delays' whole frames
    float fa[2], fb[2];                     // and their fractions
    for (int k = 0; k < 2; ++k) {
        float x = phaseMagnitude(turn[k]);
        x = (x + x) + c26;
        const float poly = oddPoly(x, c23, c24, c25);
        const float lfo = smooth(f(c[-7 + k]), poly);
        c[-7 + k] = w(lfo);
        const float u = 0.5f * (lfo + 1.0f), u2 = u * u, u4 = u2 * u2;
        nearGain[k] = u * kNear + c32;
        echo[k] = c32 - u * c32;
        level[k] = (levelFloor + (1.0f - levelFloor) * u4) * top;
        // two delays: 2 c[-5] u + c[-4] and 2 c[-3] u + c[-2]
        const float da = (c5 + c5) * u + c4, db = (c3 + c3) * u + c2;
        first[k] = std::int32_t(da);
        second[k] = std::int32_t(db);
        fa[k] = da - float(first[k]);
        fb[k] = db - float(second[k]);
        c[3 + k] = std::uint32_t(second[k]);
        c[7 + 2 * k] = w(fa[k]);
        c[8 + 2 * k] = w(c26 - fa[k]);
        c[11 + 2 * k] = w(fb[k]);
        c[12 + 2 * k] = w(c26 - fb[k]);
    }
    // the third tap: twice the second's centre, less the first
    const auto centre = std::uint32_t(std::int32_t(c3 + c2));
    std::uint32_t third[2];
    for (int k = 0; k < 2; ++k) c[5 + k] = third[k] = centre + centre - std::uint32_t(first[k]);

    // ---- once per block of two frames ----
    const std::uint32_t base = c[-28];
    const Ring word{base, kSpinRingWords, ring, ringAddress};
    const Ring stereo{c[29], kSpinEchoWords, ring, ringAddress};
    const float ra[2] = {c26 - fa[0], c26 - fa[1]}, rb[2] = {c26 - fb[0], c26 - fb[1]};
    // The short ring's taps: delays (left, right) and weights per lane.
    const HalfTap taps[3] = {
        {std::uint32_t(first[0]), std::uint32_t(first[1]), fa[0], ra[0], fa[1], ra[1]},
        {std::uint32_t(second[0]), std::uint32_t(second[1]), fb[0], rb[0], fb[1], rb[1]},
        {third[0], third[1], ra[0], fa[0], ra[1], fa[1]},   // the first's weights, mirrored
    };
    const float dry = f(c[-22]), wet = f(c[-23]), feedback = f(c[-32]), decay = f(c[31]);
    const float in = f(c[15]), cross = f(c[16]), poleX = f(c[17]), poleH = f(c[18]), zeroX = f(c[40]), zeroH = f(c[41]);
    const float gain[2] = {f(c[34]), f(c[35])};
    const std::uint32_t back = c[30];
    // The state carried from block to block, written back after the last.
    std::uint32_t write = c[-29], at = c[27];
    float fed[2][2] = {{f(c[36]), f(c[37])}, {f(c[38]), f(c[39])}};   // into the short ring
    float held[2][2] = {{f(c[-1]), f(c[0])}, {f(c[1]), f(c[2])}};     // the echo, decayed
    float sx[2] = {f(c[19]), f(c[20])}, sh[2] = {f(c[21]), f(c[22])};
    for (int n = 0; n < count; n += 2) {
        float* frame = frames + 2 * n;
        float fr[2][2];   // [frame][lane], the input
        for (int i = 0; i < 2; ++i)
            for (int k = 0; k < 2; ++k) fr[i][k] = frame[2 * i + k];
        // Each channel to its half: the routine stores a pair per frame, right
        // then left, so the word after each frame's is the next one's to overwrite.
        for (int i = 0; i < 2; ++i) {
            write = writeHalves(word, write, kSpinSecondRing, fr[i][0] * c26 + fed[i][0], fr[i][1] * c26 + fed[i][1]);
        }
        word.guardPairs(kSpinSecondRing);
        // y[tap][frame][lane]: the left lane reads the second half, the right the first
        float y[3][2][2];
        for (int t = 0; t < 3; ++t) taps[t].read(word, write, kSpinSecondRing, y[t]);
        float nearSum[2][2], farTap[2][2];
        for (int i = 0; i < 2; ++i) {
            float sum[2];
            for (int k = 0; k < 2; ++k) {
                sum[k] = c32 * (y[1][i][k] + y[0][i][k]);
                nearSum[i][k] = nearGain[k] * sum[k];
                farTap[i][k] = nearGain[k] * y[2][i][k];
            }
            // the feedback into the short ring, crossed between the lanes
            fed[i][0] = sum[1] * feedback;
            fed[i][1] = sum[0] * feedback;
        }
        // the stereo ring: two frames written, two read c[30] words back
        for (int i = 0; i < 2; ++i) {
            stereo[at] = w(held[i][0] + nearSum[i][0]);
            stereo[at + 1] = w(held[i][1] + nearSum[i][1]);
            at = stereo.next(at, 2);
        }
        const std::uint32_t from = stereo.next(at, back);
        float d[2][2];   // the echo, crossed between the lanes
        for (int i = 0; i < 2; ++i) {
            d[i][0] = (f(stereo[from + 2 * i + 1]) * echo[1]) * c26;
            d[i][1] = (f(stereo[from + 2 * i]) * echo[0]) * c26;
            held[i][0] = d[i][0] * decay;
            held[i][1] = d[i][1] * decay;
        }
        // two one-pole sections, c[19 + k] and c[21 + k]
        for (int k = 0; k < 2; ++k) {
            for (int i = 0; i < 2; ++i) {
                const float h = fr[i][k] * dry + (farTap[i][k] + d[i][k]) * wet;
                const float x = (fr[i][k] * dry + (nearSum[i][k] + d[i][k]) * wet) * level[k];
                const float a = in * x, b = h * cross;
                const float yx = sx[k] + a, yh = b + sh[k];
                sx[k] = yx * poleX + a * zeroX;
                sh[k] = yh * poleH + b * zeroH;
                frame[2 * i + k] = (yx + yh) * gain[k];
            }
        }
    }
    c[-30] = c[-29] = write;
    c[27] = c[28] = at;
    for (int i = 0; i < 2; ++i) {
        c[36 + 2 * i] = w(fed[i][0]);
        c[37 + 2 * i] = w(fed[i][1]);
        c[-1 + 2 * i] = w(held[i][0]);
        c[2 * i] = w(held[i][1]);
    }
    for (int k = 0; k < 2; ++k) {
        c[19 + k] = w(sx[k]);
        c[21 + k] = w(sh[k]);
    }
}

} // namespace nordvst::fx