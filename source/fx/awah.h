#pragma once
// A-WAH: the Mod 1 envelope wah of the Nord Stage 4 (kFx1Type 6, 7), written as
// direct C++ from the firmware routine 0x123E9B.
//
// Ported from nd-matrix-1 crates/nord-core/src/fx/fw_awah.rs (PolyForm
// Noncommercial 1.0.0, https://github.com/ymatrix1/nd-matrix-1), which runs the
// routine instruction by instruction on an emulated SHARC register pair; this
// keeps the same operations in the same order on plain floats. Its golden
// vectors (tests/golden/awah_golden.h) hold it to 5e-6 of the peak.
//
// Per call: the energy summed over the previous call (c[-4], c[-3]) is scaled
// and followed by an attack / release envelope; the envelope above a threshold
// is smoothed into the sweep, which sets the section's coefficients as in WAH.
// Per frame: the energy accumulates and the shared section runs (wah.h).

#include "fx/sharc.h"
#include "fx/wah.h"

#include <cassert>
#include <cstdint>

namespace nordvst::fx {

// One call on `count` stereo frames, [l0, r0, l1, r1, ...], in place; `c` points
// at c[0] of the context. `count` must be even.
inline void awah(std::uint32_t* c, float* frames, int count) {
    using namespace sharc;
    assert(count % 2 == 0);
    c[4] = std::uint32_t(count / 2);       // the block count word the ARM writes

    // ---- once per call: envelope, sweep, coefficients ----
    float energy[2] = {f(c[-4]) * f(c[-5]), f(c[-3]) * f(c[-5])};
    c[-4] = c[-3] = 0;
    float G[2], Q[2], M[2], mix[2];
    for (int k = 0; k < 2; ++k) {
        const float x = clip(energy[k], 1.0f);
        const float state = f(c[-15 + k]);
        const float rate = x <= state ? f(c[-22]) : f(c[-21]);   // falling : rising
        float env = rate * state + x;
        env = env - rate * x;
        float over = env * f(c[-20]);
        c[-15 + k] = w(clip(env, 1.0f));
        over = over * f(c[3]);
        over = over - f(c[-19]);
        over = clip(over < 0.0f ? 0.0f : over, 1.0f);
        float sweep = over * f(c[-10]) + f(c[-17 + k]) * f(c[-9]);
        sweep = clip(sweep, 1.0f);
        mix[k] = f(c[-2]) * f(c[-10]) + f(c[-1 + k]) * f(c[-9]);
        c[-17 + k] = w(sweep);
        G[k] = f(c[-8]) + sweep * f(c[-13]);
        Q[k] = f(c[-7]) + sweep * f(c[-12]);
        M[k] = f(c[-6]) + sweep * f(c[-11]);
    }
    c[-1] = w(mix[0]);
    c[0] = w(mix[1]);

    // ---- once per frame: the energy of this call, then the section ----
    for (int n = 0; n < count; n += 2)
        for (int k = 0; k < 2; ++k) {
            const float x0 = frames[2 * n + k], x1 = frames[2 * n + 2 + k];
            float sum = x0 * x0 + f(c[-4 + k]);
            sum = sum + x1 * x1;
            c[-4 + k] = w(sum);
        }
    wahSection(c, -26, -24, G, Q, M, f(c[-1]), frames, count);
}

}  // namespace nordvst::fx
