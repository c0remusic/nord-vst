#pragma once
// AMP LP24 / HP24: the state-variable pair of the Nord Stage 4 amp section,
// written as direct C++ from the firmware routine 0x124EFA (core 2 copy
// 0x124586), with the words the ARM sends for kAmpMidFreq and kAmpMid.
//
// Ported from nd-matrix-1 crates/nord-core/src/fx/fw_lp24.rs and
// fw_lp24_tables.rs (PolyForm Noncommercial 1.0.0), keeping the same
// operations in the same order on plain floats. Its oracle cases
// (tests/golden/amp_golden.h) hold it to 2e-5.
//
// Per call of four frames: the cutoff, resonance and gain words are smoothed
// once, then two second-order stages per channel, low-pass (LP24, kAmpTypeNew
// 8) or high-pass (HP24, 9), each with its band state clipped to +-1.
//
// Provenance (nd-matrix-1's): the equations VERIFIED on the oracle; the
// template words L = 1, 0.5, 0.25 and the smoothing K = 0x3F7DA39E VERIFIED;
// the cutoff, resonance and gain words VERIFIED at every index of the capture;
// the knob mapping (Mid Freq index -> cutoff, Mid count -> resonance and gain)
// VERIFIED against the recalled kAmpMid / kAmpMidFreq cells.

#include "fx/amp_tables.h"
#include "fx/sharc.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace nordvst::fx {

class Lp24 {
public:
    // Targets [0] and smoothed states [1] of the cutoff (c[-32] / c[-31]),
    // resonance (c[-29] / c[-27]) and stage gain (c[-28] / c[-26]) words.
    float cut[2] = {}, res[2] = {}, gain[2] = {};
    // Six states per channel (c[-16, -14, -12, -10, -8, -6]).
    float st[2][6] = {};
    bool high = false;

    // fw_lp24.rs FwLp24::new: states silent, the words settled.
    void reset(bool highPass, int freq, int mid) {
        high = highPass;
        for (auto& s : st) std::fill(std::begin(s), std::end(s), 0.0f);
        set(freq, mid, true);
    }

    // Cutoff index 0..127, Mid counts -60..60; the routine glides unless `settle`.
    void set(int freq, int mid, bool settle) {
        const float c = sharc::f(amp_tables::kLp24Freq[std::clamp(freq, 0, 127)]);
        const float r = sharc::f(amp_tables::kLp24Res[std::clamp(mid, -60, 60) + 60]);
        const float g = sharc::f(amp_tables::kLp24Gain[std::clamp(mid, -60, 60) + 60]);
        cut[0] = c;
        res[0] = r;
        gain[0] = g;
        if (settle) {
            cut[1] = c;
            res[1] = r;
            gain[1] = g;
        }
    }

    // One call on four stereo frames, in place: [l0, r0, ..., l3, r3].
    void block(float* frames) {
        const float k = sharc::f(amp_tables::kLp24Smooth);
        cut[1] = cut[0] + k * (cut[1] - cut[0]);
        res[1] = res[0] + k * (res[1] - res[0]);
        gain[1] = gain[0] + k * (gain[1] - gain[0]);
        const float x = sharc::clip(16.0f * cut[1], 4.0f);
        const float g2 = 2.0f * gain[1];
        const float inv = 1.0f / std::sqrt(kLimit + 4.0f * x * res[1] + x * x);
        const float a1 = 2.0f * x * inv;
        const float b = 4.0f * res[1] * inv;
        const float h = kLimit - (b * a1 * 0.5f + a1 * a1 * 0.25f);
        for (int ch = 0; ch < 2; ++ch) {
            float* s = st[ch];
            for (int i = 0; i < 4; ++i) {
                float& v = frames[2 * i + ch];
                if (high) {
                    float e1, f9;
                    hpStage(v, h, a1, b, s, f9, e1);
                    hpStage(e1, h, a1, b, s + 3, f9, e1);
                    v = f9;
                } else {
                    const float y1 = lpStage(v, g2, a1, b, s);
                    v = lpStage(y1, 1.0f, a1, b, s + 3);
                }
            }
        }
    }

private:
    static constexpr float kLimit = 1.0f;

    static float clip(float v) { return sharc::clip(v, kLimit); }

    // LP stage on (x g), states [s1, s2, s3].
    static float lpStage(float x, float g, float a1, float b, float* s) {
        const float f = x * g;
        const float s1 = s[0], s2 = s[1], s3 = s[2];
        const float t3 = s3 + s1 * a1;
        const float e = (f + s2) * 0.5f - t3 - s1 * b;
        s[2] = t3;
        s[1] = f;
        s[0] = clip(s1 + e * a1);
        return (t3 + s3) * 0.5f;
    }

    // HP stage on states [s1, s2]: F9 and e.
    static void hpStage(float x, float h, float a1, float b, float* s, float& f9, float& e) {
        const float s1 = s[0], s2 = s[1];
        const float f13 = s2 + s1 * a1;
        f9 = x * h - f13;
        e = f9 - s1 * b;
        s[1] = f13;
        s[0] = clip(s1 + a1 * e);
    }
};

} // namespace nordvst::fx
