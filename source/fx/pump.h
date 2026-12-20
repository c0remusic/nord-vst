#pragma once
// PUMP: the Mod 1 ducker of the Nord Stage 4 (kFx1Type 10, 11), written as
// direct C++ from the firmware routine 0x122D2C.
//
// Ported from nd-matrix-1 crates/nord-core/src/fx/fw_pump.rs (PolyForm
// Noncommercial 1.0.0, https://github.com/ymatrix1/nd-matrix-1), which runs the
// routine instruction by instruction on an emulated SHARC register pair; this
// keeps the same operations in the same order on plain floats. Its golden
// vectors (tests/golden/pump_golden.h) hold it to 5e-6 of the peak.
//
// Per call: the phase advances and saturates at c[-22], restarting at the
// bottom when the trigger word c[-21] changed; the word the pass pointer c[-29]
// addresses (the phase itself, or the Master Clock word under sync) becomes a
// ramp, shaped by a blend of x and x^2, smoothed, and mixed by c[-27] into one
// gain per lane that every frame is multiplied by.

#include "fx/sharc.h"

#include <algorithm>
#include <cassert>
#include <cstdint>

namespace nordvst::fx {

// One call on `count` stereo frames, [l0, r0, l1, r1, ...], in place; `c` points
// at c[0] of the context. `timer` is the word pair the pass pointer c[-29]
// addresses, read after the phase is stored. `count` must be even.
inline void pump(std::uint32_t* c, const std::uint32_t* timer, float* frames, int count) {
    using namespace sharc;
    assert(count % 2 == 0);
    c[-8] = std::uint32_t(count / 2);      // the block count word the ARM writes

    std::uint32_t phase = c[-31] + c[-32];
    if (c[-21] != c[-20]) phase = 0x80000000u;   // retriggered: start at the bottom
    c[-20] = c[-19] = c[-21];
    phase = std::uint32_t(std::min(std::int32_t(phase), std::int32_t(c[-22])));
    c[-31] = c[-30] = phase;

    const float shape = f(c[-15]);
    const float mixDepth = f(c[-27]);
    const float smoothing = f(c[-9]);
    const float previous = f(c[-14]);
    float gain[2];
    for (int k = 0; k < 2; ++k) {
        const std::uint32_t at = timer[k] * c[-28] + c[-18];
        float x = float(double(std::int32_t(at)) * 0x1p-31);
        x = x * f(c[-17]);
        x = x + f(c[-16]);
        x = clip(x, 0.5f);
        x = x + 0.5f;
        const float squared = (x * x) * shape;
        x = x * (1.0f - shape);
        x = x + squared;
        float delta = previous - x;
        delta = delta * smoothing;
        x = x + delta;
        c[-14 + k] = w(x);
        gain[k] = (1.0f - mixDepth) + mixDepth * x;
    }

    for (int n = 0; n < count; ++n) {
        frames[2 * n] *= gain[0];
        frames[2 * n + 1] *= gain[1];
    }
}

}  // namespace nordvst::fx
