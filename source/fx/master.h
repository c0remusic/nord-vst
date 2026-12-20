#ifndef NORDVST_FX_MASTER_H
#define NORDVST_FX_MASTER_H

// MASTER LEVEL: the gain after the sum of the layers, as on the Stage 4 (OS v1.66), past every
// effect, fader and GLOBAL unit.
//
// The knob is one of 128 positions, each a gain the ARM fills at start (0xC0249EF8, the table at
// 0xC059FACC): eight straight lines in dB, 16 positions each (15 in the last), and 0 at the bottom.
// VERIFIED by run: tests/master_taper_cases.inc, from tools/ns4_master_oracle.py. INFERRED: that the
// panel's knob is this table (its sender 0xC010BE18 takes a knob's index). The firmware multiplies it
// by (v / 127)^2 of a volume event, 1 at its default and not modelled; nd-matrix-1 takes that one for
// the panel's in piano-receiver-scale.md s6.4, which would put half at -11.9 dB, not -12.5.
//
// FX core 1 (byte 0x245098, read in disassembly) takes the gain through g = 0.995 g + 0.005 t once
// a pass: 18.4 ms at the four frames a pass INFERRED for the whole chain (its converter loop, byte
// 0x242648, writes four; nd-matrix-1 fx-mod1-pass-calls.md leaves two open, 9.2 ms). Here the same
// pole steps at every host frame, by 0.995^(F / 4 / rate), so it lasts as long at every host rate:
// between two passes the gain moves where the firmware's holds, under 0.5 % of the way left.
//
// The plugin's own: the first frame is on the value (snap), where the firmware fades in from silence
// (nd-matrix-1 fx-oracle-live.md), and within -120 dB of its target the gain is on it.
//
// Not built; the user has not been asked: the firmware's two hard clips after this gain, at four
// times it (byte 0x2450ea) and at 0.999 of the converter's full scale (byte 0x242656).

#include "fx/sharc.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

namespace nordvst::fx {

// The knob's gain at position 0..1, read as the firmware's byte.
inline float masterGain(float position) {
    static const auto table = [] {
        // dB at positions 0, 16, .. 112 and 127 (0xC0526DA8)
        constexpr std::array<float, 9> points{-54.0f,       -33.5f,        -24.014f, -17.466999f, -12.534f,
                                              -9.2069998f, -5.9520001f, -2.8f,     0.0f};
        std::array<float, 128> t{};
        for (std::size_t i = 1; i < t.size(); ++i) {
            const std::size_t line = i / 16;
            const float along = float(i % 16) / (line == 7 ? 15.0f : 16.0f);
            t[i] = float(std::pow(10.0, double(along * (points[line + 1] - points[line]) + points[line]) / 20.0));
        }
        return t;
    }();
    return table[std::size_t(std::lround(127.0f * std::clamp(position, 0.0f, 1.0f)))];
}

class Master {
public:
    // For `hostRate`, the gain on its target.
    void prepare(double hostRate) {
        keep_ = std::pow(0.995, sharc::kFirmwareRateHz / 4.0 / hostRate);
        snap();
    }

    void set(float gain) { target_ = gain; }
    // The gain on its target at once.
    void snap() { gain_ = target_; }

    // `right` is `left` itself in mono.
    void process(float* left, float* right, int frames) {
        for (int i = 0; i < frames; ++i) {
            gain_ = target_ + (gain_ - target_) * keep_;
            if (std::abs(gain_ - target_) < 1.0e-6) gain_ = target_;   // arrived: full is exactly 1 again
            left[i] *= float(gain_);
            if (right != left) right[i] *= float(gain_);
        }
    }

private:
    double keep_ = 0.0;
    double target_ = 1.0;
    double gain_ = 1.0;
};

}  // namespace nordvst::fx

#endif  // NORDVST_FX_MASTER_H
