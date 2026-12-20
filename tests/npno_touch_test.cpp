// PIANO KB TOUCH and the note level (npno/touch.hpp) against the firmware's own
// numbers, on the files the firmware ran with.
//
//   1. The level table: G[n] = round(2^23 2^(-n/60)) at the words nd-matrix-1
//      pins against 0xC02A1A08 (level_q23.rs).
//   2. Clavinet D6 6.1, note 60, KB TOUCH MED: the Q23 amplitude the ARM's
//      0xC00A1EB4 stored for 79 velocities (velocity_level.rs CLAVINET_GOLDEN).
//      This holds the stroke pick (thresholds 0 / 16 / 46), the record level
//      offsets, the key sum and X together.
//   3. Note 60, KB TOUCH HEAVY on Pearl Upright Lrg 6.0 (program Pearl
//      Upright) and LIGHT on Felt Upright Lrg 6.2 (Shimmer Upright): the main
//      voice's Q23 amplitude of the recalled program (piano-touch-curves.md
//      s4a, the second voice column), 9 velocities each.
//   4. Known-bad: the Heavy column read under LIGHT must fail, or the curve
//      is not what the check looks at.
//
// Usage:
//     npno_touch_test <content/piano>

#include "../source/npno/npno.hpp"
#include "../source/npno/touch.hpp"

#include <cmath>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <string>
#include <utility>
#include <vector>

using namespace nordvst;

