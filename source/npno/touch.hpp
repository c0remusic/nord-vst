// PIANO KB TOUCH and the hardware piano's note level, ported from nd-matrix-1
// (crates/nord-core/src/piano: touch_curve.rs, velocity_curve.rs, level_q23.rs,
// npno_level.rs; docs/research/piano-touch-curves.md, piano-sound-load.md).
//
// A note-on goes, in the firmware, through three steps:
//   1. KB TOUCH picks a velocity curve (edit 0x159: 0 heavy, 1 medium, 2 light,
//      curve ids 10, 11, 13). Its table turns the MIDI velocity into a velocity
//      position T: 200 at the softest, 0 at the hardest.
//   2. T picks the stroke: of the root's sustain strokes, the last one whose
//      threshold (record byte 0x74) is not above T; the first one when none is.
//   3. The level: n = offset + 2 X + 60 - (b1 + b2 + b3), X = clamp((109 T) >> 7,
//      0, 249), and the Q23 amplitude is 2^23 * 2^(-n / 60), saturated.
// VERIFIED there against the ARM: the T tables byte for byte (27 of 27), the
// stroke and level of 80 Clavinet D6 velocities, and the main voice of a Heavy
// and a Light program (18 of 18). tests/npno_touch_test.cpp holds this port to
// those numbers on the files themselves.
//
// Main voice only, as the hardware sounds. Grands, uprights and electric pianos
// (npno_level.rs TWO_VOICE_CLASSES) also get an extra first voice from the ARM,
// but the SMP starts it with a zero ramp, so its gain stays 0 at every velocity
// (VERIFIED, 4 sounds x 4 velocities: docs/research/smp-slew.md s6). Playing it
// would add a sound the instrument does not make.
//
// What is not here: the System menu's MIDI velocity curve (the default curve 6 is baked into T).
// A 5.x file goes through the same steps, its records converted by the loader first (npno.hpp,
// fiveRecord); stroke and level VERIFIED by run on three 5.x sounds, a harpsichord among them
// (tests/npno_five_cases.inc).

