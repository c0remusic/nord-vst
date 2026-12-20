#pragma once
// A-PAN: the Mod 1 auto-pan of the Nord Stage 4 (kFx1Type 0 soft, 1 hard),
// written as direct C++ from the firmware routine 0x122D93.
//
// Ported from nd-matrix-1 crates/nord-core/src/fx/fw_autopan.rs (PolyForm
// Noncommercial 1.0.0, https://github.com/ymatrix1/nd-matrix-1), the same
// operations in the same order. Its golden vectors (tests/golden/apan_golden.h)
// hold it to 5e-6 of the peak, as they hold the Rust port.
//
// Per call: the phase advances, three parameters glide (depth A, offset P,
// clip bound B), the LFO of the left phase is smoothed, and every frame is
// multiplied by g_L = P + w and g_R = P - w, w = clip(A S pre, B) post. The left
// LFO drives both gains; the right phase word never reaches the audio.

#include "fx/sharc.h"

#include <cassert>
#include <cmath>
#include <cstdint>

namespace nordvst::fx {

// One call on `count` stereo frames, [l0, r0, l1, r1, ...], in place; `c` points
// at c[0] of the context (c[-32] .. c[-1]). `counter` is the word the pass
// pointer c[-27] addresses: the live install points it at the phase c[-31],
// read after this call's advance. `count` must be even.
inline void apan(std::uint32_t* c, std::uint32_t counter, float* frames, int count) {
    using namespace sharc;
    assert(count % 2 == 0);
    const float k = f(c[-7]);

    const std::uint32_t phaseL = c[-31] + c[-32];
    const std::uint32_t phaseR = c[-30] + c[-32];
    c[-31] = phaseL;
    c[-30] = phaseR;

    const float a = smooth(f(c[-17]), f(c[-24]), k);
    const float p = smooth(f(c[-15]), f(c[-22]), k);
    const float b = smooth(f(c[-13]), f(c[-23]), k);
    c[-21] = c[-20] = w(a);   // A as used, pair
    c[-17] = c[-16] = w(a);   // A's state, pair
    c[-19] = c[-18] = w(p);   // P as used, pair
    c[-15] = c[-14] = w(p);   // P's state, pair
    c[-13] = c[-12] = w(b);   // B's state, pair

    // The LFO of the left phase: signed phase, converted by the shift word,
    // u = 2 |x| + offset, odd polynomial; in double as the model computes it.
    const auto x = std::int32_t(counter * c[-26] - c[-25]);
    const double u = 2.0 * std::abs(std::ldexp(double(x), std::int32_t(c[-8]))) + double(f(c[-5]));
    const double a1 = f(c[-11]), a3 = f(c[-10]), a5 = f(c[-9]);
    const float s = float(a1 * u + a3 * (u * u * u) + a5 * (u * u * u * u * u));
    const float sL = smooth(f(c[-29]), s, k);
    const float sR = smooth(f(c[-28]), s, k);
    c[-29] = w(sL);
    c[-28] = w(sR);

    const float wPan = clip(f(c[-21]) * sL * f(c[-6]), b) * f(c[-4]);
    const float gL = wPan + p, gR = p - wPan;
    for (int n = 0; n < count; ++n) {
        frames[2 * n] *= gL;
        frames[2 * n + 1] *= gR;
    }
}

}  // namespace nordvst::fx
