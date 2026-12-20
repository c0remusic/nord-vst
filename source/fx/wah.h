#pragma once
// WAH: the Mod 1 LFO wah of the Nord Stage 4 (kFx1Type 8, 9),
// written as direct C++ from the firmware routine 0x123DD2.
//
// Ported from nd-matrix-1 crates/nord-core/src/fx/fw_wah.rs (PolyForm
// Noncommercial 1.0.0, https://github.com/ymatrix1/nd-matrix-1), which runs the
// routine instruction by instruction on an emulated SHARC register pair; this
// keeps the same operations in the same order on plain floats. Its golden
// vectors (tests/golden/wah_golden.h) hold it to 5e-6 of the peak.
//
// Per call: an LFO (or, with c[3] = 0, the fixed position c[-16]) is squared,
// smoothed into the sweep f, and f sets three coefficients of a resonant
// state-variable section: G (damping), Q (frequency) and M (output). Per
// frame: the section (wahSection) runs on 2x, and the output mixes 2 M s with the dry by
// the smoothed mix c[1].

#include "fx/sharc.h"

#include <cassert>
#include <cmath>
#include <cstdint>

namespace nordvst::fx {

// The resonant section WAH and A-WAH share, once per block of two frames and
// lane: it runs on 2x with its states at c[s1 + k] and c[s2 + k], and the
// output mixes 2 M s with the dry by `wet`. G, Q and M are per lane.
inline void wahSection(std::uint32_t* c, int s1At, int s2At, const float* G, const float* Q,
                       const float* M, float wet, float* frames, int count) {
    using namespace sharc;
    for (int n = 0; n < count; n += 2) {
        float* x = frames + 2 * n;
        for (int k = 0; k < 2; ++k) {
            const float in[2] = {x[k], x[2 + k]};
            float s1 = f(c[s1At + k]);
            float out[2];
            for (int t = 0; t < 2; ++t) {
                const float twice = in[t] + in[t];
                float r5 = Q[k] * s1;
                r5 = r5 + r5;
                const float s2 = f(c[s2At + k]) + r5;
                float r3 = twice - s2;
                float r11 = G[k] * s1;
                r11 = r11 + r11;
                r3 = r3 - r11;
                c[s2At + k] = w(s2);
                r11 = r3 * Q[k];
                r11 = r11 + r11;
                s1 = s1 + r11;
                float a = s1 * M[k];
                a = a + a;
                out[t] = (a - wet * in[t]) + a * wet;
            }
            c[s1At + k] = w(s1);
            x[k] = out[0];
            x[2 + k] = out[1];
        }
    }
}

// One call on `count` stereo frames, [l0, r0, l1, r1, ...], in place; `c` points
// at c[0] of the context. `timer` is the word pair the pass pointer c[-29]
// addresses. `count` must be even.
inline void wah(std::uint32_t* c, const std::uint32_t* timer, float* frames, int count) {
    using namespace sharc;
    assert(count % 2 == 0);
    c[7] = std::uint32_t(count / 2);       // the block count word the ARM writes

    // ---- once per call ----
    const std::uint32_t phase[2] = {timer[0] + c[-32], timer[1] + c[-32]};
    const std::uint32_t at[2] = {phase[0] * c[-28] + c[4], phase[1] * c[-28] + c[5]};
    c[-31] = phase[0];
    c[-30] = phase[1];
    const float a1 = f(c[-27]), a3 = f(c[-26]), a5 = f(c[-25]);
    const bool lfo = c[3] != 0;
    const float c0 = f(c[0]), kIn = f(c[-8]), kState = f(c[-7]);
    float G[2], Q[2], M[2], mix[2];
    for (int k = 0; k < 2; ++k) {
        float u = float(double(std::int32_t(at[k])) * 0x1p-31);
        u = std::abs(u);
        u = u + u;
        u = u + -1.0f;
        const float u2 = u * u, u3 = u * u2, u5 = u2 * u3;
        float s = u * a1 + u3 * a3;
        s = s + u5 * a5;
        s = s + 1.0f;
        s = s * 0.5f;
        const float position = lfo ? s : f(c[-16]);
        float sweep = (position * position) * kIn + f(c[-15 + k]) * kState;
        sweep = clip(sweep, 1.0f);
        c[-15 + k] = w(sweep);
        G[k] = f(c[-6]) + sweep * f(c[-11]);
        Q[k] = f(c[-5]) + sweep * f(c[-10]);
        M[k] = f(c[-4]) + sweep * f(c[-9]);
        mix[k] = c0 * kIn + f(c[1 + k]) * kState;
    }
    c[1] = w(mix[0]);
    c[2] = w(mix[1]);

    wahSection(c, -24, -22, G, Q, M, f(c[1]), frames, count);
}

}  // namespace nordvst::fx
