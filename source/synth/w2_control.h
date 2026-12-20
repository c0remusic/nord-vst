// Wave 2 voice core: the control block's PEy half for channel 0 (wave2-port ticket 20), ported
// from the SHARC listing of image 1 core 1 and held to the oracle's goldens
// (docs/research/data/wave2/filter.json, tools/wave2/w2_filter.py; wave2-firmware.md 2.2.16).
//
// - Smoothing (0x125638.., before the block in the same pass): the ARM's float words
//   DM(0xC1CF0 + k) into DM(0xC1B12 + k) as y = y * 0.995 + x * 0.005 (the constants 0x3F7EB852,
//   0x3BA3D70A), rounded in the register, stored; from 0. Used here: k = 1, CC 60's word
//   DM(0xC1CF1) (v / 127 - 0.5).
// - The block (0x125E28..0x125E5E), PEy: the filter's table position DM(0xC2C2A) (and DM(0xC2C2B),
//   the same word) = FIX((clip(y, +-0.5) + 0.5) BY 31), read by the filter 0x124D66 in the same pass.
// - The block, PEx (wave2-port ticket 38, wave2-firmware.md 2.2.36): the shape word of both lanes,
//   DM(0xC23CB) and DM(0xC23CC), = clip(y0 + DM(0xC2A26), +-0.5) + 0.5, y0 the smoothed base
//   DM(0xC1CF0) (k = 0; the PEy lane stores the PEx sum through the R12 / S0 swap), stored; read
//   by the oscillator 0x121105 in the same pass.
// - The modulation term (wave2-port ticket 95, osc.json's env / lfo cases): F8 = DM(0xC1B14) *
//   DM(0xC2282) + DM(0xC1B16) * DM(0xC17B2), the smoothed LFO depth (k = 2) times the LFO's value,
//   which 0x1266B3 loads later in the pass from the exchange block (so the block reads the pass
//   before's), plus the smoothed third-envelope depth (k = 4) times its amount stage's output of
//   the pass before. Stored for both lanes from PEx: DM(0xC23BB) = clip(F0 + F8, +-0.5) + 0.5,
//   read by every shape routine but 0x121105 and 0x1215CC, which read DM(0xC23CB) and the second
//   word DM(0xC23CD) = clip(F8, +-1).
// Not modelled: DM(0xC2A26..0xC2A29), 0 in every capture (no writer read); the PEy half's F8
// (DM(0xC1B15), DM(0xC1B17), whose depth words no captured CC writes), which would move the
// filter's position.
#pragma once

#include "fx/sharc.h"
#include "synth/adr.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>

namespace nordvst::synth::w2 {

class Control {
public:
    // CC 60's word DM(0xC1CF1); the boot leaves 0xBF000000 (-0.5).
    void set(std::uint32_t resonanceWord) { target_ = fx::sharc::f(resonanceWord); }
    // The shape base DM(0xC1CF0), CC 38's word (v / 127 - 0.5; ticket 39); the boot leaves
    // 0xBF000000 (-0.5).
    void setBase(std::uint32_t word) { base_ = fx::sharc::f(word); }
    // CC 38's word for the value `v` (0..127; ticket 85, VERIFIED on five run words): the ARM's
    // f32(f32(v << 16) * 0x34010204) - 0.5, v / 127 - 0.5. A fractional v, the plugin's OSC CTRL between
    // two steps, goes through the same operations.
    static std::uint32_t baseWord(double v) {
        const float scaled = float(double(float(v * 65536.0)) * double(fx::sharc::f(0x34010204u)));
        return fx::sharc::w(float(double(scaled) - 0.5));
    }

    // The modulation depths (ticket 95): the LFO's DM(0xC1CF2), CC 78's word with CC 109 = 50
    // (x / 127 * 0.5, 2.2.63), and the third envelope's DM(0xC1CF4), 1 with CC 44 = 64 (2.2.12);
    // both 0 at boot.
    void setDepths(std::uint32_t lfoWord, std::uint32_t envWord) {
        lfoTarget_ = fx::sharc::f(lfoWord), envTarget_ = fx::sharc::f(envWord);
    }

    // One pass, before the oscillator's: `lfo` the LFO's value DM(0xC2282) and `env` the third
    // envelope's output DM(0xC17B2) of the pass before (its amount stage steps after this block).
    std::uint32_t step(float lfo = 0.0f, float env = 0.0f) {
        using adr_detail::round32;
        using adr_detail::storeF32;
        const auto smooth = [](float& y, float x) {
            constexpr double kKeep = double(std::bit_cast<float>(0x3F7EB852u)), kTake = double(std::bit_cast<float>(0x3BA3D70Au));
            y = storeF32(round32(round32(double(y) * kKeep) + round32(double(x) * kTake)));
        };
        smooth(y0_, base_);
        smooth(y_, target_);
        smooth(lfoDepth_, lfoTarget_);
        smooth(envDepth_, envTarget_);
        // F0 = DM(0xC1B12) + DM(0xC2A26), F8 = (DM(0xC1B14) + DM(0xC2A28)) * DM(0xC2282) +
        // DM(0xC1B16) * DM(0xC17B2), DM(0xC2A26) and DM(0xC2A28) 0 (not read: no capture writes them)
        const double f0 = double(y0_);
        const double f8 = round32(round32(double(lfoDepth_) * double(lfo)) + round32(double(envDepth_) * double(env)));
        control_ = storeF32(round32(std::clamp(round32(f0 + f8), -0.5, 0.5) + 0.5));
        shape_ = storeF32(round32(std::clamp(f0, -0.5, 0.5) + 0.5));
        second_ = storeF32(std::clamp(f8, -1.0, 1.0));
        position_ = fix31(round32(std::clamp(double(y_), -0.5, 0.5) + 0.5));
        return position_;
    }

    std::uint32_t position() const { return position_; }
    float control() const { return control_; }  // DM(0xC23BB), DM(0xC23BC): clip(F0 + F8, +-0.5) + 0.5
    float shape() const { return shape_; }      // DM(0xC23CB), DM(0xC23CC): clip(F0, +-0.5) + 0.5
    float second() const { return second_; }    // DM(0xC23CD), DM(0xC23CE): clip(F8, +-1)

private:
    // FIX F BY 31: round to nearest even, all ones out of range (as w2::Oscillator's).
    static std::uint32_t fix31(double x) {
        const double r = std::nearbyint(std::ldexp(x, 31));
        if (!(r >= -2147483648.0 && r < 2147483648.0)) return 0xFFFFFFFFu;
        return std::uint32_t(std::int64_t(r));
    }

    float target_ = -0.5f, y_ = 0, base_ = -0.5f, y0_ = 0, shape_ = 0, control_ = 0, second_ = 0;
    float lfoTarget_ = 0, lfoDepth_ = 0, envTarget_ = 0, envDepth_ = 0;  // DM(0xC1CF2 / 4), DM(0xC1B14 / 6)
    std::uint32_t position_ = 0;
};

}  // namespace nordvst::synth::w2