#ifndef NORDVST_NPNO_TOUCH_HPP
#define NORDVST_NPNO_TOUCH_HPP

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace nordvst::npno {

// The panel's order, LIGHT MED HEAVY; the firmware's edit value is 2 - this.
enum class Touch { light = 0, medium = 1, heavy = 2 };

// T(v) for v = 1..127, index v - 1 (touch_curve.rs, velocity_curve.rs).
inline constexpr std::array<std::uint8_t, 127> kTouchHeavy{
    200, 200, 200, 200, 200, 200, 200, 198, 195, 192, 190, 188, 185, 182, 181, 179, 176, 174, 172,
    169, 167, 165, 163, 160, 158, 157, 155, 152, 151, 149, 147, 144, 143, 140, 139, 137, 135, 133,
    131, 129, 127, 125, 124, 122, 120, 118, 116, 115, 113, 111, 109, 108, 106, 104, 103, 101, 99,
    98, 96, 94, 93, 91, 89, 88, 86, 85, 83, 81, 80, 78, 77, 75, 74, 72, 71, 69, 68, 66, 65, 63, 62,
    60, 59, 57, 56, 54, 53, 51, 50, 49, 47, 46, 44, 43, 42, 40, 39, 38, 36, 35, 33, 32, 31, 29, 28,
    27, 25, 24, 23, 21, 20, 19, 18, 16, 15, 14, 12, 11, 10, 8, 7, 6, 5, 3, 2, 1, 0,
};
inline constexpr std::array<std::uint8_t, 127> kTouchMedium{
    200, 200, 196, 194, 191, 189, 186, 184, 181, 178, 177, 174, 172, 169, 168, 165, 163, 161, 159,
    157, 155, 153, 151, 148, 146, 144, 143, 140, 139, 137, 135, 132, 131, 129, 127, 125, 123, 122,
    120, 118, 116, 114, 113, 111, 109, 107, 106, 104, 102, 101, 99, 97, 96, 94, 92, 91, 89, 87, 86,
    84, 83, 81, 80, 78, 77, 75, 74, 72, 71, 69, 68, 66, 65, 63, 62, 60, 59, 57, 56, 54, 53, 51, 50,
    49, 47, 46, 45, 43, 42, 40, 39, 38, 36, 35, 34, 32, 31, 30, 28, 27, 26, 24, 23, 22, 20, 19, 18,
    17, 15, 14, 13, 11, 10, 9, 8, 7, 5, 4, 3, 2, 0, 0, 0, 0, 0, 0, 0,
};
inline constexpr std::array<std::uint8_t, 127> kTouchLight{
    200, 183, 180, 178, 175, 173, 170, 168, 166, 163, 162, 159, 156, 154, 153, 151, 148, 146, 144,
    142, 140, 138, 137, 134, 132, 131, 129, 127, 125, 124, 121, 119, 118, 116, 115, 113, 111, 109,
    107, 105, 104, 102, 100, 99, 97, 95, 94, 92, 91, 89, 87, 86, 84, 83, 81, 80, 78, 76, 75, 74,
    72, 70, 69, 68, 66, 65, 63, 62, 60, 59, 58, 56, 55, 53, 52, 50, 49, 48, 46, 45, 44, 42, 41, 39,
    38, 37, 36, 34, 33, 32, 30, 29, 28, 27, 25, 24, 23, 21, 20, 19, 18, 16, 15, 14, 13, 11, 10, 9,
    8, 7, 5, 4, 3, 2, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
};

// Velocity position T of a MIDI velocity, clamped to 1..127.
inline int velocityPosition(Touch touch, int velocity) {
    const auto& table = touch == Touch::heavy ? kTouchHeavy
                      : touch == Touch::light ? kTouchLight : kTouchMedium;
    return table[std::size_t(std::clamp(velocity, 1, 127) - 1)];
}

// PIANO DYN COMP, edit 0x15E: 0 OFF, then 1..3. Its handler 0xC011A978 stores
// entry 1 + value of the six (c, d) pairs at 0xC02A1D88, so only entries 1..4
// are reachable, and these are they; a 5.x sound and a harpsichord keep OFF (0xC011A990,
// 0xC011A99C; VERIFIED in disassembly; the pairs against 20 ARM runs on Velvet Grand Med 6.1, 4
// settings x 5 velocities, tests/npno_touch_test.cpp).
inline constexpr int kDynCompSettings = 4;
inline constexpr std::array<std::array<int, 2>, kDynCompSettings> kDynCompPairs{{
    {19, 0}, {38, 5}, {57, 10}, {76, 15},
}};

// X = clamp(d + (((128 - c) T) >> 7), 0, 249), (c, d) the pair of DYN COMP
// 0..3 (0xC00AA63C).
inline int levelX(int position, int dynComp) {
    const auto [c, d] = kDynCompPairs[std::size_t(std::clamp(dynComp, 0, kDynCompSettings - 1))];
    return std::clamp(d + (((128 - c) * position) >> 7), 0, 0xF9);
}

// The Q23 amplitude of attenuation index n: G[n mod 60] >> (n / 60), with
// G[k] = round(2^23 * 2^(-k / 60)) (0xC02A1A08), n clamped at 0, the result
// saturated to 2^23 - 1.
inline std::uint32_t levelQ23(int n) {
    static const auto table = [] {
        std::array<std::uint32_t, 60> g{};
        for (std::size_t k = 0; k < g.size(); ++k)
            g[k] = std::uint32_t(std::lround(8388608.0 * std::exp2(-double(k) / 60.0)));
        return g;
    }();
    const auto index = unsigned(std::max(n, 0));
    const unsigned octaves = index / 60;
    const std::uint32_t amplitude = octaves >= 32 ? 0u : table[index % 60] >> octaves;
    return std::min<std::uint32_t>(amplitude, 0x7FFFFF);
}

// A harpsichord's class (body +0x18): its notes answer velocity by a quarter (0xC00A2A98), its
// key-ups by a law of their own (keyup.hpp). The layer's byte +0x44 (0xC00A3EE4).
inline constexpr int kHarpsichord = 7;

// The note's Q23 amplitude from its stroke's offset, its T, its key sum and DYN COMP.
inline std::uint32_t noteQ23(int strokeOffset, int position, int keySum, int dynComp, bool harpsichord) {
    const int x = levelX(position, dynComp);
    return levelQ23(strokeOffset + 2 * (harpsichord ? x >> 2 : x) + 60 - keySum);
}

}  // namespace nordvst::npno

#endif  // NORDVST_NPNO_TOUCH_HPP
