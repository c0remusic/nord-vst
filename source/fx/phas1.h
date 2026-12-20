#pragma once
// PHAS 1: the second Mod 2 phaser of the Nord Stage 4 (kFx2Type 1), written as
// direct C++ from the firmware routine 0x1238FC.
//
// Ported from nd-matrix-1 crates/nord-core/src/fx/fw_phas1.rs (PolyForm
// Noncommercial 1.0.0), the same way as PHAS 0 (phas0.h): the routine's
// operations in its order, on plain floats, held to nd-matrix-1's golden vectors
// (tests/golden/phas1_golden.h) at 5e-6.
//
// Once per call the routine advances a phase pair, shapes it into a triangle
// (2|p| - 1) and either a polynomial of it or 2p^2 - 1 (c[-15] picks), and
// smooths a gain pair. Then, per frame and lane, three all-pass stages with a
// clipped state, a mix after the first, and feedback from the left output.

#include "fx/sharc.h"

#include <cstdint>

namespace nordvst::fx {

namespace phas1_detail {

// One all-pass stage on the states c[a + k], c[b + k] (sharc::allpass, clipped).
inline float stage(std::uint32_t* c, int a, int b, int k, float x, float p, float q2) {
    using namespace sharc;
    float s = f(c[a + k]), t = f(c[b + k]);
    const float y = allpass<true>(s, t, x, p, q2);
    c[a + k] = w(s);
    c[b + k] = w(t);
    return y;
}

} // namespace phas1_detail

// One call on `count` stereo frames, [l0, r0, l1, r1, ...], in place; `c`
// points at c[0] of the context. `phase` is where c[-29] points: the pair the
// routine reads its phase from after advancing c[-31] (the live install
// points it at c[-31] itself). `count` must be even.
inline void phas1(std::uint32_t* c, const std::uint32_t* phase, float* frames, int count) {
    using namespace sharc;
    using phas1_detail::stage;
    c[4] = std::uint32_t(count / 2);   // the block count word the ARM writes

    // ---- once per call: phase, shape, smoothing ----
    const std::uint32_t inc = c[-32];
    c[-31] += inc;
    c[-30] += inc;
    float gain[2];
    for (int k = 0; k < 2; ++k) {
        gain[k] = f(c[-22]) * f(c[3]) + f(c[-21 + k]) * f(c[2]);
        c[-21 + k] = w(gain[k]);
    }
    // The routine shapes both lanes, then swaps them through r7 so that both
    // words end up the left one's: the right lane runs on the left lane's
    // shape, and only the left one is computed here.
    const float pos = phaseMagnitude(phase[0]);
    const float sq = pos * pos;
    const float x = (pos + pos) + -1.0f;
    const float poly = oddPoly(x, f(c[-1]), f(c[0]), f(c[1]));
    const float lfo = f(c[-15]) != 0.0f ? (sq + sq) + -1.0f : poly;
    c[-28] = c[-27] = w(lfo);

    // ---- once per frame: three all-pass stages per lane ----
    const float p = f(c[-25]) + lfo * f(c[-26]);
    const float q = f(c[-23]) + lfo * f(c[-24]);
    const float q2 = q + q;
    const float c14 = f(c[-14]), c17 = f(c[-17]), c16 = f(c[-16]);
    float out[2] = {f(c[-19]), f(c[-18])};
    for (int n = 0; n < count; ++n) {
        float* frame = frames + 2 * n;
        const float feedback = out[0];   // the left output of the frame before
        for (int k = 0; k < 2; ++k) {
            const float in = frame[k] + feedback * gain[k];
            float y = stage(c, -13, -11, k, in, p, q2);
            y = (y - y * c14) + in * c14;
            y = stage(c, -9, -7, k, y, p, q2);
            y = stage(c, -5, -3, k, y, p, q2);
            out[k] = y;
        }
        for (int k = 0; k < 2; ++k)
            frame[k] = c17 * out[k] + frame[k] * c16;
    }
    c[-19] = w(out[0]);
    c[-18] = w(out[1]);
}

} // namespace nordvst::fx
