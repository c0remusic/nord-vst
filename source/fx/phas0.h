#pragma once
// PHAS 0: the Mod 2 phaser of the Nord Stage 4 (kFx2Type 0, Small Stone), written
// as direct C++ from the firmware routine 0x12379B.
//
// Ported from nd-matrix-1 crates/nord-core/src/fx/fw_phas0.rs (PolyForm
// Noncommercial 1.0.0, https://github.com/ymatrix1/nd-matrix-1). That file runs
// the routine instruction by instruction on an emulated SHARC register file; this
// one keeps the same operations in the same order, on plain floats. Its golden
// vectors (tests/golden/phas0_golden.h) hold it to the same tolerance as the Rust
// port, 5e-6 of the peak.
//
// The state is the routine's own context words (sharc.h), so a context taken
// from the firmware loads unchanged. Two words of it are addresses the ARM
// fills at run time; here they are the two pointers of `Phas0Memory`.

#include "fx/sharc.h"

#include <cassert>
#include <cstdint>

namespace nordvst::fx {

struct Phas0Memory {
    // c[-31]: the word the routine reads its phase from, after advancing c[-23].
    // The live install points it at c[-23] itself.
    const std::uint32_t* phase = nullptr;
    // c[26]: the LFO table, read at the integer part of the position and the
    // word after it.
    const std::uint32_t* table = nullptr;
};

// One call on `count` stereo frames, [l0, r0, l1, r1, ...], in place; `c`
// points at c[0] of the context. `count` must be even (the routine works in
// blocks of two frames).
inline void phas0(std::uint32_t* c, const Phas0Memory& memory, float* frames, int count) {
    using namespace sharc;
    assert(count % 2 == 0);
    c[27] = std::uint32_t(count / 2);      // the block count word the ARM writes

    // ---- once per call: LFO position, smoothing, the all-pass coefficients ----
    const std::uint32_t old = c[-23];
    const std::uint32_t advanced = old + c[-32];
    c[-23] = advanced;
    c[-22] = advanced;
    const std::uint32_t now = *memory.phase;   // read after the store, as the routine does
    const std::uint32_t elapsed = now - old;

    float range0[2] = {f(c[-21]), f(c[-20])};
    float range1[2] = {f(c[-19]), f(c[-18])};
    float position[2];
    for (int k = 0; k < 2; ++k) {
        const std::uint32_t at = now + c[-30 + k];
        // `R1 = R0 - R1` sets AV on a signed overflow and AC on no borrow: a
        // wrapped phase picks up the next sweep's end points.
        const std::int64_t exact = std::int64_t(std::int32_t(at)) - std::int64_t(std::int32_t(elapsed));
        if (exact < INT32_MIN || exact > INT32_MAX)
            range0[k] = f(c[-28]);
        if (at >= elapsed)
            range1[k] = f(c[-27]);
        position[k] = range0[k] + phaseMagnitude(at) * (range1[k] - range0[k]);
    }
    c[-23] = now;
    c[-22] = now;
    c[-19] = w(range1[0]);
    c[-18] = w(range1[1]);
    c[-21] = w(range0[0]);
    c[-20] = w(range0[1]);

    const float k25 = f(c[25]);
    const float gain = (f(c[-25]) - f(c[-26])) * k25 + f(c[-26]);
    float smooth[2];
    for (int k = 0; k < 2; ++k) {
        const std::int32_t i = std::int32_t(position[k]);
        const float frac = position[k] - float(i);
        const float a = f(memory.table[i]);
        const float b = f(memory.table[i + 1]);
        const float lfo = a + (b - a) * frac;
        smooth[k] = lfo + (f(c[-17 + k]) - lfo) * k25;
    }
    c[-25] = w(gain);
    c[-24] = w(gain);
    c[-17] = w(smooth[0]);
    c[-16] = w(smooth[1]);

    const float one_minus = 1.0f - gain;
    const float q = 1.0f - one_minus * one_minus;
    c[1] = c[2] = w(q);
    c[3] = c[4] = w(0.85f * q);            // 0x3F59999A

    for (int k = 0; k < 2; ++k) {
        const float s = smooth[k];
        const float d1 = divide(s, 1.0f + s);
        const float e = (1.0f - d1) + (1.0f - d1);
        const float h = 1.0f - e;
        c[7 + k] = w(d1 + d1);
        c[11 + k] = w(e);
        c[9 + k] = w(h);
        float g = h * h;
        g = g * g;
        g = f(c[3]) * g;
        g = f(c[15]) * g;
        g = 1.0f - clip(g, f(0x3F7FFF58u));
        c[13 + k] = w(divide(1.0f, g));
        const float t = 0.1f * s;          // 0x3DCCCCCD
        c[17 + k] = w(divide(t, 1.0f + t));
    }
    c[19] = c[20] = w(clip(f(c[1]) + f(c[1]), 1.0f));
    {
        const float a = f(c[21]);
        c[23] = c[24] = w(a + f(c[1]) * (f(c[22]) - a));
    }

    // ---- once per frame and lane: four all-pass stages with feedback ----
    const float c3 = f(c[3]), c15 = f(c[15]), c16 = f(c[16]), c23 = f(c[23]);
    for (int n = 0; n < count; ++n) {
        float* frame = frames + 2 * n;
        for (int k = 0; k < 2; ++k) {
            float r0, r1, r2, r4, r5, r8, r9, r12, r13, t;
            r12 = f(c[-3 + k]);
            r4 = frame[k] + r12;
            r0 = f(c[13 + k]);
            r8 = r0 * r4;
            r12 = f(c[-15 + k]);
            r5 = r8 - r12;
            c[-1 + k] = w(r8);
            r0 = f(c[5 + k]);
            r8 = r0 * r5;
            r4 = f(c[7 + k]);
            c[5 + k] = w(r4);
            r4 = r8 + r12;
            r1 = f(c[11 + k]);
            c[-15 + k] = w(r4);
            r8 = r4 - r5;
            r2 = f(c[9 + k]);
            r13 = f(c[-13 + k]);
            r4 = r1 * r4;
            r5 = r8 - r13;
            r8 = r0 * r5;
            t = r2 * r4;
            r4 = r8 + r13;
            r13 = t;
            c[-13 + k] = w(r4);
            r8 = r4 - r5;
            r12 = f(c[-11 + k]);
            t = r1 * r4;
            r5 = r8 - r12;
            r8 = t;
            t = r0 * r5;
            r4 = r8 + r13;
            r8 = t;
            r13 = r2 * r4;
            r4 = r8 + r12;
            c[-11 + k] = w(r4);
            r8 = r4 - r5;
            r12 = f(c[-9 + k]);
            t = r1 * r4;
            r5 = r8 - r12;
            r8 = t;
            t = r0 * r5;
            r4 = r8 + r13;
            r8 = t;
            r13 = r2 * r4;
            r4 = r8 + r12;
            r2 = f(c[19 + k]);
            c[-9 + k] = w(r4);
            r9 = r4 - r5;
            r12 = f(c[-7 + k]);
            r8 = r1 * r4;
            r4 = r9 - r12;
            r5 = f(c[-1 + k]);
            r1 = (r5 + r9) / 2.0f;
            t = c15 * r4;
            r4 = r8 + r13;
            r8 = t;
            r13 = f(c[-5 + k]);
            r5 = r1 - r13;
            t = c15 * r4;
            r12 = r8 + r12;
            r4 = t;
            r9 = f(c[17 + k]) * r5;
            r5 = r8 + r12;
            r8 = r4;
            r4 = r9 + r13;
            c[-7 + k] = w(r5);
            r13 = c16 * r5;
            r12 = r4;
            t = r2 * r4;
            r9 = r9 + r12;
            r12 = t;
            r4 = r8 + r13;
            c[-5 + k] = w(r9);
            r5 = r1 - r12;
            r12 = c3 * r4;
            r5 = c23 * r5;
            c[-3 + k] = w(r12);
            frame[k] = r5;
        }
    }
}

} // namespace nordvst::fx
