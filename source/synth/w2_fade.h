// Wave 2 voice core: the fade behind the bus reader's gain (wave2-port ticket 23), ported from the
// SHARC listing of image 1 core 1 and held to the oracle's goldens
// (docs/research/data/wave2/fade.json, tools/wave2/w2_fade.py; wave2-firmware.md 2.2.19).
//
// 0x12553D..0x125579 runs once per pass, in SIMD, on a state DM(0xC19B4..0xC19BF): per lane (PEx
// at the even word, PEy at the odd) the routine word it runs, the one pending, the gain, a level, a
// counter and a step. It watches channel 0's two routine words DM(0xC1B0A) (PEx; the oscillator,
// 0x8412142D at boot) and DM(0xC1B0B) (PEy; the filter, 0x84124D66):
// - counter + 1; the step, negated while the word differs from the running routine, added to the
//   level (40-bit register);
// - level below 0: the level is 0 (a load through I1, which broadcasts PEx's register to both
//   lanes: when either lane's condition holds, both take PEx's level, cut to 32 bits); then, where the word is
//   negative as an integer, the step is 0, the word becomes pending, the boot word DM(0xC19A8 +
//   lane) runs, and the counter is -16 (broadcast likewise);
// - level clipped to +-1; counter 0: the pending routine runs; counter >= 16: the step is
//   DM(0xC19A6 + lane) (1/217); the counter clipped to +-16;
// - gain = PEx level * PEy level ("S5 = R4" swaps the lanes' levels), in both lanes; level and
//   gain stored truncated.
// So at boot both lanes rise together and the gain is the square of a ramp: 0 to pass 32, 1 from
// pass 250. A routine change fades its lane out over up to 217 passes, waits 32 and fades back in.
// Not ported: the three other instances (the other buses' gains), and what writes the words.
#pragma once

#include "synth/adr.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>

namespace nordvst::synth::w2 {

class Fade {
public:
    // DM(0xC19B4..0xC19BF): [lane] per field, as the words lie (field-major, lane-minor).
    struct State {
        std::array<std::uint32_t, 2> running, pending, gain, level, counter, step;
    };

    // The state at the end of the boot's first pass (fade.json's pass 0).
    static constexpr State kBoot{{0x001207A3u, 0x00120AB5u}, {0x8412142Du, 0x84124D66u}, {0, 0}, {0, 0},
                                 {0xFFFFFFF0u, 0xFFFFFFF0u}, {0, 0}};
    static constexpr std::uint32_t kUp = 0x3B96FF65u;                                 // DM(0xC19A6 + lane)
    static constexpr std::array<std::uint32_t, 2> kBootWord{0x001207A3u, 0x00120AB5u};  // DM(0xC19A8 + lane)

    // words: DM(0xC1B0A), DM(0xC1B0B) in the pass.
    void step(const std::array<std::uint32_t, 2>& words) {
        using adr_detail::round32;
        std::array<std::int32_t, 2> c;
        std::array<double, 2> f4;
        std::array<bool, 2> lt, lt2;
        for (int p = 0; p < 2; ++p) {
            c[p] = std::int32_t(s_.counter[p]) + 1;
            const double f5 = std::bit_cast<float>(s_.step[p]);
            f4[p] = round32(std::bit_cast<float>(s_.level[p]) + (words[p] != s_.running[p] ? -f5 : f5));
            lt[p] = f4[p] < 0.0;
        }
        if (lt[0] || lt[1]) {  // IF LT R4 = DM(-26, I1): broadcast
            if (lt[0]) f4[0] = 0.0;
            f4[0] = f4[1] = adr_detail::storeF32(f4[0]);  // written back to both: 32 bits
        }
        for (int p = 0; p < 2; ++p) {
            lt2[p] = lt[p] && std::int32_t(words[p]) < 0;  // COMP(R0, R13) runs where LT held
            if (lt2[p]) s_.step[p] = 0, s_.pending[p] = words[p], s_.running[p] = kBootWord[p];
        }
        if (lt2[0] || lt2[1]) {  // IF LT R12 = DM(-22, I1): broadcast
            if (lt2[0]) c[0] = -16;
            c[1] = c[0];
        }
        for (int p = 0; p < 2; ++p) {
            f4[p] = std::clamp(f4[p], -1.0, 1.0);
            if (c[p] == 0) s_.running[p] = s_.pending[p];
            if (c[p] >= 16) s_.step[p] = kUp;
            s_.level[p] = std::bit_cast<std::uint32_t>(adr_detail::storeF32(f4[p]));
            s_.counter[p] = std::uint32_t(std::clamp(c[p], -16, 16));
        }
        const std::uint32_t g = std::bit_cast<std::uint32_t>(adr_detail::storeF32(round32(f4[0] * f4[1])));
        s_.gain = {g, g};
    }

    float gain() const { return std::bit_cast<float>(s_.gain[0]); }  // DM(0xC19B8)
    const State& state() const { return s_; }

private:
    State s_ = kBoot;
};

}  // namespace nordvst::synth::w2
