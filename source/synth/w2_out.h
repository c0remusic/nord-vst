// Wave 2 voice core: channel 0's output block and the bus reader (wave2-port tickets 21, 22),
// ported from the SHARC
// listing of image 1 core 1 and held to the oracle's goldens (docs/research/data/wave2/out.json,
// tools/wave2/w2_out.py; wave2-firmware.md 2.2.17, 2.2.18).
//
// After the channels' routines, one block per channel (channel 0: 0x126EBB..0x126F51) adds the
// channel's samples DM(0xC23B3 + 2k + lane), the filter's, to a bus DM(0xC11D4 + 2k + lane) that
// 0x125530 zeroes earlier in the pass; 0x1278C1 reads the sum of the sixteen channels.
// - Input gain F4 = amp * DM(0xC2C60) * DM(0xC1B38): the amp envelope's level of the same pass
//   (DM(0xC16E2), a copy of DM(0xC1790)), 1 (written by the filter) and 0.5 (the default
//   program's).
// - Output gain F8 = DM(0xC2C62) * gate * DM(0xC1B3A): 1, the gate DM(0xC16E8) (0 before the first
//   key on, 1 from its pass), 2.
// - Per sample: x = sample * F4; FIX x BY 31 (all ones out of range, as the oscillator's); a
//   shaper table at DM(0xC19F2) = 0xB7A03 read by the word's sign bit (FEXT 31:1, sign extended:
//   index -1 or 0) and its low 31 bits (FDEP 0:31, FLOAT by -31), interpolated in the 40-bit
//   register: the default program's table is -1, 0, 1, so the shaper is x quantized to 2^-31;
//   then times F8, plus the bus (0 for channel 0, the first to add), stored.
// The bus reader 0x1278B5..0x127909 then scales the bus's eight words by R4 = DM(0xC19B8) into the
// voice core's frame DM(DM(0xC0204) + 0x50 ..+8), DM(0xC0050) in every pass the oracle runs. The
// gain is the fade's, written earlier in the pass by 0x12553D..0x125579 (w2::Fade, w2_fade.h):
// 0 to pass 32, then about ((pass - 32) / 217)^2, 1 from pass 250 on. Three
// more buses DM(0xC11DC..0xC11F3) go the same way by DM(0xC19C6), DM(0xC19D4), DM(0xC19E2) into the
// next 24 words (silent in these cases: only this bus is ported).
// Not ported: the other channels, other programs' shaper tables, the gate's velocity (the cases
// play one key word), and what reads the frame.
#pragma once

#include "synth/adr.h"
#include "synth/w2_osc.h"

#include <array>
#include <bit>
#include <cmath>
#include <cstdint>

namespace nordvst::synth::w2 {

// DM(0xB7A02..0xB7A04), the default program's shaper table, index -1..1 (out.json holds it).
inline constexpr std::uint32_t kShaperBits[3] = {0xBF800000u, 0x00000000u, 0x3F800000u};

class Output {
public:
    using Samples = Oscillator::Samples;  // [lane][k]

    static constexpr float kVolume = 0.5f;  // DM(0xC1B38)
    static constexpr float kScale = 2.0f;   // DM(0xC1B3A)

    // in: the filter's samples of the pass; amp: the amp envelope's level after its step of the
    // pass; gate: DM(0xC16E8).
    const Samples& step(const Samples& in, float amp, float gate) {
        using adr_detail::round32;
        const double f4 = round32(round32(double(amp) * 1.0) * kVolume);
        const double f8 = round32(round32(1.0 * double(gate)) * kScale);
        for (int l = 0; l < 2; ++l)
            for (int k = 0; k < 4; ++k) {
                const std::uint32_t w = fix31(round32(double(in[l][k]) * f4));
                const int i = std::int32_t(w) >> 31;  // -1 or 0
                const double frac = double(w & 0x7FFFFFFFu) * 0x1p-31;
                const double t0 = std::bit_cast<float>(kShaperBits[i + 1]), t1 = std::bit_cast<float>(kShaperBits[i + 2]);
                const double y = round32(round32(t0 + round32(frac * round32(t1 - t0))) * f8);
                out_[l][k] = adr_detail::storeF32(round32(y + 0.0));  // the bus, 0 for channel 0
            }
        return out_;
    }

    const Samples& samples() const { return out_; }

    // The bus reader: frame word 2k + lane = bus word * gain, gain DM(0xC19B8).
    static Samples frame(const Samples& bus, float gain) {
        Samples f{};
        for (int l = 0; l < 2; ++l)
            for (int k = 0; k < 4; ++k)
                f[l][k] = adr_detail::storeF32(adr_detail::round32(double(bus[l][k]) * gain));
        return f;
    }

private:
    // FIX F BY 31: round to nearest even, all ones out of range (as w2::Oscillator's).
    static std::uint32_t fix31(double x) {
        const double r = std::nearbyint(std::ldexp(x, 31));
        if (!(r >= -2147483648.0 && r < 2147483648.0)) return 0xFFFFFFFFu;
        return std::uint32_t(std::int64_t(r));
    }

    Samples out_{};
};

}  // namespace nordvst::synth::w2
