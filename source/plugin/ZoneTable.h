// KB ZONE as the firmware resolves it: a layer's zone code (kKbZone, 0..11) and
// the program's split points give the layer a key range and a crossfade gain.
// Ported from nd-matrix-1 crates/nord-core/src/engine/zone_table.rs
// (docs/research/zone-key-ranges.md): the case table 0xC02CB230, the bound
// jump tables 0xC01B0E20 / 0xC01B0C9C, the split keys 0xC02D8370, the widths
// 0xC02D839C, the fade curves 0xC0569018 / 0xC0569048, the point clamp
// 0xC01B0A44 and the bound gain 0xC00C84B8. VERIFIED there: 0 mismatches
// against the ARM functions and against the zone objects of all 384 factory
// programs. tests/zone_table_test.cpp pins this port to the same FNV-1a digest.
//
// The range is tested on the key played, before OCTAVE (VERIFIED there).

#ifndef NORDVST_ZONE_TABLE_H
#define NORDVST_ZONE_TABLE_H

#include <algorithm>
#include <array>
#include <cstdint>

namespace nordvst::zones {

// [mask][code][sel]; mask bit i = split point i (Low, Mid, High) active, that
// is the split on and the point flagged. sel is 0 on every layer the firmware
// was seen with; 1 only empties code 11.
inline constexpr std::uint8_t kCases[8][12][2] = {
    {{9, 9}, {9, 9}, {9, 9}, {9, 9}, {9, 9}, {9, 9}, {9, 9}, {9, 9}, {9, 9}, {9, 9}, {9, 9}, {9, 10}},
    {{0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, {9, 9}, {8, 8}, {8, 8}, {8, 8}, {8, 8}, {8, 8}, {8, 10}},
    {{4, 4}, {4, 4}, {4, 4}, {4, 4}, {4, 4}, {9, 9}, {6, 6}, {6, 6}, {6, 6}, {6, 6}, {6, 6}, {6, 10}},
    {{0, 0}, {1, 1}, {4, 4}, {4, 4}, {4, 4}, {9, 9}, {8, 8}, {8, 8}, {8, 8}, {1, 1}, {6, 6}, {6, 10}},
    {{7, 7}, {7, 7}, {7, 7}, {7, 7}, {7, 7}, {9, 9}, {3, 3}, {3, 3}, {3, 3}, {3, 3}, {3, 3}, {3, 10}},
    {{0, 0}, {5, 5}, {7, 7}, {7, 7}, {7, 7}, {9, 9}, {8, 8}, {8, 8}, {8, 8}, {5, 5}, {3, 3}, {3, 10}},
    {{4, 4}, {2, 2}, {7, 7}, {7, 7}, {7, 7}, {9, 9}, {6, 6}, {6, 6}, {6, 6}, {2, 2}, {3, 3}, {3, 10}},
    {{0, 0}, {1, 1}, {4, 4}, {5, 5}, {7, 7}, {9, 9}, {8, 8}, {5, 5}, {6, 6}, {2, 2}, {3, 3}, {3, 10}},
};

// A bound of a case: the keybed's edge, split point 0..2, or nothing.
inline constexpr int kEdge = -1, kEmpty = -2;
inline constexpr int kLowerOf[11] = {kEdge, 0, 1, 2, kEdge, 0, 1, kEdge, 0, kEdge, kEmpty};
inline constexpr int kUpperOf[11] = {0, 1, 2, kEdge, 1, 2, kEdge, 2, kEdge, kEdge, kEmpty};

// The four zones a case covers when all three points are active, bit u =
// zone u + 1: what the zone lamps light.
inline constexpr std::uint8_t kCaseLamps[11] = {0b0001, 0b0010, 0b0100, 0b1000, 0b0011, 0b0110,
                                                0b1100, 0b0111, 0b1110, 0b1111, 0};

inline constexpr std::array<int, 11> kSplitKeys{36, 41, 48, 53, 60, 65, 72, 77, 84, 89, 96};
inline constexpr std::array<int, 3> kFadeKeys{0, 6, 12};
inline constexpr int kLowestKey = 21, kHighestKey = 108;
inline constexpr std::uint32_t kUnity = 0x10000;
inline constexpr std::array<std::uint32_t, 12> kFade12{
    0x72B, 0xC8B, 0x15C2, 0x24DD, 0x3BE7, 0x5B22, 0x8000, 0xB810, 0xDE35, 0xF1A9, 0xFA1C, 0xFDB2};
inline constexpr std::array<std::uint32_t, 24> kFade24{
    0x560,  0x76C,  0x9FB,  0xD91,  0x126E, 0x1893, 0x20C4, 0x2B02, 0x37CE, 0x46E9, 0x5851, 0x6BC6,
    0x8000, 0x9FBE, 0xBBE7, 0xD22D, 0xE24D, 0xED4F, 0xF439, 0xF8D4, 0xFBA5, 0xFD70, 0xFE76, 0xFEF9};

// The program's split points: Low, Mid, High. The firmware's defaults.
struct Split {
    std::array<bool, 3> point{false, true, false};
    std::array<int, 3> position{1, 4, 7};  // 0..10, kSplitKeys
    std::array<int, 3> width{0, 0, 0};     // 0..2, kFadeKeys
};

// A split as one word, for an atomic and for the saved state: bits 0..2 the
// points, then 4 bits of position and 2 of width per point.
inline std::uint32_t pack(const Split& s) {
    std::uint32_t w = 0;
    for (std::size_t k = 0; k < 3; ++k)
        w |= std::uint32_t(s.point[k]) << k | std::uint32_t(std::clamp(s.position[k], 0, 10)) << (3 + 4 * k)
             | std::uint32_t(std::clamp(s.width[k], 0, 2)) << (15 + 2 * k);
    return w;
}
inline Split unpack(std::uint32_t w) {
    Split s;
    for (std::size_t k = 0; k < 3; ++k) {
        s.point[k] = (w >> k & 1) != 0;
        s.position[k] = std::min(int(w >> (3 + 4 * k) & 15), 10);
        s.width[k] = std::min(int(w >> (15 + 2 * k) & 3), 2);
    }
    return s;
}

// Point k's position setting, held between its active neighbours (0xC01B0A44).
inline int splitIndex(const std::array<bool, 3>& active, const std::array<int, 3>& pos, int k) {
    int on[3] = {}, n = 0;
    for (int i = 0; i < 3; ++i)
        if (active[std::size_t(i)]) on[n++] = i;
    const auto p = [&](int i) { return pos[std::size_t(i)]; };
    int lo = 0, hi = 10;
    if (n >= 2 && active[std::size_t(k)]) {
        if (n == 2) {
            if (k == on[0]) hi = std::max(p(on[1]) - 1, 0);
            else lo = std::min(p(on[0]) + 1, 10);
        } else if (k == 0) {
            hi = p(1) - 1 < 0 ? 0 : std::min(p(1) - 1, 8);
        } else if (k == 1) {
            lo = p(0) < 0 ? 1 : std::min(p(0) + 1, 9);
            hi = p(2) - 1 <= 0 ? 1 : std::min(p(2) - 1, 9);
        } else {
            lo = p(1) < 1 ? 2 : std::min(p(1) + 1, 10);
        }
    }
    return p(k) < lo ? lo : std::min(p(k), hi);
}

// Point k moved `steps` positions, no further than its active neighbours leave it.
inline Split moved(Split s, int k, int steps) {
    const auto i = std::size_t(k);
    s.position[i] = splitIndex(s.point, s.position, k) + steps;
    s.position[i] = splitIndex(s.point, s.position, k);   // in 0..10 too
    return s;
}

struct Bound {
    int key = 0;
    int width = 0;  // 0..2
};

struct Range {
    Bound lower, upper;

    // The 16.16 gain of a key: the smaller of the two bounds' gains, 0 outside
    // the range widened by the fades (0xC00C859C, 0xC00C84B8).
    [[nodiscard]] std::uint32_t gain16(int note) const {
        return std::min(boundGain(lower, false, note), boundGain(upper, true, note));
    }
    [[nodiscard]] float gain(int note) const { return float(gain16(note)) / float(kUnity); }

private:
    static std::uint32_t fade(int width, int index) {
        return width == 1 ? kFade12[std::size_t(index)] : kFade24[std::size_t(index)];
    }
    // d counts the keys into the bound's fade from its silent side: 0 or less
    // silent, 2 x half or more unity, the fade table between.
    static std::uint32_t boundGain(Bound b, bool upper, int n) {
        const int half = kFadeKeys[std::size_t(b.width)];
        const int d = upper ? b.key + half - n : n - (b.key - half);
        return d < 0 ? 0 : d >= 2 * half ? kUnity : fade(b.width, d);
    }
};

inline int maskOf(const std::array<bool, 3>& active) {
    return int(active[0]) | int(active[1]) << 1 | int(active[2]) << 2;
}

// The key range of zone code `code` under the active points (0xC010ABA4's
// two bound lookups, 0xC01B0DC4 / 0xC01B0C40).
inline Range range(int code, const std::array<bool, 3>& active, const std::array<int, 3>& pos,
                   const std::array<int, 3>& width, int sel = 0) {
    const int c = kCases[maskOf(active)][std::clamp(code, 0, 11)][sel == 1];
    const auto bound = [&](int kind, bool upper) {
        if (kind == kEdge) return Bound{upper ? kHighestKey : kLowestKey, 0};
        if (kind == kEmpty) return Bound{int(upper), 0};
        return Bound{kSplitKeys[std::size_t(splitIndex(active, pos, kind))] - int(upper),
                     std::min(width[std::size_t(kind)], 2)};
    };
    return {bound(kLowerOf[c], false), bound(kUpperOf[c], true)};
}

// The range as the plugin plays it from MIDI: the keybed's edges, which the
// firmware bounds every code with, open to the whole MIDI range, since the
// plugin has no keybed (the user's decision of 2026-12-10). A split key is
// never an edge (kSplitKeys run 36..96), so only edge bounds move.
inline Range openEdges(Range r) {
    if (r.lower.key == kLowestKey) r.lower.key = 0;
    if (r.upper.key == kHighestKey) r.upper.key = 127;
    return r;
}

// The active points of a program: the split on and the point flagged.
inline std::array<bool, 3> active(const Split& s, bool splitOn) {
    return {splitOn && s.point[0], splitOn && s.point[1], splitOn && s.point[2]};
}

inline Range range(int code, const Split& s, bool splitOn) {
    return range(code, active(s, splitOn), s.position, s.width);
}

// The code a click on zone lamp u (0..3) selects: the one covering zone u
// alone with all three points active. The whole keyboard is kWholeKeyboard.
inline constexpr int kWholeKeyboard = 5;
inline constexpr int aloneCode(int u) {
    for (int code = 0; code < 12; ++code)
        if (kCaseLamps[kCases[7][code][0]] == 1u << u) return code;
    return kWholeKeyboard;
}

// The code a press of Shift + OCTAVE SHIFT up (`direction` 1) or down (-1) gives: the next one the split's
// number of points sets apart, from the one that stands for `code`; at either end, `code` as it was. VERIFIED
// by run (OS v1.66, its own keys, 2026-12-17: a press each way from all 12 codes, under every set of points).
inline int stepped(int code, const Split& s, int direction) {
    static constexpr std::array<int, 3> kOne{0, 5, 6};
    static constexpr std::array<int, 7> kTwo{0, 1, 2, 5, 6, 9, 10};
    static constexpr std::array<int, 11> kThree{0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10};
    const auto step = [&](const auto& codes) {
        const int at = int(std::upper_bound(codes.begin(), codes.end(), code) - codes.begin()) - 1 + direction;
        return at < 0 || at >= int(codes.size()) ? code : codes[std::size_t(at)];
    };
    const int points = int(s.point[0]) + int(s.point[1]) + int(s.point[2]);
    return points == 3 ? step(kThree) : points == 2 ? step(kTwo) : step(kOne);
}

// The zone lamps a code lights, bit u = zone u + 1: the zones its case covers,
// points that are off joining the zones next to them; dark with no split.
// VERIFIED in nd-matrix-1 (zone_leds_for) against the demo video.
inline std::uint8_t lamps(int code, const Split& s, bool splitOn) {
    if (!splitOn) return 0;
    return kCaseLamps[kCases[maskOf(active(s, true))][std::clamp(code, 0, 11)][0]];
}

}  // namespace nordvst::zones

#endif  // NORDVST_ZONE_TABLE_H