namespace {

int failures = 0;

void check(bool ok, const std::string& what) {
    if (!ok) {
        ++failures;
        std::printf("  FAIL  %s\n", what.c_str());
    }
}

npno::Header headerOf(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    const std::vector<std::uint8_t> bytes{std::istreambuf_iterator<char>(in), {}};
    return npno::parseHeader(bytes);
}

nsmp::Instrument layoutOf(const std::string& path) {
    const auto header = headerOf(path);
    return header.ok ? npno::layout(header) : nsmp::Instrument{};
}

// What a note-on at `velocity` plays: the Q23 amplitude, or 0 when no zone.
std::uint32_t q23(const nsmp::Instrument& inst, npno::Touch touch, int note, int velocity) {
    const int position = npno::velocityPosition(touch, velocity);
    const auto* zone = inst.zoneFor(note, position);
    return zone ? npno::noteQ23(zone->level, position, inst.keySum[std::size_t(note)], 0, false) : 0;
}

using Column = std::vector<std::pair<int, std::uint32_t>>;

int mismatches(const nsmp::Instrument& inst, npno::Touch touch, const Column& golden,
               const char* name, bool report) {
    int bad = 0;
    for (const auto& [velocity, want] : golden) {
        const auto got = q23(inst, touch, 60, velocity);
        if (got == want) continue;
        ++bad;
        if (report) check(false, std::string(name) + " v" + std::to_string(velocity) + ": "
                                     + std::to_string(got) + ", firmware " + std::to_string(want));
    }
    return bad;
}

const Column kClavinetMedium{
    {1, 0x151cb}, {3, 0x17280}, {5, 0x1965f}, {7, 0x1bdb8}, {8, 0x1d2cd}, {9, 0x1e8e1},
    {11, 0x21836}, {13, 0x24c22}, {15, 0x27658}, {16, 0x2a396}, {17, 0x2c38a}, {19, 0x2f652},
    {21, 0x33fbf}, {23, 0x37b71}, {24, 0x3a59a}, {25, 0x3d1c2}, {27, 0x417ef}, {29, 0x46326},
    {31, 0x4cfe5}, {32, 0x50a28}, {33, 0x52850}, {35, 0x58714}, {37, 0x61018}, {39, 0x6597f},
    {40, 0x6a660}, {41, 0x6f6e3}, {43, 0x74b35}, {45, 0x80000}, {47, 0x860db}, {48, 0x8c64c},
    {49, 0x93088}, {51, 0x99fcb}, {53, 0xa50a1}, {55, 0xb0e28}, {56, 0xb504f}, {57, 0xbd949},
    {59, 0xc68be}, {61, 0xd4cc0}, {63, 0xdedc6}, {64, 0xe966a}, {65, 0xeedb4}, {67, 0xfa272},
    {69, 0x10c1b7}, {71, 0x11f59a}, {72, 0x126111}, {73, 0x12cf0b}, {75, 0x1428a3},
    {77, 0x151cb4}, {79, 0x16a09e}, {80, 0x17b293}, {81, 0x17b293}, {83, 0x1965fe},
    {85, 0x1a9980}, {87, 0x161c50}, {88, 0x172803}, {89, 0x17b293}, {91, 0x18d17d},
    {93, 0x1a9980}, {95, 0x1bdb8c}, {96, 0x1c823e}, {97, 0x1d2cd4}, {99, 0x1f44e5},
    {101, 0x200000}, {103, 0x224bf8}, {104, 0x231930}, {105, 0x23eb35}, {107, 0x259e16},
    {109, 0x23eb35}, {111, 0x24c223}, {112, 0x267f2e}, {113, 0x276589}, {115, 0x294285},
    {117, 0x2b3611}, {119, 0x2d413d}, {120, 0x2e5007}, {121, 0x2f6526}, {123, 0x2f6526},
    {125, 0x2f6526}, {127, 0x2f6526},
};

const Column kPearlHeavy{
    {1, 239002}, {2, 239002}, {10, 280959}, {33, 741455}, {64, 1743232},
    {90, 3000282}, {100, 3526975}, {120, 5408011}, {127, 6357376},
};
const Column kFeltLight{
    {1, 236257}, {2, 334118}, {10, 494862}, {33, 1190662}, {64, 2049253},
    {90, 3693780}, {100, 4342216}, {120, 6212173}, {127, 6212173},
};

// DYN COMP on Velvet Grand Med 6.1, note 60, KB TOUCH MED: per setting 0..3
// and velocity, the X the ARM's voice frame builder 0xC00AA63C computed and the
// Q23 levels of the note-on's two level calls (nd-matrix-1's ARM harness,
// arm_piano_load.hook_level_calls): the extra first voice's, whose damper
// stroke is picked at the X byte (+0x3B) of the main voice's stroke
// (keyup.hpp) and whose word is the first sent to the SMP (DM 0x9251E), then
// the main voice's. Both share X; the extra voice stays unplayed here.
struct DynCompCase { int setting, velocity, x; std::uint32_t extra, main; };
const DynCompCase kVelvetDynComp[] = {
    {0, 20, 133, 489178, 451176},   {0, 40, 100, 1048576, 967118},  {0, 64, 66, 1890059, 1890059},
    {0, 100, 22, 3780118, 3736700}, {0, 127, 0, 5729588, 5534417},  {1, 20, 115, 741455, 683856},
    {1, 40, 87, 1415944, 1305948},  {1, 64, 59, 2221855, 2221855},  {1, 100, 23, 3693780, 3651353},
    {1, 127, 5, 5104483, 4930605},  {2, 20, 97, 1123836, 1036532},  {2, 40, 75, 1868350, 1723209},
    {2, 64, 53, 2552241, 2552241},  {2, 100, 24, 3609414, 3567956}, {2, 127, 10, 4547577, 4392670},
    {3, 20, 78, 1743232, 1607811},  {3, 40, 62, 2522926, 2326936},  {3, 64, 46, 3000282, 3000282},
    {3, 100, 25, 3526975, 3486464}, {3, 127, 15, 4051430, 3913424},
};

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::printf("usage: npno_touch_test <content/piano>\n");
        return 2;
    }
    const std::string dir = argv[1];

    check(npno::levelQ23(0) == 0x7FFFFF, "G[0] saturates");
    check(npno::levelQ23(-5) == 0x7FFFFF, "a negative index clamps to 0");
    check(npno::levelQ23(1) == 0x7E87A1, "G[1]");
    check(npno::levelQ23(30) == 0x5A827A, "G[30]");
    check(npno::levelQ23(60) == 0x400000, "G[60], one octave");
    check(npno::levelQ23(61) == 0x3F43D0, "G[61]");
    check(npno::levelQ23(120) == 0x200000, "G[120]");
    check(npno::levelQ23(60 * 40) == 0, "far attenuation shifts out");

    const auto clavinet = layoutOf(dir + "/Clavinet D6  6.1.npno");
    const auto pearl = layoutOf(dir + "/Pearl Upright Lrg 6.0.npno");
    check(clavinet.ok && clavinet.touchPositions, "Clavinet D6 6.1 lays out by velocity position");
    const auto felt = layoutOf(dir + "/Felt Upright Lrg 6.2.npno");
    check(pearl.ok && pearl.touchPositions, "Pearl Upright Lrg 6.0 lays out by velocity position");
    check(felt.ok && felt.touchPositions, "Felt Upright Lrg 6.2 lays out by velocity position");
    if (clavinet.ok && pearl.ok && felt.ok) {
        const int medium = mismatches(clavinet, npno::Touch::medium, kClavinetMedium, "Clavinet MED", true);
        const int heavy = mismatches(pearl, npno::Touch::heavy, kPearlHeavy, "Pearl HEAVY", true);
        const int light = mismatches(felt, npno::Touch::light, kFeltLight, "Felt LIGHT", true);
        std::printf("  Clavinet MED %zu of %zu, Pearl HEAVY %zu of %zu, Felt LIGHT %zu of %zu equal the firmware\n",
                    kClavinetMedium.size() - std::size_t(medium), kClavinetMedium.size(),
                    kPearlHeavy.size() - std::size_t(heavy), kPearlHeavy.size(),
                    kFeltLight.size() - std::size_t(light), kFeltLight.size());
        check(mismatches(pearl, npno::Touch::light, kPearlHeavy, "", false) > 0,
              "known-bad: the HEAVY column read under LIGHT fails");
    }

    // DYN COMP: X and both voices' levels, and known-bad: the levels read with
    // DYN COMP left OFF must miss, or the setting is not what the check looks at.
    const auto velvet = headerOf(dir + "/Velvet Grand Med 6.1.npno");
    check(velvet.ok && !velvet.five, "Velvet Grand Med 6.1 parses as 6.x");
    if (velvet.ok) {
        const auto sustain = npno::positionTables(velvet, npno::kSustain)[velvet.keyMap[60]];
        const auto damper = npno::positionTables(velvet, npno::kDamper)[velvet.keyMap[60]];
        int bad = 0, off = 0;
        for (const auto& c : kVelvetDynComp) {
            const int position = npno::velocityPosition(npno::Touch::medium, c.velocity);
            const auto& main = sustain[npno::find(sustain, position)];
            const auto& extra = damper[npno::find(damper, main.step)];
            const auto level = [&](const npno::PositionStroke& rec, int setting) {
                return npno::noteQ23(rec.level, position, velvet.keySum[60], setting, false);
            };
            const bool ok = npno::levelX(position, c.setting) == c.x && level(extra, c.setting) == c.extra
                            && level(main, c.setting) == c.main;
            bad += !ok;
            off += c.setting > 0 && level(main, 0) == c.main;
            if (!ok)
                check(false, "DYN COMP " + std::to_string(c.setting) + " v" + std::to_string(c.velocity) + ": X "
                                 + std::to_string(npno::levelX(position, c.setting)) + " levels "
                                 + std::to_string(level(extra, c.setting)) + " " + std::to_string(level(main, c.setting))
                                 + ", firmware " + std::to_string(c.x) + " " + std::to_string(c.extra) + " "
                                 + std::to_string(c.main));
        }
        std::printf("  DYN COMP %zu of %zu equal the firmware, both voices\n",
                    std::size(kVelvetDynComp) - std::size_t(bad), std::size(kVelvetDynComp));
        check(off == 0, "known-bad: DYN COMP's levels read with it OFF miss");
    }

    std::printf(failures ? "npno_touch: %d failure(s)\n" : "npno_touch: ok\n", failures);
    return failures ? 1 : 0;
}
