#pragma once
// RM: the Mod 1 ring modulator of the Nord Stage 4 (kFx1Type 4, 5), written as
// direct C++ from the firmware routine 0x1239D0.
//
// Ported from nd-matrix-1 crates/nord-core/src/fx/fw_rm.rs (PolyForm
// Noncommercial 1.0.0, https://github.com/ymatrix1/nd-matrix-1), which runs the
// routine instruction by instruction on an emulated SHARC register pair; this
// keeps the same operations in the same order on plain floats. Its golden
// vectors (tests/golden/rm_golden.h) hold it to 5e-6 of the peak.
//
// Per call: the phase pair advances, two words glide (c[-25], c[-24]) and the
// depth c[-22] is folded to [-1, 0]. Per frame: the carrier is a sine of the
// phase, the right channel's shifted by c[-28], and each sample is multiplied
// by 1 - d (A s + B) + d.

#include "fx/sharc.h"

#include <cassert>
#include <cmath>
#include <cstdint>

namespace nordvst::fx {

// One call on `count` stereo frames, [l0, r0, l1, r1, ...], in place; `c` points
// at c[0] of the context. `timer` is the word pair the pass pointer c[-29]
// addresses: the context's own phase c[-31] in the live install, in which case
// the call also adds its rate. `count` must be even.
inline void rm(std::uint32_t* c, const std::uint32_t* timer, float* frames, int count) {
    using namespace sharc;
    assert(count % 2 == 0);
    c[-16] = std::uint32_t(count / 2);      // the block count word the ARM writes

    // ---- once per call ----
    const std::uint32_t advance = timer == c - 31 ? c[-32] << c[-16] : 0u;
    std::uint32_t phase[2] = {timer[0] + advance, timer[1] + advance};
    const float k = f(c[-17]);
    const float s0 = (f(c[-25]) - f(c[-27])) * k + f(c[-27]);
    const float s1 = (f(c[-24]) - f(c[-26])) * k + f(c[-26]);
    c[-31] = phase[0];
    c[-30] = phase[1];
    float d[2] = {f(c[-22]) + f(c[-23]), f(c[-21]) + f(c[-23])};
    for (float& v : d) v = clip(v > 0.0f ? 0.0f : v, 1.0f);
    c[-25] = w(s0);
    c[-24] = w(s1);
    c[-22] = w(d[0]);
    c[-21] = w(d[1]);

    // ---- once per frame: the carrier and the gain ----
    const float a1 = f(c[-20]), a3 = f(c[-19]), a5 = f(c[-18]);
    const float scale = f(c[-25]), offset = f(c[-24]), depth = f(c[-22]);
    const std::uint32_t half = std::uint32_t(std::int32_t(c[-32]) >> 1);
    const std::uint32_t shift = c[-28];
    std::uint32_t at = phase[0];
    for (int n = 0; n < count; ++n) {
        at += half;
        const std::uint32_t lane[2] = {at, at + shift};
        for (int k2 = 0; k2 < 2; ++k2) {
            float u = float(double(std::int32_t(lane[k2])) * 0x1p-31);
            u = std::abs(u);
            u = u + u;
            u = u + -1.0f;
            const float u2 = u * u, u3 = u * u2, u5 = u2 * u3;
            float s = u * a1;
            s = s + u3 * a3;
            s = s + u5 * a5;
            float g = scale * s;
            g = g + offset;
            g = 1.0f - depth * g;
            g = g + depth;
            frames[2 * n + k2] = g * frames[2 * n + k2];
        }
    }
}

}  // namespace nordvst::fx
