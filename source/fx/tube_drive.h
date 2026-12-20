#pragma once
// AMP's tube overdrive: what DRIVE drives with no amp model, LP24 or HP24. Direct C++ from the
// Nord Stage 4 firmware (OS v1.66), FX core 1 0x12500A, the same code at core 2 0x124696 and PNO
// core 1 0x125371, in the order of its operations and in the core's 40-bit registers
// (synth/sharc40.h).
//
// nd-matrix-1 has no port of it. The ARM's type switch installs it last, after the EQ with no
// model and after the EQ and LP24 with LP24 or HP24 (VERIFIED, captured from the booted ARM
// 2026-12-15; the slots of every type run are in docs/references.md).
//
// Per call: the drive word c[-0x20] (kAmpDrive / 127, written on every type, VERIFIED) is smoothed
// and indexes the gain tables A and B, the amp drive's own (VERIFIED, word for word by
// tools/ndm1_amp_tube_oracle.py). Per frame and channel: a first-order high-pass, the gain G1, a
// clip, the amp drive's waveshaper table C, the gain G2, a clip, and a mix with the input that
// reaches all of it at drive 1 / 20 of the knob. At drive 0 the mix is 0: the input passes.
//
// The words are the routine's immediates, the image's and the ARM's boot messages (VERIFIED,
// addresses in docs/references.md). The call is four frames, the synth units'; the piano's and the
// organ's run two, so there the drive glides twice as fast in time.

#include "fx/amp_tables.h"
#include "fx/sharc.h"
#include "synth/sharc40.h"

#include <algorithm>
#include <cstdint>

namespace nordvst::fx {

class TubeDrive {
public:
    // Fresh, the drive settled at `drive` (kAmpDrive, 0..127).
    void reset(int drive) {
        *this = {};
        set(drive);
        // at 127 the glide stops under 1.0, as amp_drive::build's
        phase_ = std::min(target_, sharc::f(0x3f7fffd5u));
    }

    // kAmpDrive moves the target only; the routine glides.
    void set(int drive) { target_ = float(drive) / 127.0f; }

    // One call on `count` stereo frames, [l0, r0, l1, r1, ...], in place.
    void process(float* frames, int count) {
        using namespace synth::sharc40;
        const double k = sharc::f(0x3f7a233au);
        const double phase = add(add(target_, mul(phase_, k)), -mul(k, target_));
        phase_ = store(phase);
        const std::uint32_t at = sharc::fixBy(phase, 31);
        const double part = double(at & 0xFFFFFFu) * 0x1p-24;
        const auto gain = [&](const std::uint32_t* table) {
            const double lo = sharc::f(table[at >> 24]), hi = sharc::f(table[(at >> 24) + 1]);
            return add(add(lo, mul(part, hi)), -mul(part, lo));
        };
        const double g1 = store(mul(gain(amp_tables::kDriveA), 128.0));                           // c[-0x10]
        const double g2 = store(mul(gain(amp_tables::kDriveB), add(mul(phase_, 16.0), 8.0)));   // c[-0xF], c[-0xE]
        const double mix = store(std::min(mul(phase_, 20.0), 1.0));
        for (int i = 0; i < 2 * count; ++i) {
            const double x = frames[i];
            float& held = high_[i & 1];
            const double h = add(add(add(x, -before_[i & 1]), held), -mul(sharc::f(0x39bdb6afu), held));
            before_[i & 1] = frames[i];
            held = store(h);
            const double bound = sharc::f(0x3f7ffffeu);   // c[-0x15]
            const std::uint32_t s = sharc::fixBy(std::clamp(mul(h, g1), -bound, bound), 31);
            const std::uint32_t* c = amp_tables::kDriveC + amp_tables::kDriveCCenter + (std::int32_t(s) >> 22);
            const double f = double(s & 0x3FFFFFu) * 0x1p-22, lo = sharc::f(c[0]), hi = sharc::f(c[1]);
            const double shaped = add(add(lo, -mul(f, lo)), mul(f, hi));
            const double wet = std::clamp(mul(shaped, g2), -3.0, 3.0);   // c[-0x11]
            frames[i] = store(add(mul(mix, add(wet, -x)), x));
        }
    }

private:
    float target_ = 0.0f, phase_ = 0.0f;   // c[-0x20], c[-0x1F]
    float before_[2] = {}, high_[2] = {};  // c[-0x1B], c[-0x19]: the high-pass's input and output
};

} // namespace nordvst::fx
