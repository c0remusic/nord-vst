#pragma once
// TREM: the Mod 1 tremolo of the Nord Stage 4 (kFx1Type 2 soft, 3 hard), written
// as direct C++ from the firmware routine 0x122C39.
//
// Ported from nd-matrix-1 crates/nord-core/src/fx/fw_allpass.rs (PolyForm
// Noncommercial 1.0.0, https://github.com/ymatrix1/nd-matrix-1), the same
// operations in the same order. Its golden vectors (tests/golden/trem_golden.h)
// hold it to 5e-6 of the peak, as they hold the Rust port.
//
// The routine is a dual-biquad stage of the phaser class; the tremolo is the
// install where the biquad mix c[2] stays 0, so the output is the input times
// one gain g per call, g = clip(S_l A_l, S_r) + A_r with S_l the LFO smoothed.
// Its role as a tremolo is nd-matrix-1's reading of the words (EMPIRICAL there).

#include "fx/sharc.h"

#include <cassert>
#include <cmath>
#include <cstdint>

namespace nordvst::fx {

namespace trem_detail {

// One transposed direct form II step, coefficients [b0, b1, b2, a1, a2] at
// k[0..4]; the firmware adds the feedback terms.
inline float tdf2(float x, float* z, const float* k) {
    const float y = x * k[0] + z[0];
    z[0] = (x * k[1] + z[1]) + y * k[3];
    z[1] = y * k[4] + x * k[2];
    return y;
}

}  // namespace trem_detail

// One call on `count` stereo frames, [l0, r0, l1, r1, ...], in place; `c` points
// at c[0] of the context (c[-32] .. c[4]). `counter` is the word the pass
// pointer c[-29] addresses: the live install points it at the phase c[-31],
// read after this call's advance. `count` must be even.
inline void trem(std::uint32_t* c, std::uint32_t counter, float* frames, int count) {
    using namespace sharc;
    using trem_detail::tdf2;
    assert(count % 2 == 0);

    const std::uint32_t phase = c[-31] + c[-32];
    c[-31] = phase;
    c[-30] = phase;
    const float k = f(c[3]);

    // The LFO of the left channel: signed phase, triangle, odd polynomial, in
    // double as the model computes it.
    const auto x = std::int32_t(counter * c[-28] - c[-27]);
    const double u = 2.0 * std::abs(double(x) * 0x1p-31) - 1.0;
    const double a1 = f(c[-19]), a3 = f(c[-18]), a5 = f(c[-17]);
    const double lfo = a1 * u + a3 * (u * u * u) + a5 * (u * u * u * u * u);

    const float aL = smooth(f(c[-24]), f(c[-26]), k);
    const float aR = smooth(f(c[-23]), f(c[-25]), k);
    const float sL = smooth(f(c[-21]), float(lfo), k);
    const float sR = smooth(f(c[-20]), f(c[-22]), k);
    c[-24] = w(aL);
    c[-23] = w(aR);
    c[-21] = w(sL);
    c[-20] = w(sR);

    const float gain = clip(sL * aL, sR) + aR;
    const float mix = f(c[2]);
    const float near[5] = {f(c[-7]), f(c[-6]), f(c[-5]), f(c[-4]), f(c[-3])};
    const float far[5] = {f(c[-16]), f(c[-15]), f(c[-14]), f(c[-13]), f(c[-12])};
    for (int ch = 0; ch < 2; ++ch) {
        float nearState[2] = {f(c[-2 + ch]), f(c[ch])};
        float farState[2] = {f(c[-11 + ch]), f(c[-9 + ch])};
        for (int n = 0; n < count; ++n) {
            float& s = frames[2 * n + ch];
            const float x0 = s;
            const float nOut = tdf2(x0, nearState, near);
            const float fOut = tdf2(x0, farState, far);
            s = ((x0 - mix * x0) + mix * fOut) * gain + nOut * mix;
        }
        c[-2 + ch] = w(nearState[0]);
        c[ch] = w(nearState[1]);
        c[-11 + ch] = w(farState[0]);
        c[-9 + ch] = w(farState[1]);
    }
}

}  // namespace nordvst::fx
