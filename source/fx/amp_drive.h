#pragma once
// AMP drive: the drive and voicing stage of the Nord Stage 4 amp simulation,
// written as direct C++ from the firmware routine 0x1228CF.
//
// Ported from nd-matrix-1 crates/nord-core/src/fx/fw_amp_drive.rs and
// fw_amp_types.rs (PolyForm Noncommercial 1.0.0), keeping the same operations
// in the same order on plain floats. Its golden vectors (tests/golden/
// amp_golden.h) hold it to 3e-5 per word on synthetic tables and to 1e-3 of
// the peak with the real context and tables.
//
// Per call: the drive word c[-0x20] (kAmpDrive / 127) is smoothed, and indexes
// the gain tables A and B. Per block of two frames and channel: a transposed
// direct form II section, a differentiating high-pass of its output scaled by
// G1, a table waveshaper of that mixed with the section output, a second
// section and a second high-pass. The words' roles are EMPIRICAL there.

#include "fx/amp_tables.h"
#include "fx/sharc.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iterator>

namespace nordvst::fx {

namespace amp_drive {

// The three tables the routine reads, as float words: `a` and `b` indexed by
// the phase's top byte, `c` by a signed 10-bit field around `cCenter`.
struct Tables {
    const std::uint32_t* a;
    std::size_t aSize;
    const std::uint32_t* b;
    std::size_t bSize;
    const std::uint32_t* c;
    std::size_t cSize;
    std::size_t cCenter;
};

inline constexpr Tables kFirmware = {
    amp_tables::kDriveA, std::size(amp_tables::kDriveA),
    amp_tables::kDriveB, std::size(amp_tables::kDriveB),
    amp_tables::kDriveC, std::size(amp_tables::kDriveC),
    std::size_t(amp_tables::kDriveCCenter),
};

// Context offsets from c[0] (fw_amp_drive.rs ctx).
inline constexpr int kPhaseTarget = -0x20;   // and its smoothed state at + 1
inline constexpr int kFixScale = -2;
inline constexpr int kG1Scale = -0xD, kG2Slope = -0xC, kG2Offset = -0xB;
inline constexpr int kMixBound = 0, kShaperBound = 1;
inline constexpr int kHp[2] = {-0x13, -0x12};
inline constexpr int kSection1[5] = {7, 8, 9, 0xA, 0xB};
inline constexpr int kSection2[5] = {0x10, 0x11, 0x12, 0x13, 0x14};

// The words a float context word reads as: a zero exponent field is zero.

// Table entry at signed `index`, zero outside the table.
inline float at(const std::uint32_t* table, std::size_t size, std::int64_t index) {
    return index >= 0 && std::uint64_t(index) < size ? sharc::f(table[index]) : 0.0f;
}

inline float lerp(const std::uint32_t* table, std::size_t size, std::int64_t index, float frac) {
    const float lo = at(table, size, index);
    return lo + frac * (at(table, size, index + 1) - lo);
}

// y = b0 x + z1; z1' = b1 x + z2 - a1 y; z2' = b2 x - a2 y.
inline float tdf2(float x, float z[2], const float k[5]) {
    const float y = x * k[0] + z[0];
    z[0] = k[1] * x + z[1] - k[3] * y;
    z[1] = k[2] * x - k[4] * y;
    return y;
}

// The context of amp type `kind` (kAmpTypeNew 1..6) at kAmpDrive `drive`
// (0..127), its smoothed drive settled: fw_amp_types.rs context_words.
// `c` is c[0] of a zeroed context of sharc::kContextWords words.
inline void build(std::uint32_t* c, int kind, int drive) {
    for (const auto& s : amp_tables::kStaticWords) c[s.offset] = s.word;
    const std::uint32_t target = sharc::w(float(drive) / 127.0f);
    c[kPhaseTarget] = target;
    // at 127 the glide stops under 1.0 (VERIFIED, tools/ndm1_amp_tube_oracle.py, from 0 and from
    // 126); at 1.0 itself FIX would overflow to all ones, past the tables, and the stage go silent
    c[kPhaseTarget + 1] = std::min(target, 0x3f7fff94u);
    const std::uint32_t* t = amp_tables::kTypeWords[kind - 1];
    c[kG1Scale] = t[0];
    c[kG2Slope] = t[1];
    c[kG2Offset] = t[2];
    for (int k = 0; k < 5; ++k) {
        c[kSection1[k]] = t[3 + k];
        c[kSection2[k]] = t[8 + k];
    }
}

// kAmpDrive moves the target only (fw_params.rs set_amp_drive); the routine glides.
inline void setDrive(std::uint32_t* c, int drive) { c[kPhaseTarget] = sharc::w(float(drive) / 127.0f); }

} // namespace amp_drive

// One call on `count` stereo frames (a multiple of 2), in place:
// [l0, r0, l1, r1, ...]. `c` is c[0] of the context.
inline void ampDrive(std::uint32_t* c, const amp_drive::Tables& t, float* frames, int count) {
    using namespace amp_drive;
    const float phase = sharc::value(c[kPhaseTarget]) + sharc::f(amp_tables::kDriveSmooth) *
                                                   (sharc::value(c[kPhaseTarget + 1]) - sharc::value(c[kPhaseTarget]));
    c[kPhaseTarget + 1] = c[kPhaseTarget + 2] = sharc::w(phase);
    const int shift = std::int32_t(c[kFixScale]);
    const std::uint32_t word = sharc::fixBy(phase, shift);
    const std::int64_t index = std::int64_t(word >> 24);
    const float frac = float(word & 0xFFFFFFu) / 16777216.0f;
    const float g1 = lerp(t.a, t.aSize, index, frac) * sharc::value(c[kG1Scale]);
    const float g2 = lerp(t.b, t.bSize, index, frac) * (phase * sharc::value(c[kG2Slope]) + sharc::value(c[kG2Offset]));
    const float bound = sharc::value(c[kMixBound]);
    const float mix = sharc::clip(phase * 20.0f, bound);
    c[-0xA] = c[-0x9] = sharc::w(g1);
    c[-0x8] = c[-0x7] = sharc::w(g2);
    c[-0x1D] = c[-0x1C] = sharc::w(mix);
    c[-0x1B] = c[-0x1A] = sharc::w(bound - mix);
    const float p = sharc::value(c[kHp[0]]), q = sharc::value(c[kHp[1]]);
    const float shaperBound = sharc::value(c[kShaperBound]);
    float s1[5], s2[5];
    for (int k = 0; k < 5; ++k) {
        s1[k] = sharc::value(c[kSection1[k]]);
        s2[k] = sharc::value(c[kSection2[k]]);
    }
    for (int ch = 0; ch < 2; ++ch) {
        float z1[2] = {sharc::value(c[3 + ch]), sharc::value(c[5 + ch])};
        float z2[2] = {sharc::value(c[0xC + ch]), sharc::value(c[0xE + ch])};
        float aPrev = sharc::value(c[-0x11 + ch]), ePrev = sharc::value(c[-0xF + ch]);
        float vPrev = sharc::value(c[-6 + ch]), e2Prev = sharc::value(c[-4 + ch]);
        for (int b = 0; b + 2 <= count; b += 2) {
            float* block = frames + 2 * b;
            for (int fr = 0; fr < 2; ++fr) {
                const int slot = 2 * fr + ch;
                const float y = tdf2(block[slot], z1, s1);
                c[-0x19 + 2 * fr + ch] = sharc::w(y);
                const float aNow = y * g1;
                const float e = p * (aNow - aPrev) - q * ePrev;
                aPrev = aNow;
                ePrev = e;
                const std::uint32_t wd = sharc::fixBy(sharc::clip(e, shaperBound), shift);
                const float shaped = lerp(t.c, t.cSize, std::int64_t(t.cCenter) + (std::int32_t(wd) >> 22),
                                          float(wd & 0x3FFFFFu) / 4194304.0f);
                const float z = shaped * g2 * mix + y * (bound - mix);
                const float v = 2.0f * tdf2(z, z2, s2);
                const float e2 = p * (v - vPrev) - q * e2Prev;
                vPrev = v;
                e2Prev = e2;
                block[slot] = e2;
            }
        }
        c[-0x11 + ch] = sharc::w(aPrev);
        c[-0xF + ch] = sharc::w(ePrev);
        c[-6 + ch] = sharc::w(vPrev);
        c[-4 + ch] = sharc::w(e2Prev);
        c[3 + ch] = sharc::w(z1[0]);
        c[5 + ch] = sharc::w(z1[1]);
        c[0xC + ch] = sharc::w(z2[0]);
        c[0xE + ch] = sharc::w(z2[1]);
    }
}

} // namespace nordvst::fx
